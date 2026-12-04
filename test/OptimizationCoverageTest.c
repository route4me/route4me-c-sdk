#include <curl/curl.h>
#include <route4me.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

static const char *expected_endpoint;
static const char *expected_method;
static const char *expected_body;
static const char *reply;
static const char *const *expected_query;
static size_t expected_query_count;
static const char *url;
static const char *method;
static const char *body;
static struct curl_slist *headers;
static struct curl_slist *allocated_headers;
static curl_write_callback write_response;
static void *response_data;
static int post, options, transfers, attached, detached, released, mismatch;
static int fail_header_attachment;
static int expect_accept;
static int compare_json_body;
static long http_status;

void __real_curl_slist_free_all(struct curl_slist *);

static int query_matches(void)
{
    if (!url || !expected_endpoint)
        return 0;
    size_t endpoint_length = strlen(expected_endpoint);
    if (strncmp(url, expected_endpoint, endpoint_length) != 0 || url[endpoint_length] != '?')
        return 0;
    unsigned int seen = 0;
    const char *part = url + endpoint_length + 1;
    while (*part) {
        const char *next = strchr(part, '&');
        size_t length = next ? (size_t)(next - part) : strlen(part);
        int matched = 0;
        for (size_t i = 0; i < expected_query_count; ++i) {
            if (length == strlen(expected_query[i]) && strncmp(part, expected_query[i], length) == 0) {
                if (seen & (1u << i))
                    return 0;
                seen |= 1u << i;
                matched = 1;
                break;
            }
        }
        if (!matched)
            return 0;
        if (!next)
            break;
        part = next + 1;
        if (!*part)
            return 0;
    }
    return seen == (1u << expected_query_count) - 1;
}

CURLcode __wrap_curl_easy_setopt(CURL *handle, CURLoption option, ...)
{
    (void)handle;
    ++options;
    va_list args;
    va_start(args, option);
    switch (option) {
        case CURLOPT_URL: url = va_arg(args, const char *); break;
        case CURLOPT_CUSTOMREQUEST: method = va_arg(args, const char *); break;
        case CURLOPT_POST: post = va_arg(args, long) == 1; break;
        case CURLOPT_POSTFIELDS: body = va_arg(args, const char *); break;
        case CURLOPT_MIMEPOST: mismatch = 1; break;
        case CURLOPT_WRITEFUNCTION: write_response = va_arg(args, curl_write_callback); break;
        case CURLOPT_WRITEDATA: response_data = va_arg(args, void *); break;
        case CURLOPT_HTTPHEADER:
            headers = va_arg(args, struct curl_slist *);
            if (headers) {
                allocated_headers = headers;
                ++attached;
            } else {
                ++detached;
            }
            break;
        default: break;
    }
    va_end(args);
    if (option == CURLOPT_HTTPHEADER && headers && fail_header_attachment)
        return CURLE_BAD_FUNCTION_ARGUMENT;
    return CURLE_OK;
}

static int body_matches(void)
{
    if (!body)
        return 0;
    if (!compare_json_body)
        return strcmp(body, expected_body) == 0;
    json_object *actual = json_tokener_parse(body);
    json_object *expected = json_tokener_parse(expected_body);
    int matches = actual && expected && json_object_equal(actual, expected);
    json_object_put(actual);
    json_object_put(expected);
    return matches;
}

CURLcode __wrap_curl_easy_getinfo(CURL *handle, CURLINFO info, ...)
{
    (void)handle;
    va_list args;
    va_start(args, info);
    if (info == CURLINFO_RESPONSE_CODE)
        *va_arg(args, long *) = http_status;
    else if (info == CURLINFO_REDIRECT_URL)
        *va_arg(args, char **) = NULL;
    else
        mismatch = 1;
    va_end(args);
    return CURLE_OK;
}

