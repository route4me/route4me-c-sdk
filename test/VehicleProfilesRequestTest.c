#define _POSIX_C_SOURCE 200809L
#include <curl/curl.h>
#include <route4me.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define COLLECTION "https://wh.route4me.com/modules/api/v5.0/vehicle-profiles"
#define ITEM COLLECTION "/id%2F7%20%26%23"
#define CAPACITY "https://wh.route4me.com/modules/api/v5.0/vehicle-capacity-profiles"
#define VEHICLES "https://wh.route4me.com/modules/api/v5.0/vehicles"
#define GPS_HISTORY "https://wh.route4me.com/modules/api/v5.0/gps"
#define LEGACY_VEHICLES "https://wh.route4me.com/modules/api/vehicles"

static const char *url, *verb, *body, *expected_endpoint, *expected_verb, *expected_body, *reply;
static const char *const *fields;
static size_t num_fields;
static struct curl_slist *headers, *owned;
static int transfers, mismatch, released;
static int expect_bearer, expect_accept, expect_content_type;
static const char *exact_url;
static long response_code;
static long post_size;
static curl_write_callback writer;
static void *writer_data;

CURLcode __wrap_curl_easy_setopt(CURL *handle, CURLoption option, ...)
{
    (void)handle;
    va_list args;
    va_start(args, option);
    switch (option) {
        case CURLOPT_URL: url = va_arg(args, char *); break;
        case CURLOPT_CUSTOMREQUEST: verb = va_arg(args, char *); break;
        case CURLOPT_POST: if (va_arg(args, long)) verb = "POST"; break;
        case CURLOPT_POSTFIELDSIZE: post_size = va_arg(args, long); break;
        case CURLOPT_POSTFIELDS: body = va_arg(args, const char *); break;
        case CURLOPT_WRITEFUNCTION: writer = va_arg(args, curl_write_callback); break;
        case CURLOPT_WRITEDATA: writer_data = va_arg(args, void *); break;
        case CURLOPT_HTTPHEADER:
            headers = va_arg(args, struct curl_slist *);
            if (headers) {
                if (owned) mismatch = 1;
                owned = headers;
            }
            break;
        case CURLOPT_MIMEPOST: mismatch = 1; break;
        default: break;
    }
    va_end(args);
    return CURLE_OK;
}

void __real_curl_slist_free_all(struct curl_slist *);
CURLcode __wrap_curl_easy_getinfo(CURL *handle, CURLINFO info, ...)
{
    (void)handle;
    va_list args;
    va_start(args, info);
    if (info == CURLINFO_RESPONSE_CODE)
        *va_arg(args, long *) = response_code;
    else if (info == CURLINFO_REDIRECT_URL)
        *va_arg(args, char **) = NULL;
    else
        mismatch = 1;
    va_end(args);
    return CURLE_OK;
}

void __wrap_curl_slist_free_all(struct curl_slist *list)
{
    if (list) {
        if (headers || list != owned) mismatch = 1;
        owned = NULL;
        ++released;
    }
    __real_curl_slist_free_all(list);
}

/* Compare whole fields, ignoring query order and rejecting duplicates. */
static int correct_url(void)
{
    if (exact_url)
        return url && !strcmp(url, exact_url);
    const char *p = url ? strchr(url, '?') : NULL;
    if (!p || strlen(expected_endpoint) != (size_t)(p - url) ||
        strncmp(url, expected_endpoint, (size_t)(p - url)))
        return 0;
    unsigned seen = 0;
    while (*p) {
        ++p;
        size_t len = strcspn(p, "&");
        size_t i = 0;
        while (i < num_fields && (len != strlen(fields[i]) || strncmp(p, fields[i], len)))
            ++i;
        if (i == num_fields || (seen & (1u << i))) return 0;
        seen |= 1u << i;
        p += len;
    }
    return seen == (1u << num_fields) - 1;
}

CURLcode __wrap_curl_easy_perform(CURL *handle)
{
    (void)handle;
    ++transfers;
    if (!expected_endpoint || !correct_url() || !verb || strcmp(verb, expected_verb))
        mismatch = 1;
    struct curl_slist *header = headers;
    if (expect_bearer) {
        if (!header || strcmp(header->data, "Authorization: Bearer test&demo"))
            mismatch = 1;
        else
            header = header->next;
    }
    if (expected_body || expect_content_type) {
        if (!header || strcmp(header->data, "Content-Type: application/json"))
            mismatch = 1;
        else
            header = header->next;
    }
    if (expected_body ? (!body || strcmp(body, expected_body)) :
        (body || (expected_verb && !strcmp(expected_verb, "POST") && post_size != 0))) {
        mismatch = 1;
    }
    if (expect_accept) {
        if (!header || strcmp(header->data, "Accept: application/json"))
            mismatch = 1;
        else
            header = header->next;
    }
    if (header)
        mismatch = 1;
    if (!reply || !writer) {
        mismatch = 1;
        return CURLE_OK;
    }
    size_t bytes = strlen(reply);
    if (writer((char *)reply, 1, bytes, writer_data) != bytes) mismatch = 1;
    return CURLE_OK;
}

static void expect(const char *endpoint, const char *method, const char *const *query,
                   size_t count, const char *payload, const char *response)
{
    expected_endpoint = endpoint;
    expected_verb = method;
    fields = query;
    num_fields = count;
    expected_body = payload;
    reply = response;
    exact_url = NULL;
    expect_bearer = expect_accept = expect_content_type = 0;
    response_code = 200;
    transfers = mismatch = released = 0;
    post_size = -1;
    verb = "GET";
    url = body = NULL;
    writer = NULL;
    writer_data = NULL;
}

static int captured(void)
{
    return !mismatch && transfers == 1 && !headers && !owned &&
           released == (expected_body || expect_bearer || expect_accept || expect_content_type ? 1 : 0) &&
           getRawResponse() && !strcmp(getRawResponse(), reply);
}

static int matched(void)
{
    return captured() && getJSONResponse();
}

#define CHECK(test) do { if (!(test)) { \
    fprintf(stderr, "Vehicle profile check failed at line %d: %s\n", __LINE__, #test); \
    result = 1; goto done; \
} } while (0)

static void expect_vehicle_job(const char *endpoint, long code, const char *response)
{
    expect(endpoint, "GET", NULL, 0, NULL, response);
    exact_url = endpoint;
    expect_bearer = expect_accept = 1;
    response_code = code;
}

static int check_vehicle_job_bearer(void)
{
    int result = 0;
    long code = -1;
    const char id[] = "job/7 &?";
    const char status_url[] = VEHICLES "/job-tracker/status/job%2F7%20%26%3F";
    const char result_url[] = VEHICLES "/job-tracker/result/job%2F7%20%26%3F";
    const char reply[] = "{\"status\":false,\"status_code\":202,\"is_success_status_code\":false,\"extra\":7}";
    json_object *field = NULL;
    expect_vehicle_job(status_url, 200, reply);
    CHECK(get_vehicle_job_status_bearer_v5(id, &code) == 0 && matched() && code == 200 &&
          json_object_object_get_ex(getJSONResponse(), "status", &field) && !json_object_get_boolean(field) &&
          json_object_object_get_ex(getJSONResponse(), "extra", &field));
    expect_vehicle_job(result_url, 202, "{\"status\":true,\"status_code\":null,\"is_success_status_code\":true}");
    CHECK(get_vehicle_job_result_bearer_v5(id, &code) == 0 && matched() && code == 202);
    expect_vehicle_job(result_url, 200, "null");
    CHECK(get_vehicle_job_result_bearer_v5(id, NULL) == 0 && captured() && !getJSONResponse());
    const char *bad[] = {"[]", "{\"status\":\"done\"}", "{\"status_code\":2147483648}",
                         "{\"is_success_status_code\":null}", "{} tail", ""};
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); ++i) {
        expect_vehicle_job(status_url, 200, bad[i]);
        CHECK(get_vehicle_job_status_bearer_v5(id, &code) == ERR_JSON && captured() && !getJSONResponse() && code == 200);
    }
    expect_vehicle_job(result_url, 403, "{\"status\":false,\"messages\":{\"job\":[\"unavailable\"]}}");
    CHECK(get_vehicle_job_result_bearer_v5(id, &code) == ERR_CURL_RESP && captured() && !getJSONResponse() && code == 403);
    expect_vehicle_job(status_url, 200, "{}");
    CHECK(get_vehicle_job_status_bearer_v5(id, &code) == 0 && matched() && !getErrorCode() && code == 200);
    expect(NULL, NULL, NULL, 0, NULL, NULL);
    CHECK(get_vehicle_job_result_bearer_v5("..", &code) == ERR_PARAM && code == 0 && !transfers);
    CHECK(get_vehicle_job_status_bearer_v5(NULL, &code) == ERR_PARAM && code == 0 && !transfers);
done:
    return result;
}

static void expect_capacity(const char *endpoint, const char *method, const char *payload,
                            int bearer, long status, const char *response)
{
    expect(endpoint, method, NULL, 0, payload, response);
    exact_url = endpoint;
    expect_bearer = bearer;
    expect_accept = 1;
    expect_content_type = !bearer;
    response_code = status;
}

static int check_capacity_profiles(void)
{
    int result = 0;
    const char query_collection[] = CAPACITY "?api_key=test%26demo";
    const char query_item[] = CAPACITY "/id%2F7%20%26%23?api_key=test%26demo";
    const char bearer_get[] = CAPACITY "/-9223372036854775808?&merge_page=0";
    const char bearer_list[] = CAPACITY "?&merge_page=0";
    const char create[] = "{ \"vehicle_capacity_profile_id\":\"a7\", \"max_weight\":15.75, \"max_items_number\":null }\n";
    const char profile[] = "{\"data\":{\"vehicle_capacity_profile_id\":\"a7\",\"max_weight\":15.75},\"extra\":null}";
    const char list[] = "{\"data\":[{\"name\":\"Van\"}],\"links\":{\"next\":null},\"meta\":{\"total\":1}}";
    json_object *field = NULL;
    expect_capacity(query_collection, "POST", create, 0, 201, profile);
    CHECK(create_vehicle_capacity_profile_v5(create) == 0 && matched() &&
          json_object_object_get_ex(getJSONResponse(), "extra", &field));
    expect_capacity(query_item, "GET", NULL, 0, 200, profile);
    CHECK(get_vehicle_capacity_profile_v5("id/7 &#") == 0 && matched());
    expect_capacity(query_item, "DELETE", NULL, 0, 200, profile);
    CHECK(delete_vehicle_capacity_profile_v5("id/7 &#") == 0 && matched());
    expect_capacity(CAPACITY "?", "POST", create, 1, 201, profile);
    CHECK(create_vehicle_capacity_profile_bearer_v5(create) == 0 && matched());
    expect_capacity(bearer_get, "GET", NULL, 1, 200, profile);
    CHECK(get_vehicle_capacity_profile_bearer_v5(INT64_MIN) == 0 && matched());
    expect_capacity(CAPACITY "/9223372036854775807?", "DELETE", "{}", 1, 200, profile);
    CHECK(delete_vehicle_capacity_profile_bearer_v5(INT64_MAX) == 0 && matched());
    expect_capacity(bearer_list, "GET", NULL, 1, 200, "{\"data\":[]}");
    CHECK(list_vehicle_capacity_profiles_bearer_v5(NULL) == 0 && matched());
    uint32_t page = 0, per_page = UINT32_MAX;
    int64_t id = -42;
    struct VehicleCapacityProfileBearerQuery query = {1, &page, &per_page, &id};
    expect_capacity(CAPACITY "?&merge_page=1&page=0&perPage=4294967295&id=-42", "GET", NULL, 1, 200, list);
    CHECK(list_vehicle_capacity_profiles_bearer_v5(&query) == 0 && matched() &&
          json_object_object_get_ex(getJSONResponse(), "links", &field) &&
          json_object_object_get_ex(getJSONResponse(), "meta", &field));
    query.page = query.per_page = NULL;
    id = 0;
    expect_capacity(CAPACITY "?&merge_page=1&id=0", "GET", NULL, 1, 200, list);
    CHECK(list_vehicle_capacity_profiles_bearer_v5(&query) == 0 && matched());
    expect_capacity(query_item, "GET", NULL, 0, 404, "{\"message\":\"missing\"}");
    CHECK(get_vehicle_capacity_profile_v5("id/7 &#") == ERR_CURL_RESP && captured() && !getJSONResponse());
    expect_capacity(bearer_get, "GET", NULL, 1, 302, profile);
    CHECK(get_vehicle_capacity_profile_bearer_v5(INT64_MIN) == ERR_CURL_RESP && captured() && !getJSONResponse());
    const char *invalid[] = {"{}", "{\"data\":null}", "{\"data\":[]}", "[]", "{} trailing", ""};
    for (size_t i = 0; i < sizeof(invalid) / sizeof(invalid[0]); ++i) {
        expect_capacity(query_item, "DELETE", NULL, 0, 200, invalid[i]);
        CHECK(delete_vehicle_capacity_profile_v5("id/7 &#") == ERR_JSON && captured() && !getJSONResponse());
    }
    expect_capacity(bearer_list, "GET", NULL, 1, 200, "{\"data\":[null]}");
    CHECK(list_vehicle_capacity_profiles_bearer_v5(NULL) == ERR_JSON && captured() && !getJSONResponse());
    expect_capacity(bearer_get, "GET", NULL, 1, 200, profile);
    CHECK(get_vehicle_capacity_profile_bearer_v5(INT64_MIN) == 0 && matched() && !getErrorCode());
    expect(NULL, NULL, NULL, 0, NULL, NULL);
    query.merge_page = 2;
    CHECK(list_vehicle_capacity_profiles_bearer_v5(&query) == ERR_PARAM && !transfers);
    CHECK(get_vehicle_capacity_profile_bearer_v5(0) == ERR_PARAM && !transfers);
    CHECK(delete_vehicle_capacity_profile_bearer_v5(0) == ERR_PARAM && !transfers);
    CHECK(get_vehicle_capacity_profile_v5(NULL) == ERR_PARAM && !transfers);
    CHECK(delete_vehicle_capacity_profile_v5("..") == ERR_PARAM && !transfers);
    CHECK(create_vehicle_capacity_profile_v5("{} trailing") == ERR_PARAM && !transfers);
    CHECK(create_vehicle_capacity_profile_bearer_v5("[]") == ERR_PARAM && !transfers);
done:
    return result;
}