CURLcode __wrap_curl_easy_perform(CURL *handle)
{
    (void)handle;
    ++transfers;
    if (!query_matches())
        mismatch = 1;
    if (!expected_method || !reply) {
        mismatch = 1;
        return CURLE_OK;
    }
    if (strcmp(expected_method, "GET") == 0) {
        if (method || post || body)
            mismatch = 1;
    } else if (strcmp(expected_method, "PUT") == 0 || strcmp(expected_method, "DELETE") == 0) {
        if (!method || strcmp(method, expected_method) != 0 || post)
            mismatch = 1;
    } else if (strcmp(expected_method, "POST") == 0) {
        if (method || !post)
            mismatch = 1;
    } else {
        mismatch = 1;
    }
    struct curl_slist *header = headers;
    if (expected_body) {
        if (!body_matches() || !header ||
            strcmp(header->data, "Content-Type: application/json") != 0)
            mismatch = 1;
        header = header ? header->next : NULL;
    } else if (body) {
        mismatch = 1;
    }
    if (expect_accept) {
        if (!header || strcmp(header->data, "Accept: application/json") != 0)
            mismatch = 1;
        header = header ? header->next : NULL;
    }
    if (header || attached != (expected_body != NULL || expect_accept))
        mismatch = 1;
    size_t length = strlen(reply);
    if (!write_response || write_response((char *)reply, 1, length, response_data) != length)
        mismatch = 1;
    return CURLE_OK;
}

void __wrap_curl_slist_free_all(struct curl_slist *list)
{
    if (list) {
        if (list != allocated_headers || headers || attached != 1 || detached != 1)
            mismatch = 1;
        ++released;
        allocated_headers = NULL;
    }
    __real_curl_slist_free_all(list);
}

static void expect_request(const char *endpoint, const char *verb,
                           const char *const *query, size_t query_count,
                           const char *payload, const char *response)
{
    expected_endpoint = endpoint;
    expected_method = verb;
    expected_query = query;
    expected_query_count = query_count;
    expected_body = payload;
    reply = response;
    url = method = body = NULL;
    headers = allocated_headers = NULL;
    write_response = NULL;
    response_data = NULL;
    post = options = transfers = attached = detached = released = mismatch = 0;
    fail_header_attachment = expect_accept = compare_json_body = 0;
    http_status = 200;
}

static void expect_profile_request(const char *endpoint, const char *verb, const char *payload,
                                   const char *response)
{
    static const char *const key_query[] = {"api_key=offline"};
    expect_request(endpoint, verb, key_query, 1, payload, response);
    expect_accept = 1;
}

static int request_matched(void)
{
    if (mismatch || transfers != 1)
        return 0;
    int header_lists = expected_body != NULL || expect_accept;
    if (released != header_lists || detached != header_lists)
        return 0;
    struct response_data response = getCurrentResponse();
    return getRawResponse() && strcmp(getRawResponse(), reply) == 0 &&
           getJSONResponse() && json_object_is_type(getJSONResponse(), json_type_object) &&
           response.m_raw_resp == getRawResponse() && response.m_json_resp == getJSONResponse();
}

static int route_id_matches(json_object *route, const char *id)
{
    json_object *value = NULL;
    return route && json_object_object_get_ex(route, "route_id", &value) &&
           json_object_is_type(value, json_type_string) &&
           strcmp(json_object_get_string(value), id) == 0;
}

#define COUNT(values) (sizeof(values) / sizeof((values)[0]))
#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "Optimization coverage check failed at line %d: %s\n", __LINE__, #condition); \
        result = 1; \
        goto done; \
    } \
} while (0)
#define INVALID(call) do { \
    expect_request(NULL, NULL, NULL, 0, NULL, NULL); \
    CHECK((call) == ERR_PARAM); \
    CHECK(options == 0 && transfers == 0 && released == 0); \
} while (0)

#define PROFILES "https://wh.route4me.com/modules/api/v5.0/optimization-profiles"