int __real_main(int argc, char **argv);

static void expect_route_assignment(const char *response, long status)
{
    expect("https://api.route4me.com/api.v4/route.php", "PUT", NULL, 0,
           "{\"parameters\":{\"vehicle_id\":\"van\\\"7\"}}", response);
    exact_url = "https://api.route4me.com/api.v4/route.php?route_id=r%2F7%20%26%3F&api_key=test%26demo";
    response_code = status;
}

static int check_route_assignment(void)
{
    int result = 0;
    const char *route = "r/7 &?", *vehicle = "van\"7";
    const char response[] = "{ \"route_id\":\"r/7 &?\",\"parameters\":{\"vehicle_id\":\"van\\\"7\"},"
                            "\"addresses\":[{\"sequence_no\":2},{\"sequence_no\":5}],\"future\":null }\n";
    json_object *parameters = NULL, *field = NULL;
    expect_route_assignment(response, 200);
    CHECK(assign_vehicle_to_route_v4(route, vehicle) == 0 && matched() &&
          json_object_object_get_ex(getJSONResponse(), "parameters", &parameters) &&
          json_object_object_get_ex(parameters, "vehicle_id", &field) && !strcmp(json_object_get_string(field), vehicle));
    CHECK(json_object_object_get_ex(getJSONResponse(), "addresses", &field) && json_object_array_length(field) == 2 &&
          json_object_object_get_ex(getJSONResponse(), "future", &field) && !field);
    expect_route_assignment("[]", 200);
    CHECK(assign_vehicle_to_route_v4(route, vehicle) == ERR_JSON && captured() && !getJSONResponse());
    expect_route_assignment("{} trailing", 200);
    CHECK(assign_vehicle_to_route_v4(route, vehicle) == ERR_JSON && captured() && !getJSONResponse());
    expect_route_assignment(response, 303);
    CHECK(assign_vehicle_to_route_v4(route, vehicle) == ERR_CURL_RESP && transfers == 1 && !mismatch && !getJSONResponse());
    expect_route_assignment(response, 404);
    CHECK(assign_vehicle_to_route_v4(route, vehicle) == ERR_CURL_RESP && transfers == 1 && !mismatch);
    expect(NULL, NULL, NULL, 0, NULL, NULL);
    CHECK(assign_vehicle_to_route_v4(NULL, vehicle) == ERR_PARAM && assign_vehicle_to_route_v4(route, "") == ERR_PARAM &&
          assign_vehicle_to_route_v4("", vehicle) == ERR_PARAM && assign_vehicle_to_route_v4(route, NULL) == ERR_PARAM && !transfers);
done:
    return result;
}