static int check_profile_requests(void)
{
    int result = 0;
    const char item[] = PROFILES "/A%2FB%20%26C";
    const char id[] = "A/B &C";
    const char profile[] = "{ \"profile_name\" : \"Morning\", \"append_date_to_route_name\" : false }\n";
    const char profile_reply[] = "{\"data\":{\"optimization_profile_id\":\"p1\",\"profile_name\":\"Morning\"}}";
    const char saved[] = "{\"items\":[{\"guid\":\"g1\",\"id\":\"p1\",\"parts\":[{\"data\":{\"append_date_to_route_name\":false}}]}]}";
    const char deleted[] = "{ \"items\": [ { \"id\": \"p1\" } ] }";
    const char status[] = "{\"status\":true}";
    const char assign_url[] = "https://wh.route4me.com/modules/api/v5.0/orders/aggregation/assign-optimization-profile";
    json_object *field = NULL;
    json_object *assignment = json_tokener_parse("{\"group_id\":\"G\\\"1\",\"optimization_profile_id\":\"P\\\\1\"}");
    CHECK(assignment);

    expect_profile_request(PROFILES "/data-list", "GET", NULL, "{\"items\":[{\"optimization_profile_id\":\"p1\"}]}");
    CHECK(list_optimization_profiles_v5() == 0 && request_matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "items", &field) &&
          json_object_is_type(field, json_type_array) && json_object_array_length(field) == 1);
    expect_profile_request(PROFILES, "POST", profile, profile_reply);
    CHECK(create_optimization_profile_v5(profile) == 0 && request_matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "data", &field));
    CHECK(json_object_object_get_ex(field, "optimization_profile_id", &field) &&
          strcmp(json_object_get_string(field), "p1") == 0);
    expect_profile_request(item, "PUT", profile, profile_reply);
    CHECK(update_optimization_profile_v5(id, profile) == 0 && request_matched());
    expect_profile_request(item, "GET", NULL, profile_reply);
    CHECK(get_optimization_profile_v5(id) == 0 && request_matched());
    expect_profile_request(item, "DELETE", NULL, status);
    CHECK(delete_optimization_profile_v5(id) == 0 && request_matched());
    expect_profile_request(PROFILES "/save-entities", "POST", saved, saved);
    CHECK(save_optimization_profile_entities_v5(saved) == 0 && request_matched());
    expect_profile_request(PROFILES "/delete-entities", "POST", deleted, "{\"items\":[]}");
    CHECK(delete_optimization_profile_entities_v5(deleted) == 0 && request_matched());
    expect_profile_request(assign_url, "POST", json_object_to_json_string(assignment), status);
    CHECK(assign_optimization_profile_to_order_group_v5("G\"1", "P\\1") == 0 && request_matched());

    expect_profile_request(item, "GET", NULL, "{} trailing");
    CHECK(get_optimization_profile_v5(id) == ERR_JSON && !mismatch && transfers == 1);
    CHECK(detached == 1 && released == 1 && !getJSONResponse());
    INVALID(get_optimization_profile_v5(NULL));
    INVALID(get_optimization_profile_v5(".."));
    INVALID(delete_optimization_profile_v5("."));
    INVALID(update_optimization_profile_v5("", profile));
    INVALID(update_optimization_profile_v5(id, NULL));
    INVALID(create_optimization_profile_v5(""));
    INVALID(save_optimization_profile_entities_v5(NULL));
    INVALID(delete_optimization_profile_entities_v5(""));
    INVALID(assign_optimization_profile_to_order_group_v5("", id));
    INVALID(assign_optimization_profile_to_order_group_v5("group", NULL));
done:
    json_object_put(assignment);
    return result;
}

static int check_hybrid_depot_change(void)
{
    static const char endpoint[] = "https://api.route4me.com/api/change_hybrid_optimization_depot.php";
    static const char *const key_query[] = {"api_key=off%20line%2F%26"};
#define DEPOT_LIST "[{\"address\":\"North & West\",\"lat\":0,\"lng\":-1.25},{\"address\":\"East\",\"lat\":43,\"lng\":21}]"
    const char append[] = "{\"optimization_problem_id\":\"A\\\"1\",\"new_depots\":" DEPOT_LIST "}";
    const char replace[] = "{\"optimization_problem_id\":\"A\\\"1\",\"new_depots\":" DEPOT_LIST ",\"delete_old_depots\":true}";
    json_object *depots = json_tokener_parse(DEPOT_LIST);
    json_object *original = json_tokener_parse(DEPOT_LIST);
#undef DEPOT_LIST
    json_object *empty = json_object_new_array();
    json_object *nonobjects = json_tokener_parse("[{},null]");
    json_object *status = NULL;
    int result = 0;
    CHECK(depots && original && empty && nonobjects);

    expect_request(endpoint, "POST", key_query, COUNT(key_query), append, "{\"status\":true}");
    compare_json_body = 1;
    CHECK(change_hybrid_optimization_depot("A\"1", depots, 0) == 0 && request_matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "status", &status) &&
          json_object_is_type(status, json_type_boolean) && json_object_get_boolean(status));

    expect_request(endpoint, "POST", key_query, COUNT(key_query), replace, "{\"status\":false}");
    compare_json_body = 1;
    CHECK(change_hybrid_optimization_depot("A\"1", depots, 1) == 0 && request_matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "status", &status) &&
          json_object_is_type(status, json_type_boolean) && !json_object_get_boolean(status));

    expect_request(endpoint, "POST", key_query, COUNT(key_query), append, "{} trailing");
    compare_json_body = 1;
    CHECK(change_hybrid_optimization_depot("A\"1", depots, 0) == ERR_JSON);
    CHECK(!mismatch && transfers == 1 && released == 1 && !getJSONResponse());
    expect_request(endpoint, "POST", key_query, COUNT(key_query), append, "");
    compare_json_body = 1;
    CHECK(change_hybrid_optimization_depot("A\"1", depots, 0) == ERR_JSON);
    CHECK(!mismatch && transfers == 1 && released == 1 && !getJSONResponse());
    expect_request(endpoint, "POST", key_query, COUNT(key_query), replace, "{\"status\":true}");
    compare_json_body = 1;
    http_status = 403;
    CHECK(change_hybrid_optimization_depot("A\"1", depots, 1) == ERR_CURL_RESP);
    CHECK(!mismatch && transfers == 1 && released == 1 && !getJSONResponse());

    INVALID(change_hybrid_optimization_depot(NULL, depots, 0));
    INVALID(change_hybrid_optimization_depot("", depots, 1));
    INVALID(change_hybrid_optimization_depot("id", NULL, 0));
    INVALID(change_hybrid_optimization_depot("id", json_object_array_get_idx(depots, 0), 0));
    INVALID(change_hybrid_optimization_depot("id", empty, 0));
    INVALID(change_hybrid_optimization_depot("id", nonobjects, 1));
    INVALID(change_hybrid_optimization_depot("id", depots, 2));
    CHECK(json_object_equal(depots, original));
done:
    json_object_put(nonobjects);
    json_object_put(empty);
    json_object_put(original);
    json_object_put(depots);
    return result;
}