int __wrap_main(void)
{
    char key[] = "test&demo";
    const char *const plain[] = {"api_key=test%26demo"};
    const char *const paged[] = {"api_key=test%26demo", "with_pagination=1", "page=2", "per_page=10"};
    const char *const unpaged[] = {"api_key=test%26demo", "with_pagination=0", "page=1", "per_page=100"};
    const char create[] = "{ \"name\": \"sample profile\", \"root_member_id\": 17 }";
    const char patch[] = "{ \"name\": \"new name\" }\n";
    const char profile[] = "{\"id\":\"test-profile\",\"name\":\"sample profile\"}";
    const char id[] = "id/7 &#";
    int result = 0;
    json_object *ids = NULL;
    char legacy_key[] = "offline";
    const char *const legacy_page[] = {"api_key=offline", "offset=3", "limit=4"};
    struct Limit limit = { .offset = 3, .limit = 4 };
    char empty_key[] = "";
    long job_http_status = -1;
    char *args[] = {"VehicleOperations", "assign-route-v4", "r/7 &?", "van\"7", NULL};
    expect_route_assignment("{\"route_id\":\"r/7 &?\",\"parameters\":{\"vehicle_id\":\"van\\\"7\"}}", 200);
    if (setenv("ROUTE4ME_API_KEY", key, 1) || __real_main(4, args) != EXIT_SUCCESS || transfers != 1 || mismatch)
        return 1;
    init(empty_key, 0);
    expect(NULL, NULL, NULL, 0, NULL, NULL);
    CHECK(assign_vehicle_to_route_v4("r", "v") == ERR_PARAM && !transfers);
    CHECK(get_vehicle_capacity_profile_v5("id") == ERR_PARAM && !transfers);
    CHECK(list_vehicle_capacity_profiles_bearer_v5(NULL) == ERR_PARAM && !transfers);
    CHECK(get_vehicle_job_result_bearer_v5("job", &job_http_status) == ERR_PARAM && !job_http_status && !transfers);
    cleanUp();
    init(legacy_key, 0);
    expect("https://www.route4me.com/api/vehicles/view_vehicles.php", "GET", legacy_page, 3, NULL, "[]");
    CHECK(get_vehicles(&limit) == 0 && matched());
    cleanUp();
    init(key, 0);
    CHECK(check_capacity_profiles() == 0);
    CHECK(check_route_assignment() == 0);
    CHECK(check_vehicle_job_bearer() == 0);

    const char *const gps_query[] = {"api_key=test%26demo", "format=json", "vehicle_id=id%2F7%20%26%23"};
    expect(GPS_HISTORY, "GET", gps_query, 3, NULL, "[{\"sample\":1}]");
    CHECK(get_vehicle_gps_history_v5(id) == 0 && matched());
    CHECK(json_object_is_type(getJSONResponse(), json_type_array) && json_object_array_length(getJSONResponse()) == 1);

    expect(GPS_HISTORY, "GET", gps_query, 3, NULL, "{\"error\":true}");
    response_code = 403;
    CHECK(get_vehicle_gps_history_v5(id) == ERR_CURL_RESP && transfers == 1 && !mismatch && !getJSONResponse());
    expect(GPS_HISTORY, "GET", gps_query, 3, NULL, "{} trailing");
    CHECK(get_vehicle_gps_history_v5(id) == ERR_JSON && captured() && !getJSONResponse());
    expect(GPS_HISTORY, "GET", gps_query, 3, NULL, "");
    CHECK(get_vehicle_gps_history_v5(id) == ERR_JSON && captured() && !getJSONResponse());

    expect(GPS_HISTORY, "GET", gps_query, 3, NULL, "{\"sequence\":7}");
    CHECK(get_vehicle_gps_history_v5(id) == 0 && matched() && getErrorCode() == 0);
    json_object *sequence = NULL;
    CHECK(json_object_object_get_ex(getJSONResponse(), "sequence", &sequence) && json_object_get_int(sequence) == 7);
    json_object *last_history = getJSONResponse();
    CHECK(get_vehicle_gps_history_v5(NULL) == ERR_PARAM && get_vehicle_gps_history_v5("") == ERR_PARAM &&
          getJSONResponse() == last_history && transfers == 1);

    expect(COLLECTION, "GET", paged, 4, NULL, "{\"data\":[],\"total\":0}");
    CHECK(list_vehicle_profiles(1, 2, 10) == 0 && matched());
    expect(COLLECTION, "GET", unpaged, 4, NULL, "[]");
    CHECK(list_vehicle_profiles(0, 1, 100) == 0 && matched());
    CHECK(json_object_is_type(getJSONResponse(), json_type_array));

    struct VehicleProfileQuery profile_query = {0};
    const char collection[] = "{\"results\":[{\"name\":\"Service van\"}]}";
    expect(COLLECTION, "GET", plain, 1, NULL, collection);
    CHECK(list_vehicle_profiles_v5(NULL) == 0 && matched());
    json_object *results = NULL;
    CHECK(json_object_object_get_ex(getJSONResponse(), "results", &results) &&
          json_object_is_type(results, json_type_array) && json_object_array_length(results) == 1);
    expect(COLLECTION, "GET", plain, 1, NULL, collection);
    CHECK(list_vehicle_profiles_v5(&profile_query) == 0 && matched());
    int pagination_flag = 0;
    int64_t filter_id = INT64_C(9000000001);
    profile_query.with_pagination = &pagination_flag;
    profile_query.id = &filter_id;
    const char *const filtered[] = {"api_key=test%26demo", "with_pagination=0", "id=9000000001"};
    expect(COLLECTION, "GET", filtered, 3, NULL, collection);
    CHECK(list_vehicle_profiles_v5(&profile_query) == 0 && matched());
    pagination_flag = 1;
    profile_query = (struct VehicleProfileQuery){.page = 2, .per_page = 10, .with_pagination = &pagination_flag};
    expect(COLLECTION, "GET", paged, 4, NULL, "{\"data\":[],\"current_page\":2}");
    CHECK(list_vehicle_profiles_v5(&profile_query) == 0 && matched());
    const char *const per_page_only[] = {"api_key=test%26demo", "per_page=17"};
    profile_query = (struct VehicleProfileQuery){.per_page = 17};
    expect(COLLECTION, "GET", per_page_only, 2, NULL, "[] trailing");
    CHECK(list_vehicle_profiles_v5(&profile_query) == ERR_JSON && transfers == 1 && !mismatch &&
          !getJSONResponse() && getRawResponse() && !strcmp(getRawResponse(), reply));
    expect(NULL, NULL, NULL, 0, NULL, NULL);
    pagination_flag = 2;
    profile_query.with_pagination = &pagination_flag;
    CHECK(list_vehicle_profiles_v5(&profile_query) == ERR_PARAM && transfers == 0);
    profile_query = (struct VehicleProfileQuery){.page = -1};
    CHECK(list_vehicle_profiles_v5(&profile_query) == ERR_PARAM && transfers == 0);

    expect(COLLECTION, "POST", plain, 1, create, profile);
    CHECK(create_vehicle_profile(create) == 0 && matched());
    expect(ITEM, "GET", plain, 1, NULL, profile);
    CHECK(get_vehicle_profile(id) == 0 && matched());
    expect(ITEM, "PATCH", plain, 1, patch, "{\"name\":\"new name\"}");
    CHECK(update_vehicle_profile(id, patch) == 0 && matched());
    expect(ITEM, "DELETE", plain, 1, NULL, "{\"id\":\"test-profile\",\"deleted\":true}");
    CHECK(delete_vehicle_profile(id) == 0 && matched());

    const char capacity_page[] = "{\"data\":[{\"vehicle_capacity_profile_id\":42}],\"links\":{},\"meta\":{}}";
    expect(CAPACITY, "GET", plain, 1, NULL, capacity_page);
    CHECK(list_vehicle_capacity_profiles_v5(NULL) == 0 && matched());
    json_object *data = NULL;
    CHECK(json_object_object_get_ex(getJSONResponse(), "data", &data) &&
          json_object_is_type(data, json_type_array) && json_object_array_length(data) == 1);
    struct VehicleSort capacity_sort = {"max_volume", "desc"};
    int merge = 0;
    struct VehicleCapacityProfileQuery capacity = {.page = 2, .per_page = 10, .id = INT64_C(7200000000),
        .merge_pages = &merge, .filters_json = "{\"search_query\":\"A & B\"}", .sort = &capacity_sort, .sort_count = 1};
    const char *const capacity_fields[] = {"api_key=test%26demo", "page=2", "per_page=10", "merge_pages=false",
        "filters=%7B%22search_query%22%3A%22A%20%26%20B%22%7D", "order_by%5B0%5D%5B0%5D=max_volume",
        "order_by%5B0%5D%5B1%5D=desc", "id=7200000000"};
    expect(CAPACITY, "GET", capacity_fields, 8, NULL, capacity_page);
    CHECK(list_vehicle_capacity_profiles_v5(&capacity) == 0 && matched());
    merge = 1;
    capacity = (struct VehicleCapacityProfileQuery){.merge_pages = &merge};
    const char *const merged[] = {"api_key=test%26demo", "merge_pages=true"};
    expect(CAPACITY, "GET", merged, 2, NULL, "{\"data\":[]}");
    CHECK(list_vehicle_capacity_profiles_v5(&capacity) == 0 && matched());
    const char capacity_patch[] = "{ \"max_weight\" : 250 }\n";
    expect(CAPACITY "/id%2F7%20%26%23", "PATCH", plain, 1, capacity_patch, "{\"data\":{\"max_weight\":250}}");
    CHECK(update_vehicle_capacity_profile_v5(id, capacity_patch) == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "data", &data) && json_object_is_type(data, json_type_object));
    expect(CAPACITY "/id%2F7%20%26%23", "PATCH", plain, 1, capacity_patch, "{} trailing");
    CHECK(update_vehicle_capacity_profile_v5(id, capacity_patch) == ERR_JSON && !mismatch && transfers == 1 &&
          !getJSONResponse() && getRawResponse() && !strcmp(getRawResponse(), reply));
    expect(NULL, NULL, NULL, 0, NULL, NULL);
    merge = -1;
    CHECK(list_vehicle_capacity_profiles_v5(&capacity) == ERR_PARAM);
    capacity = (struct VehicleCapacityProfileQuery){.per_page = -1};
    CHECK(list_vehicle_capacity_profiles_v5(&capacity) == ERR_PARAM);
    CHECK(update_vehicle_capacity_profile_v5("..", capacity_patch) == ERR_PARAM);
    CHECK(update_vehicle_capacity_profile_v5(id, NULL) == ERR_PARAM && transfers == 0);

    const char vehicle[] = "{ \"vehicle_alias\" : \"Van A\" }\n";
    const char php_create[] = "{ \"vehicle_name\": \"Van 4\", \"vehicle_alias\": \"West\" }\n";
    const char php_url[] = "https://api.route4me.com/api.v4/vehicle.php";
    const char php_reply[] = "{\"status\":true,\"vehicle_guid\":\"vehicle-4\",\"new\":true}";
    expect(php_url, "POST", plain, 1, php_create, php_reply);
    CHECK(create_vehicle_v4(php_create) == 0 && matched());
    json_object *guid = NULL, *created = NULL, *status = NULL;
    CHECK(json_object_object_get_ex(getJSONResponse(), "vehicle_guid", &guid) &&
          !strcmp(json_object_get_string(guid), "vehicle-4"));
    CHECK(json_object_object_get_ex(getJSONResponse(), "new", &created) && json_object_get_boolean(created));
    CHECK(json_object_object_get_ex(getJSONResponse(), "status", &status) && json_object_get_boolean(status));
    expect(php_url, "POST", plain, 1, php_create, "{} trailing");
    CHECK(create_vehicle_v4(php_create) == ERR_JSON && !mismatch && transfers == 1 &&
          !getJSONResponse() && getRawResponse() && !strcmp(getRawResponse(), reply));
    const char legacy_item[] = LEGACY_VEHICLES "/id%2F7%20%26%23";
    const char legacy_record[] = "{\"vehicle_id\":\"id/7 &#\",\"vehicle_alias\":\"Van A\",\"is_deleted\":false}";
    const char legacy_change[] = "{ \"vehicle_id\" : \"id/7 &#\", \"vehicle_alias\" : \"Van B\" }\n";
    const char legacy_updated[] = "{\"vehicle_id\":\"id/7 &#\",\"vehicle_alias\":\"Van B\"}";
    expect(LEGACY_VEHICLES, "POST", plain, 1, vehicle, legacy_record);
    CHECK(create_legacy_vehicle(vehicle) == 0 && matched());
    expect(legacy_item, "GET", plain, 1, NULL, legacy_record);
    CHECK(get_legacy_vehicle(id) == 0 && matched());
    expect(legacy_item, "PUT", plain, 1, legacy_change, legacy_updated);
    CHECK(update_legacy_vehicle(id, legacy_change) == 0 && matched());
    const char alias_only[] = "{\"vehicle_alias\":\"Van B\"}";
    expect(legacy_item, "PUT", plain, 1, alias_only, legacy_updated);
    CHECK(update_legacy_vehicle(id, alias_only) == 0 && matched());
    json_object *legacy_alias = NULL;
    CHECK(json_object_object_get_ex(getJSONResponse(), "vehicle_alias", &legacy_alias) &&
          !strcmp(json_object_get_string(legacy_alias), "Van B"));
    expect(legacy_item, "DELETE", plain, 1, NULL, "{\"vehicle_id\":\"id/7 &#\",\"is_deleted\":true}");
    CHECK(delete_legacy_vehicle(id) == 0 && matched());
    json_object *deleted = NULL;
    CHECK(json_object_object_get_ex(getJSONResponse(), "is_deleted", &deleted) && json_object_get_boolean(deleted));
    expect(legacy_item, "GET", plain, 1, NULL, "{} trailing");
    CHECK(get_legacy_vehicle(id) == ERR_JSON && !mismatch && transfers == 1 && !getJSONResponse() &&
          getRawResponse() && !strcmp(getRawResponse(), reply));
    const char vehicle_patch[] = "{ \"vehicle_alias\" : \"West & North\" }\n";
    const char search[] = "{\"vehicle_ids\":[\"v1\"],\"lat\":41.1,\"lng\":-72.1}";
    const char assignment[] = "{\"vehicle_id\":\"v1\",\"assigned_member_id\":7,\"expires_at\":1900000000}";
    const char item[] = VEHICLES "/id%2F7%20%26%23";
    const char returned[] = "{\"vehicle_id\":\"v1\"}";
    expect(VEHICLES, "POST", plain, 1, vehicle, returned);
    CHECK(create_vehicle_v5(vehicle) == 0 && matched());
    json_object *vehicle_id = NULL;
    CHECK(json_object_object_get_ex(getJSONResponse(), "vehicle_id", &vehicle_id));
    CHECK(!strcmp(json_object_get_string(vehicle_id), "v1"));
    expect(item, "GET", plain, 1, NULL, returned);
    CHECK(get_vehicle_v5(id) == 0 && matched());
    expect(item, "PATCH", plain, 1, vehicle_patch, returned);
    CHECK(update_vehicle_v5(id, vehicle_patch) == 0 && matched());
    expect(item, "DELETE", plain, 1, NULL, returned);
    CHECK(delete_vehicle_v5(id) == 0 && matched());
    expect(VEHICLES "/search", "POST", plain, 1, search, "[]");
    CHECK(search_vehicles_v5(search) == 0 && matched());
    CHECK(json_object_is_type(getJSONResponse(), json_type_array));
    expect(VEHICLES "/assign", "POST", plain, 1, assignment, "{\"order_id\":17}");
    CHECK(assign_vehicle_to_member_v5(assignment) == 0 && matched());
    const char bulk_changes[] = "{ \"vehicles\": [ {\"vehicle_id\":\"v1\",\"vehicle_alias\":\"New van\"},"
                                "{\"vehicle_id\":\"v2\",\"vehicle_model_year\":2020} ] }\n";
    expect(VEHICLES "/bulk/update", "POST", plain, 1, bulk_changes, "{}");
    CHECK(bulk_update_vehicles_v5(bulk_changes) == 0 && matched() && json_object_is_type(getJSONResponse(), json_type_object));
    const char *const orders[] = {"{ \"vehicle_id\" : \"v1\", \"lat\" : 71, \"lng\" : 72 }",
                                  "{\"vehicle_ids\":[\"v1\",\"v2\"],\"lat\":71,\"lng\":72}\n"};
    const char order[] = "{\"vehicle_id\":\"v1\",\"order_id\":7000000000}";
    for (size_t i = 0; i < sizeof(orders) / sizeof(orders[0]); ++i) {
        expect(VEHICLES "/execute", "POST", plain, 1, orders[i], order);
        CHECK(execute_vehicle_order_v5(orders[i]) == 0 && matched());
        json_object *order_id = NULL;
        CHECK(json_object_object_get_ex(getJSONResponse(), "order_id", &order_id) &&
              json_object_get_int64(order_id) == INT64_C(7000000000));
    }
    const char execution_id[] = "0123456789abcdef0123456789abcdef";
    const char *const execution_query[] = {"lat=12.5", "lng=-73.25", "id=0123456789abcdef0123456789abcdef"};
    const char *const execution_key[] = {"api_key=test%26demo", "lat=12.5", "lng=-73.25",
                                         "id=0123456789abcdef0123456789abcdef"};
    for (int token = 0; token <= 1; ++token) {
        enum VehicleOrderAuthentication auth = token ? VEHICLE_ORDER_BEARER : VEHICLE_ORDER_QUERY_KEY;
        const char *const *query = token ? execution_query : execution_key;
        size_t count = token ? 3 : 4;
        const int codes[] = {404, 406, 200, 200};
        const char *const replies[] = {"{\"message\":\"missing\"}", "{\"message\":\"invalid\"}", "{} trailing", order};
        const int results[] = {ERR_CURL_RESP, ERR_CURL_RESP, ERR_JSON, 0};
        for (size_t i = 0; i < sizeof(codes) / sizeof(codes[0]); ++i) {
            expect(VEHICLES "/execute", "GET", query, count, NULL, replies[i]);
            expect_bearer = token;
            expect_accept = 1;
            response_code = codes[i];
            CHECK(execute_vehicle_order_at_v5(auth, execution_id, 12.5, -73.25) == results[i] && captured());
            if (results[i]) {
                CHECK(!getJSONResponse() && getErrorCode() == results[i]);
            } else {
                json_object *order_id = NULL;
                CHECK(!getErrorCode() && json_object_object_get_ex(getJSONResponse(), "order_id", &order_id));
                CHECK(json_object_get_int64(order_id) == INT64_C(7000000000));
            }
        }
    }
    expect(NULL, NULL, NULL, 0, NULL, NULL);
    CHECK(execute_vehicle_order_at_v5(VEHICLE_ORDER_QUERY_KEY, NULL, 0, 0) == ERR_PARAM);
    CHECK(execute_vehicle_order_at_v5(VEHICLE_ORDER_BEARER, "invalid", 0, 0) == ERR_PARAM);
    CHECK(execute_vehicle_order_at_v5(VEHICLE_ORDER_QUERY_KEY, execution_id, 91, 0) == ERR_PARAM);
    CHECK(execute_vehicle_order_at_v5(VEHICLE_ORDER_BEARER, execution_id, NAN, 0) == ERR_PARAM);
    CHECK(execute_vehicle_order_at_v5(VEHICLE_ORDER_BEARER, execution_id, 0, 181) == ERR_PARAM);
    CHECK(transfers == 0);
    expect(VEHICLES "/bulk/update", "POST", plain, 1, bulk_changes, "{} trailing");
    CHECK(bulk_update_vehicles_v5(bulk_changes) == ERR_JSON && !mismatch && transfers == 1 &&
          !getJSONResponse() && getRawResponse() && !strcmp(getRawResponse(), reply));
    expect(VEHICLES "/bulk/update", "POST", plain, 1, bulk_changes, "{\"job_id\":17}");
    response_code = 202;
    CHECK(bulk_update_vehicles_v5(bulk_changes) == 0 && matched() && !getErrorCode());
    expect(VEHICLES "/bulk/update", "POST", plain, 1, bulk_changes, "");
    response_code = 202;
    CHECK(bulk_update_vehicles_v5(bulk_changes) == 0 && captured() &&
          !getJSONResponse() && !getErrorCode() && !getErrorMessage());
    expect(VEHICLES "/bulk/update", "POST", plain, 1, bulk_changes, "{\"message\":\"rejected\"}");
    response_code = 422;
    CHECK(bulk_update_vehicles_v5(bulk_changes) == ERR_CURL_RESP && captured() &&
          !getJSONResponse() && getErrorCode() == ERR_CURL_RESP);
    expect(item, "GET", plain, 1, NULL, "{} trailing");
    CHECK(get_vehicle_v5(id) == ERR_JSON && !mismatch && transfers == 1 && !getJSONResponse());

    const struct {
        const char *endpoint;
        int (*submit)(const json_object *);
        int optional_ids;
    } actions[] = {
        {VEHICLES "/bulk/activate", bulk_activate_vehicles_v5, 1},
        {VEHICLES "/bulk/deactivate", bulk_deactivate_vehicles_v5, 1},
        {VEHICLES "/bulk/delete", bulk_delete_vehicles_v5, 0},
        {VEHICLES "/bulk/restore", bulk_restore_vehicles_v5, 1},
    };
    const char *const selected[] = {"api_key=test%26demo", "vehicle_ids%5B0%5D=A%2FB",
                                    "vehicle_ids%5B1%5D=B%20%26", "vehicle_ids%5B2%5D=A%2FB"};
    const struct {
        const char *endpoint;
        int (*query)(const json_object *);
        int (*json)(json_object *);
        const char *populated;
        enum json_type type;
    } selected_actions[] = {
        {VEHICLES "/bulk/deactivate", deactivate_vehicles_query_v5, deactivate_vehicles_json_v5,
         "[{\"vehicle_id\":\"A/B\"}]", json_type_array},
        {VEHICLES "/bulk/delete", delete_vehicles_query_v5, delete_vehicles_json_v5,
         "{\"job_id\":\"test-delete\"}", json_type_object},
        {VEHICLES "/bulk/restore", restore_vehicles_query_v5, restore_vehicles_json_v5,
         "{\"job_id\":\"test-restore\"}", json_type_object}
    };
    ids = json_tokener_parse("[\"A/B\",\"B &\",\"A/B\"]");
    CHECK(ids);
    for (size_t i = 0; i < sizeof(actions) / sizeof(actions[0]); ++i) {
        expect(actions[i].endpoint, "POST", selected, 4, NULL, "{\"message\":\"unknown vehicle\"}");
        response_code = 404;
        CHECK(actions[i].submit(ids) == ERR_CURL_RESP && captured() &&
              !getJSONResponse() && getErrorCode() == ERR_CURL_RESP);
        expect(actions[i].endpoint, "POST", selected, 4, NULL, "");
        response_code = 202;
        CHECK(actions[i].submit(ids) == 0 && captured() && !getJSONResponse() && !getErrorCode());
        expect(actions[i].endpoint, "POST", selected, 4, NULL, "{}");
        CHECK(actions[i].submit(ids) == 0 && matched() && json_object_is_type(getJSONResponse(), json_type_object));
        expect(actions[i].endpoint, "POST", plain, 1, NULL, "{}");
        if (actions[i].optional_ids) {
            CHECK(actions[i].submit(NULL) == 0 && matched());
            expect(actions[i].endpoint, "POST", plain, 1, NULL, "{\"message\":\"rejected\"}");
            response_code = 406;
            CHECK(actions[i].submit(NULL) == ERR_CURL_RESP && captured() &&
                  !getJSONResponse() && getErrorCode() == ERR_CURL_RESP);
        } else {
            CHECK(actions[i].submit(NULL) == ERR_PARAM && transfers == 0);
        }
    }
    expect(actions[2].endpoint, "POST", selected, 4, NULL, "{} trailing");
    CHECK(bulk_delete_vehicles_v5(ids) == ERR_JSON && !mismatch && transfers == 1 &&
          !getJSONResponse() && getRawResponse() && !strcmp(getRawResponse(), reply));
    expect(actions[2].endpoint, "POST", selected, 4, NULL, "{}");
    CHECK(bulk_delete_vehicles_v5(ids) == 0 && matched() && json_object_array_length(ids) == 3);
    expect(VEHICLES "/bulk/activate", "POST", NULL, 0, "{}", "{\"results\":[{\"vehicle_id\":\"A/B\"}]}");
    expect_bearer = expect_accept = 1;
    exact_url = VEHICLES "/bulk/activate?vehicle_ids%5B%5D=A%2FB&vehicle_ids%5B%5D=B%20%26&vehicle_ids%5B%5D=A%2FB";
    CHECK(activate_vehicles_query_v5(ids) == 0 && matched() && json_object_array_length(ids) == 3);
    reply = "";
    response_code = 202;
    transfers = released = 0;
    CHECK(activate_vehicles_query_v5(ids) == 0 && captured() && !getJSONResponse());
    expect(NULL, NULL, NULL, 0, NULL, NULL);
    CHECK(activate_vehicles_json_v5(ids) == ERR_PARAM && transfers == 0);
    for (size_t i = 0; i < sizeof(selected_actions) / sizeof(selected_actions[0]); ++i) {
        char ordered_url[240];
        snprintf(ordered_url, sizeof(ordered_url), "%s?vehicle_ids%%5B%%5D=A%%2FB&"
                 "vehicle_ids%%5B%%5D=B%%20%%26&vehicle_ids%%5B%%5D=A%%2FB", selected_actions[i].endpoint);
        expect(selected_actions[i].endpoint, "POST", NULL, 0, "{}", selected_actions[i].populated);
        exact_url = ordered_url;
        expect_bearer = expect_accept = 1;
        CHECK(selected_actions[i].query(ids) == 0 && matched() &&
              json_object_is_type(getJSONResponse(), selected_actions[i].type));
        expect(NULL, NULL, NULL, 0, NULL, NULL);
        CHECK(selected_actions[i].query(NULL) == ERR_PARAM && selected_actions[i].json(NULL) == ERR_PARAM);
        CHECK(selected_actions[i].json(ids) == ERR_PARAM && transfers == 0);
    }
    json_object_put(ids);

    const char uuid_array[] = "[\"0123456789abcdef0123456789abcdef\",\"FEDCBA9876543210FEDCBA9876543210\"]";
    const char uuid_body[] = "{\"vehicle_ids\":[\"0123456789abcdef0123456789abcdef\",\"FEDCBA9876543210FEDCBA9876543210\"]}";
    ids = json_tokener_parse(uuid_array);
    CHECK(ids);
    expect(VEHICLES "/bulk/activate", "POST", plain, 1, uuid_body, "");
    expect_accept = 1; response_code = 202;
    CHECK(activate_vehicles_json_v5(ids) == 0 && captured() && !getJSONResponse() && !getErrorCode());
    expect(VEHICLES "/bulk/activate", "POST", plain, 1, uuid_body, "{\"status\":false}");
    expect_accept = 1; response_code = 406;
    CHECK(activate_vehicles_json_v5(ids) == ERR_CURL_RESP && captured() && !getJSONResponse());
    CHECK(getErrorMessage() && !strcmp(getErrorMessage(), "Vehicle activation returned an unsuccessful HTTP status"));
    expect(VEHICLES "/bulk/activate", "POST", plain, 1, uuid_body, "{} trailing");
    expect_accept = 1; response_code = 202;
    CHECK(activate_vehicles_json_v5(ids) == ERR_JSON && captured() && !getJSONResponse());
    expect(VEHICLES "/bulk/activate", "POST", plain, 1, uuid_body, "{\"job_id\":\"test\"}");
    expect_accept = 1; response_code = 202;
    CHECK(activate_vehicles_json_v5(ids) == 0 && matched() && !getErrorCode());
    for (size_t i = 0; i < sizeof(selected_actions) / sizeof(selected_actions[0]); ++i) {
        expect(selected_actions[i].endpoint, "POST", plain, 1, uuid_body, "{\"status\":false}");
        expect_accept = 1;
        response_code = 406;
        CHECK(selected_actions[i].json(ids) == ERR_CURL_RESP && captured() && !getJSONResponse());
        CHECK(getErrorMessage() && !strcmp(getErrorMessage(), "Bulk vehicle action returned an unsuccessful HTTP status"));
        expect(selected_actions[i].endpoint, "POST", plain, 1, uuid_body, "");
        expect_accept = 1;
        response_code = 202;
        CHECK(selected_actions[i].json(ids) == 0 && captured() && !getJSONResponse() && !getErrorCode());
    }
    CHECK(json_object_array_length(ids) == 2);
    json_object_put(ids);
    ids = NULL;
    expect(NULL, NULL, NULL, 0, NULL, NULL);
    CHECK(activate_vehicles_query_v5(NULL) == ERR_PARAM && activate_vehicles_json_v5(NULL) == ERR_PARAM);
    CHECK(transfers == 0);
    const char *const invalid_selections[] = {"[]", "{}", "[\"ok\",null]", "[\"\"]", "[1]"};
    for (size_t i = 0; i < sizeof(invalid_selections) / sizeof(invalid_selections[0]); ++i) {
        ids = json_tokener_parse(invalid_selections[i]);
        CHECK(ids);
        expect(NULL, NULL, NULL, 0, NULL, NULL);
        for (size_t j = 0; j < sizeof(actions) / sizeof(actions[0]); ++j)
            CHECK(actions[j].submit(ids) == ERR_PARAM && transfers == 0);
        CHECK(activate_vehicles_query_v5(ids) == ERR_PARAM && activate_vehicles_json_v5(ids) == ERR_PARAM);
        CHECK(transfers == 0);
        json_object_put(ids);
        ids = NULL;
    }
    ids = json_tokener_parse("[\"0123456789abcdef0123456789abcdeZ\"]");
    CHECK(ids && activate_vehicles_json_v5(ids) == ERR_PARAM && transfers == 0);
    json_object_put(ids);
    ids = NULL;

    expect(VEHICLES "/job-tracker/status/id%2F7%20%26%23", "GET", plain, 1, NULL,
           "{\"status\":\"in_progress\"}");
    CHECK(get_vehicle_job_status(id) == 0 && matched());
    expect(VEHICLES "/job-tracker/result/id%2F7%20%26%23", "GET", plain, 1, NULL, "{\"data\":[]}");
    CHECK(get_vehicle_job_result(id) == 0 && matched());

    const char *const state[] = {"api_key=test%26demo", "show=active"};
    expect(VEHICLES, "GET", state, 2, NULL, "[]");
    CHECK(get_vehicles_by_state("active") == 0 && matched());
    CHECK(json_object_is_type(getJSONResponse(), json_type_array));

    const struct VehicleSort sorts[] = {{"vehicle_type_id", "asc"}, {"vehicle alias", "desc"}};
    struct VehiclePageQuery page = { .page = 2, .per_page = 25, .show = "all",
                                     .search_query = "A&B", .sort = sorts, .sort_count = 2 };
    const char *const options[] = {"api_key=test%26demo", "page=2", "per_page=25", "show=all", "search_query=A%26B",
        "order_by%5B0%5D%5B0%5D=vehicle_type_id", "order_by%5B0%5D%5B1%5D=asc",
        "order_by%5B1%5D%5B0%5D=vehicle%20alias", "order_by%5B1%5D%5B1%5D=desc"};
    expect(VEHICLES "/paginate", "GET", options, sizeof(options) / sizeof(options[0]), NULL, "{\"data\":[]}");
    CHECK(get_paginated_vehicles(&page) == 0 && matched());
    expect(VEHICLES "/paginate", "GET", plain, 1, NULL, "{\"data\":[]}");
    CHECK(get_paginated_vehicles(NULL) == 0 && matched());
    struct VehiclePageQuery defaults = {0};
    expect(VEHICLES "/paginate", "GET", plain, 1, NULL, "{\"data\":[]}");
    CHECK(get_paginated_vehicles(&defaults) == 0 && matched());
    struct VehiclePageQuery manual = {.page = 1};
    const char *page_fields[] = {plain[0], "page=1"};
    expect(VEHICLES "/paginate", "GET", page_fields, 2, NULL, "{\"data\":[{\"vehicle_id\":\"a\"}]}");
    CHECK(get_paginated_vehicles(&manual) == 0 && matched());
    manual.page = 2;
    page_fields[1] = "page=2";
    expect(VEHICLES "/paginate", "GET", page_fields, 2, NULL, "{\"data\":[]}");
    CHECK(get_paginated_vehicles(&manual) == 0 && matched());
    expect(VEHICLES "/paginate", "GET", plain, 1, NULL, "[] trailing");
    CHECK(get_paginated_vehicles(NULL) == ERR_JSON && !mismatch && transfers == 1 && !getJSONResponse());

    expect(NULL, NULL, NULL, 0, NULL, NULL);
    CHECK(create_vehicle_v5(NULL) == ERR_PARAM && create_vehicle_v5("") == ERR_PARAM);
    CHECK(create_legacy_vehicle(NULL) == ERR_PARAM && create_legacy_vehicle("") == ERR_PARAM);
    CHECK(create_vehicle_v4(NULL) == ERR_PARAM && create_vehicle_v4("") == ERR_PARAM);
    CHECK(update_legacy_vehicle(id, NULL) == ERR_PARAM && update_legacy_vehicle(id, "") == ERR_PARAM);
    CHECK(update_vehicle_v5(id, NULL) == ERR_PARAM && update_vehicle_v5(id, "") == ERR_PARAM);
    CHECK(search_vehicles_v5(NULL) == ERR_PARAM && search_vehicles_v5("") == ERR_PARAM);
    CHECK(bulk_update_vehicles_v5(NULL) == ERR_PARAM && bulk_update_vehicles_v5("") == ERR_PARAM);
    CHECK(execute_vehicle_order_v5(NULL) == ERR_PARAM && execute_vehicle_order_v5("") == ERR_PARAM);
    CHECK(assign_vehicle_to_member_v5(NULL) == ERR_PARAM && assign_vehicle_to_member_v5("") == ERR_PARAM);
    CHECK(get_vehicles_by_state(NULL) == ERR_PARAM && get_vehicles_by_state("") == ERR_PARAM);
    page.page = -1;
    CHECK(get_paginated_vehicles(&page) == ERR_PARAM);
    page.page = 1;
    page.per_page = -1;
    CHECK(get_paginated_vehicles(&page) == ERR_PARAM);
    page.per_page = 1;
    page.sort = NULL;
    CHECK(get_paginated_vehicles(&page) == ERR_PARAM);
    struct VehicleSort bad = {"vehicle_id", "sideways"};
    page.sort = &bad;
    page.sort_count = 1;
    CHECK(get_paginated_vehicles(&page) == ERR_PARAM);
    bad.field = NULL;
    bad.direction = "asc";
    CHECK(get_paginated_vehicles(&page) == ERR_PARAM);
    CHECK(list_vehicle_profiles(-1, 1, 1) == ERR_PARAM && list_vehicle_profiles(2, 1, 1) == ERR_PARAM);
    CHECK(list_vehicle_profiles(1, 0, 1) == ERR_PARAM && list_vehicle_profiles(1, 1, 0) == ERR_PARAM);
    CHECK(create_vehicle_profile(NULL) == ERR_PARAM && create_vehicle_profile("") == ERR_PARAM);
    CHECK(update_vehicle_profile(id, NULL) == ERR_PARAM && update_vehicle_profile(id, "") == ERR_PARAM);
    const char *invalid_ids[] = {NULL, "", ".", ".."};
    for (size_t i = 0; i < sizeof(invalid_ids) / sizeof(invalid_ids[0]); ++i) {
        CHECK(get_vehicle_v5(invalid_ids[i]) == ERR_PARAM);
        CHECK(get_legacy_vehicle(invalid_ids[i]) == ERR_PARAM);
        CHECK(update_legacy_vehicle(invalid_ids[i], vehicle) == ERR_PARAM);
        CHECK(delete_legacy_vehicle(invalid_ids[i]) == ERR_PARAM);
        CHECK(update_vehicle_v5(invalid_ids[i], vehicle_patch) == ERR_PARAM);
        CHECK(delete_vehicle_v5(invalid_ids[i]) == ERR_PARAM);
        CHECK(get_vehicle_job_status(invalid_ids[i]) == ERR_PARAM);
        CHECK(get_vehicle_job_result(invalid_ids[i]) == ERR_PARAM);
        CHECK(get_vehicle_profile(invalid_ids[i]) == ERR_PARAM);
        CHECK(update_vehicle_profile(invalid_ids[i], patch) == ERR_PARAM);
        CHECK(delete_vehicle_profile(invalid_ids[i]) == ERR_PARAM);
    }
    CHECK(transfers == 0 && !mismatch);
done:
    json_object_put(ids);
    cleanUp();
    return result;
}