int main(void)
{
    int result = 0;
    char key[] = "offline";
    const char optimization_endpoint[] = "https://www.route4me.com/api.v4/optimization_problem.php";
    const char hybrid_endpoint[] = "https://api.route4me.com/api.v4/hybrid_date_optimization.php";
    const char prediction_endpoint[] = "https://api.route4me.com/api.v4/predict-optimization-time.php";
    const char ok[] = "{\"ok\":true}\n";
    const char two_routes[] = "{\"routes\":[{\"route_id\":\"first\"},{\"route_id\":\"second\"}]}";
    const char *const final_query[] = {
        "api_key=offline", "optimization_problem_id=optimization", "wait_for_final_state=1"
    };
    const char *const hybrid_query[] = {
        "api_key=offline", "target_date_string=2026-12-03", "timezone_offset_minutes=-300"
    };
    const char *const utc_query[] = {
        "api_key=offline", "target_date_string=2026-12-03", "timezone_offset_minutes=0"
    };
    const char *const order_query[] = {
        "api_key=offline", "optimization_problem_id=optimization", "redirect=0"
    };
    const char *const redirect_query[] = {
        "api_key=offline", "optimization_problem_id=optimization", "redirect=1"
    };
    const char *const key_query[] = {"api_key=offline"};
    const char *const destination_query[] = {
        "api_key=offline", "optimization_problem_id=optimization", "route_destination_id=destination"
    };
    char payload[] = "{ \"orders\" : [ { \"order_id\" : 17 } ], \"note\" : \"A & B + C\" }\n";
    char original[sizeof(payload)];
    memcpy(original, payload, sizeof(payload));
    json_object *routes = NULL;
    init(key, 0);
    CHECK(check_profile_requests() == 0);

    expect_request(optimization_endpoint, "GET", final_query, COUNT(final_query), NULL, two_routes);
    CHECK(get_optimization_final_state("optimization") == 0 && request_matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "routes", &routes));
    CHECK(json_object_is_type(routes, json_type_array) && json_object_array_length(routes) == 2);
    CHECK(route_id_matches(json_object_array_get_idx(routes, 0), "first"));
    CHECK(route_id_matches(json_object_array_get_idx(routes, 1), "second"));

    expect_request(optimization_endpoint, "GET", final_query, COUNT(final_query), NULL, "{\"routes\":[]}");
    CHECK(get_optimization_final_state("optimization") == 0 && request_matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "routes", &routes));
    CHECK(json_object_is_type(routes, json_type_array) && json_object_array_length(routes) == 0);

    expect_request(optimization_endpoint, "GET", final_query, COUNT(final_query), NULL, "{\"state\":4}");
    CHECK(get_optimization_final_state("optimization") == 0 && request_matched());
    CHECK(!json_object_object_get_ex(getJSONResponse(), "routes", &routes));

    expect_request(hybrid_endpoint, "GET", hybrid_query, COUNT(hybrid_query), NULL, ok);
    CHECK(get_hybrid_optimization("2026-12-03", -300) == 0 && request_matched());
    expect_request(hybrid_endpoint, "GET", utc_query, COUNT(utc_query), NULL, ok);
    CHECK(get_hybrid_optimization("2026-12-03", 0) == 0 && request_matched());

    expect_request(optimization_endpoint, "PUT", order_query, COUNT(order_query), payload, ok);
    CHECK(add_order_to_optimization("optimization", payload, 0) == 0 && request_matched());
    expect_request(optimization_endpoint, "PUT", redirect_query, COUNT(redirect_query), payload, ok);
    CHECK(add_order_to_optimization("optimization", payload, 1) == 0 && request_matched());

    expect_request(prediction_endpoint, "POST", key_query, COUNT(key_query), payload, ok);
    CHECK(get_optimization_prediction(payload) == 0 && request_matched());
    expect_request(prediction_endpoint, "POST", key_query, COUNT(key_query), payload, ok);
    CHECK(predict_optimization_time(payload) == 0 && request_matched());

    expect_request(optimization_endpoint, "PUT", destination_query, COUNT(destination_query), payload, ok);
    CHECK(update_optimization_destination("optimization", "destination", payload) == 0 && request_matched());
    CHECK(memcmp(payload, original, sizeof(payload)) == 0);

    INVALID(get_optimization_final_state(NULL));
    INVALID(get_optimization_final_state(""));
    INVALID(get_hybrid_optimization(NULL, 0));
    INVALID(get_hybrid_optimization("", 0));
    INVALID(add_order_to_optimization(NULL, payload, 0));
    INVALID(add_order_to_optimization("", payload, 0));
    INVALID(add_order_to_optimization("optimization", NULL, 0));
    INVALID(add_order_to_optimization("optimization", "", 0));
    INVALID(add_order_to_optimization("optimization", payload, -1));
    INVALID(add_order_to_optimization("optimization", payload, 2));
    INVALID(get_optimization_prediction(NULL));
    INVALID(get_optimization_prediction(""));
    INVALID(predict_optimization_time(NULL));
    INVALID(predict_optimization_time(""));
    INVALID(update_optimization_destination(NULL, "destination", payload));
    INVALID(update_optimization_destination("", "destination", payload));
    INVALID(update_optimization_destination("optimization", NULL, payload));
    INVALID(update_optimization_destination("optimization", "", payload));
    INVALID(update_optimization_destination("optimization", "destination", NULL));
    INVALID(update_optimization_destination("optimization", "destination", ""));

    expect_request(prediction_endpoint, "POST", key_query, COUNT(key_query), payload, ok);
    fail_header_attachment = 1;
    CHECK(get_optimization_prediction(payload) == ERR_CURL);
    CHECK(!mismatch && transfers == 0 && attached == 1 && detached == 1 && released == 1);
    CHECK(memcmp(payload, original, sizeof(payload)) == 0);

done:
    cleanUp();
    if (!result) {
        char depot_key[] = "off line/&";
        init(depot_key, 0);
        result = check_hybrid_depot_change();
        cleanUp();
    }
    return result;
}
