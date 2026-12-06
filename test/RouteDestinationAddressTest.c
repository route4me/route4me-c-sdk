#define _POSIX_C_SOURCE 200809L
#include <curl/curl.h>
#include <route4me.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define DESTINATION "https://api.route4me.com/api.v4/address.php?route_destination_id=9223372036854775807&route_id=zone%2F4%20%26%3F&api_key=off%26line"
#define VISITED "https://api.route4me.com/actions/address/update_address_visited.php"
#define DEPARTED "https://api.route4me.com/api/route/mark_address_departed.php"
#define ROUTE_ADDRESS "?route_id=zone%2F4%20%26%3F&address_id=9223372036854775807"
#define MEMBER "&member_id=4294967301"
#define FLAG_QUERY "https://api.route4me.com/api.v4/address.php?route_id=zone%2F4%20%26%3F&route_destination_id=9223372036854775807"
#define AUTH "&api_key=off%26line"
#define GO_ADDRESS "https://www.route4me.com/api.v4/address.php?api_key=off%26line&format=json"
#define LIST_QUERY "?offset=0&limit=20&route_id=one%20%26%20two&notes=1" AUTH
#define LIST_V5 "https://wh.route4me.com/modules/api/v5.0/routes"
#define REOPT_V3 "https://api.route4me.com/api.v3/route/reoptimize_2.php?route_id=zone%2F4%20%26%3F"
#define REOPT_V4 "https://api.route4me.com/api.v4/route.php?route_id=zone%2F4%20%26%3F"
#define GEOMETRY_QUERY "https://api.route4me.com/api.v4/route.php?api_key=off%26line&route_id=zone%2F4%20%26%3F"
#define STATUS_BASE "https://wh.route4me.com/modules/api/v5.0/route-status/"
#define STATUS_ITEM STATUS_BASE "zone%2F4%20%26%3F"
#define STATUS_AUTH "?api_key=off%26line"
#define STOP_STATUS "https://wh.route4me.com/modules/api/v5.0/route-stop-status"
#define MERGE_ACTION "https://api.route4me.com/actions/merge_routes.php" STATUS_AUTH

static const char *url, *method, *body, *expected_url, *expected_method, *expected_body, *reply;
static struct curl_slist *headers;
static curl_write_callback writer;
static void *writer_data;
static int mismatch, transfers, expect_accept, expect_urlencoded, expect_bearer;
static int expect_go_json, expect_utf8_form, expect_default_put;
static long reply_status;
static size_t reply_size;

static void expect(const char *endpoint, const char *verb, const char *payload, const char *response)
{
    expected_url = endpoint;
    expected_method = verb;
    expected_body = payload;
    reply = response;
    reply_size = response ? strlen(response) : 0;
    url = body = NULL;
    method = "GET";
    writer = NULL;
    writer_data = NULL;
    mismatch = transfers = expect_accept = expect_urlencoded = expect_bearer = 0;
    expect_go_json = expect_utf8_form = expect_default_put = 0;
    reply_status = 200;
}

static void expect_visit(const char *endpoint, const char *payload, const char *response, long status)
{
    expect(endpoint, "PUT", payload, response);
    expect_accept = 1;
    reply_status = status;
}

CURLcode __wrap_curl_easy_setopt(CURL *handle, CURLoption option, ...)
{
    (void)handle;
    va_list args;
    va_start(args, option);
    switch (option) {
        case CURLOPT_URL: url = va_arg(args, const char *); break;
        case CURLOPT_CUSTOMREQUEST: method = va_arg(args, const char *); break;
        case CURLOPT_POST: if (va_arg(args, long)) method = "POST"; break;
        case CURLOPT_POSTFIELDS: body = va_arg(args, const char *); break;
        case CURLOPT_HTTPHEADER: headers = va_arg(args, struct curl_slist *); break;
        case CURLOPT_WRITEFUNCTION: writer = va_arg(args, curl_write_callback); break;
        case CURLOPT_WRITEDATA: writer_data = va_arg(args, void *); break;
        case CURLOPT_MIMEPOST: mismatch = 1; break;
        case CURLOPT_FOLLOWLOCATION: if (va_arg(args, long) && reply_status == 303) mismatch = 1; break;
        default: break;
    }
    va_end(args);
    return CURLE_OK;
}

CURLcode __wrap_curl_easy_getinfo(CURL *handle, CURLINFO info, ...)
{
    (void)handle;
    va_list args;
    va_start(args, info);
    switch (info) {
        case CURLINFO_RESPONSE_CODE: *va_arg(args, long *) = reply_status; break;
        case CURLINFO_REDIRECT_URL:
            *va_arg(args, char **) = reply_status == 303 && transfers == 1 ? "https://example.invalid/redirect" : NULL;
            break;
        default: va_end(args); return CURLE_UNKNOWN_OPTION;
    }
    va_end(args);
    return CURLE_OK;
}

static int body_matches(void)
{
    if (!expected_body || !body)
        return expected_body == body;
    if (!expect_go_json)
        return strcmp(expected_body, body) == 0;

    /* Go's Encoder terminates the object with LF and may escape HTML characters. */
    size_t length = strlen(body);
    if (!length || body[length - 1] != '\n')
        return 0;
    struct json_tokener *tokener = json_tokener_new();
    if (!tokener)
        return 0;
    json_tokener_set_flags(tokener, JSON_TOKENER_STRICT);
    json_object *actual = json_tokener_parse_ex(tokener, body, (int)length);
    json_object *expected = json_tokener_parse(expected_body);
    int equal = actual && expected && json_tokener_get_error(tokener) == json_tokener_success &&
                json_tokener_get_parse_end(tokener) == length && json_object_equal(actual, expected);
    json_object_put(actual);
    json_object_put(expected);
    json_tokener_free(tokener);
    return equal;
}

CURLcode __wrap_curl_easy_perform(CURL *handle)
{
    (void)handle;
    ++transfers;
    if (!expected_url || !url || strcmp(url, expected_url) || !method || strcmp(method, expected_method) ||
        !writer || !reply || !body_matches()) {
        mismatch = 1;
        return CURLE_OK;
    }
    struct curl_slist *fields = headers;
    if (expect_bearer) {
        if (!fields || strcmp(fields->data, "Authorization: Bearer off&line"))
            mismatch = 1;
        fields = fields ? fields->next : NULL;
    }
    if (expect_utf8_form) {
        if (!fields || strcmp(fields->data, "Content-Type: application/x-www-form-urlencoded; charset=UTF-8") ||
            fields->next || strcmp(method, "POST") || !body)
            mismatch = 1;
    } else if (expect_urlencoded) {
        if (headers || strcmp(method, "POST") || !body)
            mismatch = 1;
    } else if (expect_default_put) {
        if (headers || strcmp(method, "PUT") || !body)
            mismatch = 1;
    } else if (expected_body) {
        if (!fields || !fields->data || strcmp(fields->data, "Content-Type: application/json"))
            mismatch = 1;
        struct curl_slist *accept = fields ? fields->next : NULL;
        if (expect_accept) {
            if (!accept || !accept->data || strcmp(accept->data, "Accept: application/json") || accept->next)
                mismatch = 1;
        } else if (accept) {
            mismatch = 1;
        }
    } else if (expect_accept) {
        struct curl_slist *accept = fields;
        if (!expect_bearer && accept && !strcmp(accept->data, "Content-Type: application/json"))
            accept = accept->next;
        if (!accept || strcmp(accept->data, "Accept: application/json") || accept->next)
            mismatch = 1;
    } else if (headers) {
        mismatch = 1;
    }
    if (!reply_status)
        return CURLE_COULDNT_CONNECT;
    if (writer((char *)reply, 1, reply_size, writer_data) != reply_size)
        mismatch = 1;
    return CURLE_OK;
}

static int matched(void)
{
    return transfers == 1 && !mismatch && !headers && getRawResponse() && !strcmp(getRawResponse(), reply);
}

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr, "Destination check failed at line %d: %s\n", __LINE__, #condition); \
    result = 1; goto done; \
} } while (0)

static void expect_rename(long status, const char *response)
{
    expect("https://api.route4me.com/actions/route/rename_route.php?format=json&api_key=off%26line", "POST",
           "route_name=Caf%C3%A9+*%7E%26%3D%2B&route_id=r%2F2+%2B", response);
    reply_status = status;
    expect_utf8_form = 1;
}

static int check_visit_bytes(void)
{
    const char *route = "zone/4 &?", *address = "stop +&/%";
    const char endpoint[] = "https://api.route4me.com/api/address/update_address_visited.php"
                            "?api_key=off%26line&route_id=zone%2F4%20%26%3F&address_id=stop%20%2B%26%2F%25";
    char set_url[256], clear_url[256];
    snprintf(set_url, sizeof(set_url), "%s&is_visited=1&member_id=-9223372036854775808", endpoint);
    snprintf(clear_url, sizeof(clear_url), "%s&is_visited=0&member_id=0", endpoint);
    const char bytes[] = {'A', '\0', (char)0xff, '\n', '\0'};
    int result = 0;
    long code = -1;
    size_t size = 99;

    expect(set_url, "PUT", NULL, bytes);
    reply_size = sizeof(bytes) - 1;
    reply_status = 206;
    CHECK(update_route_address_visited_raw(route, address, 1, INT64_MIN, &size, &code) == 0 &&
          matched() && code == 206 && size == reply_size && !memcmp(getRawResponse(), bytes, size) &&
          !getJSONResponse());
    expect(clear_url, "PUT", NULL, "");
    reply_status = 204;
    CHECK(update_route_address_visited_raw(route, address, 0, 0, &size, NULL) == 0 && matched() && !size);

    const long errors[] = {303, 403};
    for (size_t i = 0; i < sizeof(errors) / sizeof(errors[0]); ++i) {
        expect(set_url, "PUT", NULL, bytes);
        reply_size = sizeof(bytes) - 1;
        reply_status = errors[i];
        CHECK(update_route_address_visited_raw(route, address, 1, INT64_MIN, &size, &code) == ERR_CURL_RESP &&
              matched() && code == errors[i] && size == reply_size && !memcmp(getRawResponse(), bytes, size) &&
              !getJSONResponse() && getErrorCode() == ERR_CURL_RESP);
    }
    expect(set_url, "PUT", NULL, "");
    reply_status = 0;
    CHECK(update_route_address_visited_raw(route, address, 1, INT64_MIN, &size, &code) == ERR_CURL_RESP &&
          transfers == 1 && !mismatch && !size && !code && !getRawResponse() && !getJSONResponse());
    expect(clear_url, "PUT", NULL, "{\"status\":false}");
    CHECK(update_route_address_visited_raw(route, address, 0, 0, &size, &code) == 0 && matched() &&
          code == 200 && size == strlen(reply) && !getJSONResponse() && !getErrorCode());
    expect(NULL, NULL, NULL, NULL);
    CHECK(update_route_address_visited_raw("", address, 0, 0, &size, &code) == ERR_PARAM && !code && !size);
    CHECK(update_route_address_visited_raw(route, NULL, 0, 0, &size, NULL) == ERR_PARAM);
    CHECK(update_route_address_visited_raw(route, address, 2, 0, &size, NULL) == ERR_PARAM);
    CHECK(update_route_address_visited_raw(route, address, 1, 0, NULL, NULL) == ERR_PARAM && !transfers);
done:
    return result;
}

static int check_rename(void)
{
    int result = 0;
    const char *id = "r/2 +", *name = "Caf\xc3\xa9 *~&=+";
    json_object *field = NULL;
    expect_rename(200, "{\"success\":true,\"extra\":42}");
    CHECK(rename_route_v4(id, name) == 0 && matched() &&
          json_object_object_get_ex(getJSONResponse(), "extra", &field) && json_object_get_int(field) == 42);
    expect_rename(303, "{\"success\":false,\"error\":\"Rejected\"}");
    CHECK(rename_route_v4(id, name) == 0 && matched() &&
          json_object_object_get_ex(getJSONResponse(), "success", &field) && !json_object_get_boolean(field));
    expect_rename(200, "{\"success\":null,\"error\":null}");
    CHECK(rename_route_v4(id, name) == 0 && matched());
    expect_rename(201, "null");
    CHECK(rename_route_v4(id, name) == 0 && matched() && !getJSONResponse());
    const char *invalid[] = {"[]", "{\"success\":1}", "{\"error\":{}}", "{} trailing"};
    for (size_t i = 0; i < sizeof(invalid) / sizeof(invalid[0]); ++i) {
        expect_rename(200, invalid[i]);
        CHECK(rename_route_v4(id, name) == ERR_JSON && matched() && !getJSONResponse());
    }
    expect_rename(304, "{}");
    CHECK(rename_route_v4(id, name) == ERR_CURL_RESP && !mismatch && transfers == 1 && !headers && !getJSONResponse());
    expect_rename(200, "{}");
    CHECK(rename_route_v4(id, name) == 0 && matched() && !getErrorCode());
    expect(NULL, NULL, NULL, NULL);
    CHECK(rename_route_v4(NULL, name) == ERR_PARAM && rename_route_v4("", name) == ERR_PARAM &&
          rename_route_v4(id, NULL) == ERR_PARAM && rename_route_v4(id, "") == ERR_PARAM && !transfers);
done:
    return result;
}

static int check_route_geometry(void)
{
    int result = 0;
    const char route[] = "zone/4 &?";
    const char points[] = GEOMETRY_QUERY "&route_path_output=Points";
    const char compressed[] = GEOMETRY_QUERY "&route_path_output=Points&compress_path_points=true";
    const char directions[] = GEOMETRY_QUERY "&directions=1";
    const char recompute[] = REOPT_V4 AUTH "&recompute_directions=1";
    const char query[] = "{ \"addresses\":[{\"lat\":0,\"lng\":-3.5}], \"parameters\":{\"metric\":1}, \"extra\":true }\n";
    const char update[] = "{ \"parameters\":{\"travel_mode\":\"Driving\"}, \"extra\":\"north & west\" }\n";
    const char point_list[] = "{\"path\":[{\"lat\":0,\"lng\":-3.5}],\"route_id\":\"r7\",\"extra\":{\"count\":1}}";
    json_object *field = NULL, *value = NULL;

    expect(points, "POST", query, point_list);
    CHECK(request_route_geometry_v4(ROUTE_GEOMETRY_POINTS, route, query) == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "path", &field) &&
          json_object_is_type(field, json_type_array) && json_object_array_length(field) == 1 &&
          json_object_object_get_ex(json_object_array_get_idx(field, 0), "lng", &value) &&
          json_object_get_double(value) == -3.5);
    CHECK(json_object_object_get_ex(getJSONResponse(), "extra", &field) &&
          json_object_object_get_ex(field, "count", &value) && json_object_get_int(value) == 1);
    expect(compressed, "POST", "{}", "{\"path\":\"encoded-path\",\"route_id\":\"r7\"}");
    reply_status = 201;
    CHECK(request_route_geometry_v4(ROUTE_GEOMETRY_COMPRESSED_POINTS, route, "{}") == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "path", &field) &&
          json_object_is_type(field, json_type_string) && !strcmp(json_object_get_string(field), "encoded-path"));
    expect(directions, "POST", query, "{\"path\":null,\"directions\":[{\"instruction\":\"turn left\"}]}");
    CHECK(request_route_geometry_v4(ROUTE_GEOMETRY_DIRECTIONS, route, query) == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "path", &field) && !field &&
          json_object_object_get_ex(getJSONResponse(), "directions", &field) &&
          json_object_object_get_ex(json_object_array_get_idx(field, 0), "instruction", &value) &&
          !strcmp(json_object_get_string(value), "turn left"));
    expect(recompute, "PUT", update, "{\"route_id\":\"r7\",\"path\":null}");
    reply_status = 202;
    CHECK(request_route_geometry_v4(ROUTE_GEOMETRY_RECOMPUTE, route, update) == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "route_id", &field) &&
          !strcmp(json_object_get_string(field), "r7"));

    const char *const bad_responses[] = {"null", "[]", "{} trailing"};
    for (size_t i = 0; i < sizeof(bad_responses) / sizeof(bad_responses[0]); ++i) {
        expect(points, "POST", "{}", bad_responses[i]);
        CHECK(request_route_geometry_v4(ROUTE_GEOMETRY_POINTS, route, "{}") == ERR_JSON &&
              matched() && !getJSONResponse());
    }
    expect(recompute, "PUT", update, "{}");
    reply_status = 303;
    CHECK(request_route_geometry_v4(ROUTE_GEOMETRY_RECOMPUTE, route, update) == ERR_CURL_RESP &&
          transfers == 1 && !mismatch && !headers && !getJSONResponse());
    expect(directions, "POST", "{}", "{}");
    CHECK(request_route_geometry_v4(ROUTE_GEOMETRY_DIRECTIONS, route, "{}") == 0 && matched() && !getErrorCode());

    expect(NULL, NULL, NULL, NULL);
    const char *const bad_inputs[] = {NULL, "", "null", "[]", "{} trailing"};
    for (size_t i = 0; i < sizeof(bad_inputs) / sizeof(bad_inputs[0]); ++i)
        CHECK(request_route_geometry_v4(ROUTE_GEOMETRY_POINTS, route, bad_inputs[i]) == ERR_PARAM);
    CHECK(request_route_geometry_v4(ROUTE_GEOMETRY_COMPRESSED_POINTS, NULL, "{}") == ERR_PARAM);
    CHECK(request_route_geometry_v4(ROUTE_GEOMETRY_RECOMPUTE, "", "{}") == ERR_PARAM);
    CHECK(request_route_geometry_v4((enum RouteGeometryOperation)-1, route, "{}") == ERR_PARAM && !transfers);
done:
    return result;
}

static void expect_remove(const char *response, long status)
{
    expect("https://www.route4me.com/api.v4/route.php?api_key=off%26line&format=json"
           "&route_destination_id=stop+%2B%22%5C%3F&route_id=zone%2F4+%26%3C", "DELETE",
           "{\"RouteID\":\"zone/4 &<\",\"RouteDestinationID\":\"stop +\\\"\\\\?\"}", response);
    expect_go_json = 1;
    reply_status = status;
}

static int check_remove_address(void)
{
    int result = 0;
    const char route[] = "zone/4 &<", dest[] = "stop +\"\\?";
    json_object *field = NULL;

    for (int deleted = 0; deleted <= 1; ++deleted) {
        expect_remove(deleted ? "{\"deleted\":true,\"extra\":7}" : "{\"deleted\":false,\"extra\":7}", 200);
        CHECK(remove_address_from_route(route, dest) == 0 && matched());
        CHECK(json_object_object_get_ex(getJSONResponse(), "deleted", &field) &&
              json_object_is_type(field, json_type_boolean) && json_object_get_boolean(field) == deleted);
        CHECK(json_object_object_get_ex(getJSONResponse(), "extra", &field) && json_object_get_int(field) == 7);
    }
    expect_remove("{}", 200);
    CHECK(remove_address_from_route(route, dest) == 0 && matched() &&
          json_object_is_type(getJSONResponse(), json_type_object) &&
          !json_object_object_get_ex(getJSONResponse(), "deleted", &field));
    expect_remove("{\"deleted\":null}", 200);
    CHECK(remove_address_from_route(route, dest) == 0 && matched() &&
          json_object_object_get_ex(getJSONResponse(), "deleted", &field) && !field);
    expect_remove("null", 200);
    CHECK(remove_address_from_route(route, dest) == 0 && matched() && !getJSONResponse());

    const char *const bad_replies[] = {"[]", "{\"deleted\":1}", "{\"deleted\":\"false\"}", "{} trailing"};
    for (size_t i = 0; i < sizeof(bad_replies) / sizeof(bad_replies[0]); ++i) {
        expect_remove(bad_replies[i], 200);
        CHECK(remove_address_from_route(route, dest) == ERR_JSON && matched() && !getJSONResponse());
    }
    const long bad_statuses[] = {201, 204, 403};
    for (size_t i = 0; i < sizeof(bad_statuses) / sizeof(bad_statuses[0]); ++i) {
        expect_remove(bad_statuses[i] == 204 ? "" : "{\"errors\":[\"request declined\"]}", bad_statuses[i]);
        CHECK(remove_address_from_route(route, dest) == ERR_CURL_RESP &&
              transfers == 1 && !mismatch && !headers && !getJSONResponse());
    }
    expect_remove("{\"deleted\":true}", 200);
    CHECK(remove_address_from_route(route, dest) == 0 && matched() && !getErrorCode());

    expect(NULL, NULL, NULL, NULL);
    CHECK(remove_address_from_route(NULL, dest) == ERR_PARAM && remove_address_from_route("", dest) == ERR_PARAM);
    CHECK(remove_address_from_route(route, NULL) == ERR_PARAM && remove_address_from_route(route, "") == ERR_PARAM);
    CHECK(!transfers);
done:
    return result;
}

static int check_address_update(void)
{
    int result = 0;
    json_object *address = NULL, *original = NULL, *field = NULL;
    const char full[] = "{\"route_id\":\"zone /+&?\",\"route_destination_id\":9223372036854775807,"
                        "\"alias\":\"North gate\",\"is_visited\":false,\"lat\":0,\"extra\":{\"value\":\"A&B\"}}";
    const char updated[] = "{\"alias\":\"North gate\",\"route_destination_id\":9223372036854775807,"
                           "\"custom_fields\":{\"bay\":\"A\"},\"response_extra\":17}";
    const struct {
        const char *input, *url;
    } cases[] = {
        {full, GO_ADDRESS "&route_destination_id=9223372036854775807&route_id=zone+%2F%2B%26%3F"},
        {"{\"route_id\":\"A\\u0000B+C\"}", GO_ADDRESS "&route_id=A%00B%2BC"},
        {"{\"route_destination_id\":1.5}", GO_ADDRESS "&route_destination_id=1.5"},
        {"{\"route_id\":\"\",\"route_destination_id\":0}", GO_ADDRESS "&route_destination_id=0"},
        {"{\"alias\":\"Only supplied field\"}", GO_ADDRESS},
        {"{}", GO_ADDRESS}
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        address = json_tokener_parse(cases[i].input);
        original = json_tokener_parse(cases[i].input);
        expect(cases[i].url, "PUT", cases[i].input, updated);
        expect_go_json = 1;
        CHECK(address && original && update_route_address_v4(address) == 0 && matched());
        CHECK(json_object_equal(address, original));
        CHECK(json_object_object_get_ex(getJSONResponse(), "alias", &field) &&
              !strcmp(json_object_get_string(field), "North gate"));
        CHECK(json_object_object_get_ex(getJSONResponse(), "response_extra", &field) &&
              json_object_get_int(field) == 17);
        json_object_put(address);
        json_object_put(original);
        address = original = NULL;
    }
    address = json_tokener_parse(full);
    original = json_tokener_parse(full);
    CHECK(address && original);
    const char *const bad_replies[] = {"[]", "false", "{} trailing"};
    for (size_t i = 0; i < sizeof(bad_replies) / sizeof(bad_replies[0]); ++i) {
        expect(cases[0].url, "PUT", full, bad_replies[i]);
        expect_go_json = 1;
        CHECK(update_route_address_v4(address) == ERR_JSON && matched() && !getJSONResponse());
    }
    const long bad_statuses[] = {201, 204, 303, 403};
    for (size_t i = 0; i < sizeof(bad_statuses) / sizeof(bad_statuses[0]); ++i) {
        expect(cases[0].url, "PUT", full, bad_statuses[i] == 204 ? "" : "{}");
        expect_go_json = 1;
        reply_status = bad_statuses[i];
        CHECK(update_route_address_v4(address) == ERR_CURL_RESP &&
              transfers == 1 && !mismatch && !headers && !getJSONResponse());
    }
    expect(cases[0].url, "PUT", full, "null");
    expect_go_json = 1;
    CHECK(update_route_address_v4(address) == 0 && matched() && !getJSONResponse() && !getErrorCode());
    expect(cases[0].url, "PUT", full, updated);
    expect_go_json = 1;
    CHECK(update_route_address_v4(address) == 0 && matched() && json_object_equal(address, original));
    json_object_put(address);
    address = NULL;

    expect(NULL, NULL, NULL, NULL);
    const char *const invalid[] = {"[]", "{\"route_id\":17}", "{\"route_id\":null}",
                                   "{\"route_destination_id\":\"17\"}", "{\"route_destination_id\":null}"};
    CHECK(update_route_address_v4(NULL) == ERR_PARAM && !transfers);
    for (size_t i = 0; i < sizeof(invalid) / sizeof(invalid[0]); ++i) {
        address = json_tokener_parse(invalid[i]);
        CHECK(address && update_route_address_v4(address) == ERR_PARAM && !transfers);
        json_object_put(address);
        address = NULL;
    }
done:
    json_object_put(address);
    json_object_put(original);
    return result;
}

static int check_destination_update_profiles(void)
{
    const char *route = "zone /+*~";
    const int64_t id = INT64_MAX, zero = 0;
    const int off = 0, on = 1, invalid = -1;
    const char base[] = "https://api.route4me.com/api.v4/address.php?api_key=off%26line";
    const char both[] = "https://api.route4me.com/api.v4/address.php?route_id=zone+%2F%2B%2A%7E"
                        "&route_destination_id=9223372036854775807" AUTH;
    const char nulls[] = "{\"parameters\":null,\"addresses\":null}";
    json_object *params = json_tokener_parse("{\"route_name\":\"North\"}");
    json_object *items = json_tokener_parse("[{\"sequence_no\":2},{\"sequence_no\":1}]");
    json_object *empty = json_object_new_object();
    int result = 0;
    CHECK(params && items && empty);
    expect(both, "PUT", "{\"is_visited\":false,\"is_departed\":true}", "{\"route_destination_id\":17}");
    expect_default_put = 1;
    reply_status = 201;
    CHECK(set_route_address_flags_v4(route, &id, &off, &on) == 0 && matched());
    expect("https://api.route4me.com/api.v4/address.php?route_id=" AUTH, "PUT", "{\"is_departed\":false}", "");
    expect_default_put = 1;
    reply_status = 204;
    CHECK(set_route_address_flags_v4("", NULL, NULL, &off) == 0 && matched() && !getJSONResponse());
    expect("https://api.route4me.com/api.v4/address.php?route_destination_id=0" AUTH, "PUT", "{\"is_visited\":true}", "{\"errors\":[]}");
    expect_default_put = 1;
    CHECK(set_route_address_flags_v4(NULL, &zero, &on, NULL) == ERR_API && matched() && getJSONResponse());
    expect(base, "PUT", "[]", "{\"errors\":null}");
    expect_default_put = 1;
    CHECK(set_route_address_flags_v4(NULL, NULL, NULL, NULL) == 0 && matched());
    expect(both, "PUT", "{\"parameters\":{\"route_name\":\"North\"},\"addresses\":[{\"sequence_no\":2},{\"sequence_no\":1}]}",
           "{\"addresses\":[{\"sequence_no\":2},{\"sequence_no\":1}]}");
    reply_status = 202;
    CHECK(update_route_address_collection_v4(route, &id, params, items, "Content-Type: application/json") == 0 && matched());
    CHECK(json_object_equal(json_object_object_get(getJSONResponse(), "addresses"), items));
    expect(base, "PUT", "{\"parameters\":[],\"addresses\":null}", "{}");
    expect_default_put = 1;
    CHECK(update_route_address_collection_v4(NULL, NULL, empty, NULL, NULL) == 0 && matched());
    expect(base, "PUT", nulls, "{\"errors\":[\"bad address\"]}");
    expect_default_put = 1;
    CHECK(update_route_address_collection_v4(NULL, NULL, NULL, NULL, NULL) == ERR_API && matched() && getJSONResponse());
    expect(base, "PUT", nulls, "broken");
    expect_default_put = 1;
    CHECK(update_route_address_collection_v4(NULL, NULL, NULL, NULL, NULL) == ERR_JSON && matched() && !getJSONResponse());
    expect(base, "PUT", nulls, "{\"status\":true}");
    expect_default_put = 1;
    reply_status = 403;
    CHECK(update_route_address_collection_v4(NULL, NULL, NULL, NULL, NULL) == ERR_CURL_RESP && transfers == 1 && !mismatch);
    expect(NULL, NULL, NULL, NULL);
    CHECK(set_route_address_flags_v4(NULL, NULL, &invalid, &on) == ERR_PARAM && !transfers);
    CHECK(update_route_address_collection_v4(NULL, NULL, items, NULL, NULL) == ERR_PARAM && !transfers);
    CHECK(update_route_address_collection_v4(NULL, NULL, NULL, params, NULL) == ERR_PARAM && !transfers);
    CHECK(update_route_address_collection_v4(NULL, NULL, NULL, NULL, "X-Header: test\r\nX-Other: value") == ERR_PARAM && !transfers);
done:
    json_object_put(params);
    json_object_put(items);
    json_object_put(empty);
    return result;
}

static int check_bearer_stop_status(void)
{
    int result = 0;
    const char body[] = "{ \"destination_ids\":[9223372036854775807,17,17], \"status\":\"Empty\" }\n";
    const char response[] = "{\"status\":false,\"status_code\":207,\"is_success_status_code\":false,\"details\":[17]}";
    long status = 0;
    expect(STOP_STATUS, "POST", body, response);
    expect_bearer = expect_accept = 1;
    reply_status = 202;
    CHECK(update_route_stop_status_bearer_v5(body, &status) == 0 && status == 202 && matched());
    json_object *value = NULL;
    CHECK(json_object_object_get_ex(getJSONResponse(), "status", &value) && !json_object_get_boolean(value));
    CHECK(json_object_object_get_ex(getJSONResponse(), "status_code", &value) && json_object_get_int(value) == 207);
    CHECK(json_object_object_get_ex(getJSONResponse(), "details", &value) && json_object_array_length(value) == 1);
    expect(STOP_STATUS, "POST", body, "{\"status_code\":null}");
    expect_bearer = expect_accept = 1;
    CHECK(update_route_stop_status_bearer_v5(body, NULL) == 0 && matched());
    expect(STOP_STATUS, "POST", body, "{}");
    expect_bearer = expect_accept = 1;
    CHECK(update_route_stop_status_bearer_v5(body, &status) == 0 && status == 200 && matched());
    const char *invalid_replies[] = {"bad", "null", "[]", "{\"status\":1}", "{\"status_code\":2147483648}",
                                     "{\"is_success_status_code\":\"false\"}"};
    for (size_t i = 0; i < sizeof(invalid_replies) / sizeof(invalid_replies[0]); ++i) {
        expect(STOP_STATUS, "POST", body, invalid_replies[i]);
        expect_bearer = expect_accept = 1;
        CHECK(update_route_stop_status_bearer_v5(body, &status) == ERR_JSON && status == 200 && matched() && !getJSONResponse());
    }
    expect(STOP_STATUS, "POST", body, "");
    expect_bearer = expect_accept = 1;
    reply_status = 204;
    CHECK(update_route_stop_status_bearer_v5(body, &status) == ERR_JSON && status == 204 && matched());
    expect(STOP_STATUS, "POST", body, "{\"status\":true}");
    expect_bearer = expect_accept = 1;
    reply_status = 403;
    CHECK(update_route_stop_status_bearer_v5(body, &status) == ERR_CURL_RESP && status == 403 && matched() && !getJSONResponse());
    const char *invalid[] = {NULL, "", "[]", "{}", "{\"status\":\"Completed\",\"destination_ids\":[]}",
        "{\"status\":\"Completed\",\"destination_ids\":[\"8\"]}", "{\"status\":\"Failed\",\"destination_ids\":[0]}",
        "{\"status\":\"Skipped\",\"destination_ids\":[9223372036854775808]}", "{\"status\":\" \",\"destination_ids\":[3]}"};
    expect(NULL, NULL, NULL, NULL);
    for (size_t i = 0; i < sizeof(invalid) / sizeof(invalid[0]); ++i)
        CHECK(update_route_stop_status_bearer_v5(invalid[i], &status) == ERR_PARAM && !status && !transfers);
done:
    return result;
}

static int check_mark_visit(void)
{
    const char full[] = "https://www.route4me.com/api/route/mark_address_visited.php?"
                        "address_id=9223372036854775808123&api_key=off%26line&format=json&is_visited=1"
                        "&member_id=4294967301&route_id=r%2F+%26%2B";
    const char minimal[] = "https://www.route4me.com/api/route/mark_address_visited.php?api_key=off%26line&format=json";
    int status = -1, result = 0;
    json_object *other = NULL;
    expect(full, "PUT", "{}\n", "{\"status\":true,\"extra\":7}");
    CHECK(mark_route_address_visited("r/ &+", "9223372036854775808123", 1, INT64_C(4294967301), &status) == 0 &&
          matched() && status == 1 && json_object_object_get_ex(getJSONResponse(), "extra", &other));
    const struct { const char *body; int value; } valid[] = {
        {"{\"status\":false}", 0}, {"{\"status\":null}", 0}, {"{}", 0}, {"null", 0}, {"{\"STATUS\":true}", 1}
    };
    for (size_t i = 0; i < sizeof(valid) / sizeof(valid[0]); ++i) {
        status = -1;
        expect(minimal, "PUT", "{}\n", valid[i].body);
        CHECK(mark_route_address_visited(NULL, "", 0, 0, &status) == 0 && matched() && status == valid[i].value);
    }
    const char *invalid[] = {"{\"status\":\"true\"}", "42", "[]", "{} trailing", ""};
    for (size_t i = 0; i < sizeof(invalid) / sizeof(invalid[0]); ++i) {
        expect(minimal, "PUT", "{}\n", invalid[i]);
        status = -1;
        CHECK(mark_route_address_visited("", NULL, 0, 0, &status) == ERR_JSON && matched() && !status && !getJSONResponse());
    }
    const struct { long code; const char *body; const char *error; } failures[] = {
        {201, "{\"status\":true}", "Invalid status code"}, {204, "", "Invalid status code"},
        {422, "{\"errors\":[\"one\",\"two\"]}", "one,two"},
        {403, "{\"errors\":[\"one\",false]}", "Invalid status code"}, {500, "unavailable", "Invalid status code"}
    };
    for (size_t i = 0; i < sizeof(failures) / sizeof(failures[0]); ++i) {
        expect(minimal, "PUT", "{}\n", failures[i].body);
        reply_status = failures[i].code;
        status = -1;
        CHECK(mark_route_address_visited(NULL, NULL, 0, 0, &status) == ERR_CURL_RESP && !status &&
              transfers == 1 && !mismatch && !headers && !getJSONResponse() && getErrorMessage() &&
              !strcmp(getErrorMessage(), failures[i].error));
        if (*failures[i].body)
            CHECK(matched());
    }
    expect(minimal, "PUT", "{}\n", "{\"status\":true}");
    CHECK(mark_route_address_visited(NULL, NULL, 0, 0, &status) == 0 && matched() && status && !getErrorCode());
    expect(NULL, NULL, NULL, NULL);
    CHECK(mark_route_address_visited("r", "1", -1, 1, &status) == ERR_PARAM && !status && !transfers);
    CHECK(mark_route_address_visited("r", "1", 1, 1, NULL) == ERR_PARAM && !transfers);
done:
    return result;
}

static int check_visit_updates(void)
{
    int result = 0;
    const int64_t member = INT64_C(4294967301);
    const char route[] = "zone/4 &?";
    const char visited[] = VISITED ROUTE_ADDRESS "&is_visited=1" MEMBER AUTH;
    const char unvisited[] = VISITED ROUTE_ADDRESS "&is_visited=0" MEMBER AUTH;
    const char visit_record[] = "{\"route_destination_id\":9223372036854775807,\"route_id\":\"zone/4 &?\","
                                "\"is_visited\":true,\"is_departed\":false}";
    const char depart_record[] = "{\"route_destination_id\":9223372036854775807,\"route_id\":\"zone/4 &?\","
                                 "\"is_visited\":false,\"is_departed\":true}";
    json_object *field = NULL;

    expect_visit(visited, NULL, "{\"status\":true}", 200);
    CHECK(update_route_address_visit(route, INT64_MAX, 1, member) == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "status", &field) &&
          json_object_is_type(field, json_type_boolean) && json_object_get_boolean(field));
    expect_visit(unvisited, NULL, "{\"status\":false,\"message\":\"not updated\"}", 200);
    CHECK(update_route_address_visit(route, INT64_MAX, 0, member) == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "status", &field) &&
          json_object_is_type(field, json_type_boolean) && !json_object_get_boolean(field));
    expect_visit(DESTINATION, "{\"is_visited\":true}", visit_record, 200);
    CHECK(mark_route_destination_detected_visited_v4(route, INT64_MAX, 1) == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "route_destination_id", &field) &&
          json_object_is_type(field, json_type_int) && json_object_get_int64(field) == INT64_MAX);
    expect_visit(DESTINATION, "{\"is_visited\":false}", depart_record, 200);
    CHECK(mark_route_destination_detected_visited_v4(route, INT64_MAX, 0) == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "is_visited", &field) &&
          json_object_is_type(field, json_type_boolean) && !json_object_get_boolean(field));
    expect_visit(DESTINATION, "{\"is_departed\":false}", visit_record, 200);
    CHECK(mark_route_destination_detected_departed_v4(route, INT64_MAX, 0) == 0 && matched());
    expect_visit(DESTINATION, "{\"is_departed\":true}", depart_record, 200);
    CHECK(mark_route_destination_detected_departed_v4(route, INT64_MAX, 1) == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "is_departed", &field) &&
          json_object_is_type(field, json_type_boolean) && json_object_get_boolean(field));

    const char *const invalid_ack[] = {"1", "{}", "{\"status\":1}", "{} trailing"};
    for (size_t i = 0; i < sizeof(invalid_ack) / sizeof(invalid_ack[0]); ++i) {
        expect_visit(visited, NULL, invalid_ack[i], 200);
        CHECK(update_route_address_visit(route, INT64_MAX, 1, member) == ERR_JSON && matched() && !getJSONResponse());
    }
    expect_visit(DESTINATION, "{\"is_departed\":true}", "[]", 200);
    CHECK(mark_route_destination_detected_departed_v4(route, INT64_MAX, 1) == ERR_JSON && matched() && !getJSONResponse());
    expect_visit(visited, NULL, "{\"status\":true}", 403);
    CHECK(update_route_address_visit(route, INT64_MAX, 1, member) == ERR_CURL_RESP &&
          transfers == 1 && !mismatch && !headers && !getJSONResponse());
    expect_visit(DESTINATION, "{\"is_visited\":true}", "", 303);
    CHECK(mark_route_destination_detected_visited_v4(route, INT64_MAX, 1) == ERR_CURL_RESP &&
          transfers == 1 && !mismatch && !headers && !getJSONResponse());
    expect_visit(DESTINATION, "{\"is_visited\":true}", visit_record, 200);
    CHECK(mark_route_destination_detected_visited_v4(route, INT64_MAX, 1) == 0 && matched() && !getErrorCode());

    expect(NULL, NULL, NULL, NULL);
    CHECK(update_route_address_visit(route, INT64_MAX, 1, 0) == ERR_PARAM);
    CHECK(update_route_address_visit(NULL, INT64_MAX, 1, member) == ERR_PARAM);
    CHECK(update_route_address_visit(route, 0, 0, member) == ERR_PARAM);
    CHECK(update_route_address_visit(route, INT64_MAX, 2, member) == ERR_PARAM);
    CHECK(mark_route_destination_detected_visited_v4(route, 0, 1) == ERR_PARAM);
    CHECK(mark_route_destination_detected_departed_v4("", INT64_MAX, 1) == ERR_PARAM);
    CHECK(mark_route_destination_detected_departed_v4(route, INT64_MAX, -1) == ERR_PARAM && !transfers);
done:
    return result;
}

static void expect_custom_data(const char *endpoint, const char *body, const char *response, long status)
{
    expect(endpoint, body ? "POST" : "GET", body, response);
    expect_accept = expect_bearer = 1;
    reply_status = status;
}

static void expect_custom_data_update(const char *endpoint, const char *body, const char *response, long status)
{
    expect_custom_data(endpoint, body, response, status);
    expected_method = "PUT";
}

static int check_route_custom_data(void)
{
    int result = 0;
    const char route_id[] = "aBcDeF0123456789AbCdeF0123456789";
    const char item[] = LIST_V5 "/aBcDeF0123456789AbCdeF0123456789/custom-data";
    const char bulk[] = LIST_V5 "/custom-data/bulk";
    const char keys[] = LIST_V5 "/custom-data/keys";
    const char *const ids[] = {route_id, "route \"two\" &", "", route_id};
    const char payload[] = "{\"route_ids\":[\"aBcDeF0123456789AbCdeF0123456789\",\"route \\\"two\\\" &\","
                           "\"\",\"aBcDeF0123456789AbCdeF0123456789\"]}";
    const char single_reply[] = "{\"dock\":\"east\",\"01\":\"\",\"remarks\":\"A & B\"}";
    const char bulk_reply[] = "{\"data\":{\"aBcDeF0123456789AbCdeF0123456789\":{\"dock\":\"east\"},\"other\":{}},"
                              "\"metadata\":{\"count\":2}}";
    const char keys_reply[] = "[\"remarks\",\"dock\",\"01\"]";
    const size_t count = sizeof(ids) / sizeof(ids[0]);
    json_object *field = NULL, *record = NULL, *value = NULL;

    expect_custom_data(item, NULL, single_reply, 200);
    CHECK(get_route_custom_data_v5(route_id) == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "dock", &field) && !strcmp(json_object_get_string(field), "east"));
    expect_custom_data(bulk, payload, bulk_reply, 200);
    CHECK(get_bulk_route_custom_data_v5(ids, count) == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "data", &field) && json_object_object_get_ex(field, route_id, &record) &&
          json_object_object_get_ex(record, "dock", &value) && !strcmp(json_object_get_string(value), "east"));
    CHECK(json_object_object_get_ex(getJSONResponse(), "metadata", &field) &&
          json_object_object_get_ex(field, "count", &value) && json_object_get_int(value) == 2);
    expect_custom_data(keys, NULL, keys_reply, 200);
    CHECK(list_route_custom_data_keys_v5() == 0 && matched() && json_object_array_length(getJSONResponse()) == 3);
    CHECK(!strcmp(json_object_get_string(json_object_array_get_idx(getJSONResponse(), 1)), "dock"));

    const char request[] = "{ \"dock\" : \"east\", \"escaped\":\"A\\\"B\", \"blank\":\"\" }\n";
    char caller_map[sizeof(request)];
    memcpy(caller_map, request, sizeof(request));
    const char updated[] = "{ \"dock\":\"east\", \"status\":\"stored\", \"escaped\":\"A\\\"B\" }";
    expect_custom_data_update(item, request, updated, 200);
    CHECK(update_route_custom_data_v5(route_id, caller_map) == 0 && matched());
    CHECK(!memcmp(caller_map, request, sizeof(request)));
    caller_map[0] = '\0';
    CHECK(getRawResponse() && !strcmp(getRawResponse(), updated));
    CHECK(json_object_object_get_ex(getJSONResponse(), "escaped", &value) && !strcmp(json_object_get_string(value), "A\"B"));
    CHECK(json_object_object_get_ex(getJSONResponse(), "status", &value) && !strcmp(json_object_get_string(value), "stored"));
    expect_custom_data_update(item, "{}", "{}", 200);
    CHECK(update_route_custom_data_v5(route_id, "{}") == 0 && matched() && !json_object_object_length(getJSONResponse()));
    expect_custom_data_update(item, "{}", updated, 303);
    CHECK(update_route_custom_data_v5(route_id, "{}") == ERR_CURL_RESP &&
          transfers == 1 && !mismatch && !headers && !getJSONResponse());
    expect_custom_data_update(item, request, updated, 422);
    CHECK(update_route_custom_data_v5(route_id, request) == ERR_CURL_RESP &&
          transfers == 1 && !mismatch && !headers && !getJSONResponse());
    const char *const invalid_updates[] = {"{\"dock\":false}", "{\"data\":{\"dock\":\"east\"}}", "[]", "{} trailing", ""};
    for (size_t i = 0; i < sizeof(invalid_updates) / sizeof(invalid_updates[0]); ++i) {
        expect_custom_data_update(item, request, invalid_updates[i], 200);
        CHECK(update_route_custom_data_v5(route_id, request) == ERR_JSON && matched() && !getJSONResponse());
    }
    expect_custom_data_update(item, request, updated, 200);
    CHECK(update_route_custom_data_v5(route_id, request) == 0 && matched() && !getErrorCode());

    expect_custom_data(item, NULL, "{\"dock\":42}", 200);
    CHECK(get_route_custom_data_v5(route_id) == ERR_JSON && matched() && !getJSONResponse());
    const char *const invalid_bulk[] = {"{}", "{\"data\":[]}", "{\"data\":{\"other\":null}}",
                                        "{\"data\":{\"other\":{\"dock\":[\"east\"]}}}"};
    for (size_t i = 0; i < sizeof(invalid_bulk) / sizeof(invalid_bulk[0]); ++i) {
        expect_custom_data(bulk, payload, invalid_bulk[i], 200);
        CHECK(get_bulk_route_custom_data_v5(ids, count) == ERR_JSON && matched() && !getJSONResponse());
    }
    expect_custom_data(keys, NULL, "[\"dock\",false]", 200);
    CHECK(list_route_custom_data_keys_v5() == ERR_JSON && matched() && !getJSONResponse());
    expect_custom_data(keys, NULL, "[] trailing", 200);
    CHECK(list_route_custom_data_keys_v5() == ERR_JSON && matched() && !getJSONResponse());
    expect_custom_data(bulk, payload, "{\"data\":{}}", 403);
    CHECK(get_bulk_route_custom_data_v5(ids, count) == ERR_CURL_RESP && transfers == 1 && !mismatch && !headers && !getJSONResponse());
    expect_custom_data(item, NULL, "{}", 200);
    CHECK(get_route_custom_data_v5(route_id) == 0 && matched() && !getErrorCode());
    expect_custom_data(bulk, payload, "{\"data\":{}}", 200);
    CHECK(get_bulk_route_custom_data_v5(ids, count) == 0 && matched());
    expect_custom_data(keys, NULL, "[]", 200);
    CHECK(list_route_custom_data_keys_v5() == 0 && matched() && !json_object_array_length(getJSONResponse()));

    expect(NULL, NULL, NULL, NULL);
    CHECK(update_route_custom_data_v5(NULL, request) == ERR_PARAM);
    CHECK(update_route_custom_data_v5("0123456789abcdef0123456789abcdeg", request) == ERR_PARAM);
    CHECK(update_route_custom_data_v5(route_id, NULL) == ERR_PARAM);
    for (size_t i = 0; i < sizeof(invalid_updates) / sizeof(invalid_updates[0]); ++i)
        CHECK(update_route_custom_data_v5(route_id, invalid_updates[i]) == ERR_PARAM);
    CHECK(get_route_custom_data_v5(NULL) == ERR_PARAM && get_route_custom_data_v5("") == ERR_PARAM);
    CHECK(get_route_custom_data_v5("0123456789abcdef0123456789abcdeg") == ERR_PARAM);
    CHECK(get_route_custom_data_v5("0123456789abcdef0123456789abcde") == ERR_PARAM);
    CHECK(get_bulk_route_custom_data_v5(NULL, 1) == ERR_PARAM && get_bulk_route_custom_data_v5(ids, 0) == ERR_PARAM);
    const char *const missing[] = {route_id, NULL};
    CHECK(get_bulk_route_custom_data_v5(missing, 2) == ERR_PARAM && !transfers);
done:
    return result;
}

static void expect_lookup(enum RouteLookupAuth auth, const char *payload, const char *response, long status)
{
    static const char bearer_url[] = LIST_V5 "/lookup-for-new-destination";
    static const char query_url[] = LIST_V5 "/lookup-for-new-destination" STATUS_AUTH;
    int bearer = auth == ROUTE_LOOKUP_BEARER;
    expect(bearer ? bearer_url : query_url, "POST", payload, response);
    expect_bearer = expect_accept = bearer;
    reply_status = status;
}

static int check_route_lookup(void)
{
    int result = 0;
    const char by_date[] = "{ \"lat\":1.25, \"lng\":0, \"scheduled_for\":\"2026-12-07\", \"insert_mode\":\"beginning_of_route\","
                           " \"recommend_by\":\"distance\", \"lookup_results_limit\":2, \"route_ids\":null, \"extra\":true }\n";
    const char by_ids[] = "{ \"route_info_server\":\"v5\", \"route_ids\":[\"route & 1\",\"r/2\"], \"scheduled_for\":null,"
                          " \"lat\":0, \"lng\":-2.5, \"max_increase_percent_allowed\":15,"
                          " \"insert_mode\":\"optimal_after_last_visited\", \"recommend_by\":\"duration\" }\n";
    const char candidates[] = "[{\"route_id\":\"r/2\",\"recommended_insertion_stop_number\":3,\"new_distance\":8.25,"
                              "\"time_violation\":0.0,\"extra\":\"retained\"},{\"route_id\":\"route & 1\"}]";
    const enum RouteLookupAuth modes[] = {ROUTE_LOOKUP_BEARER, ROUTE_LOOKUP_QUERY_KEY};
    json_object *field = NULL;
    for (size_t i = 0; i < sizeof(modes) / sizeof(modes[0]); ++i) {
        enum RouteLookupAuth mode = modes[i];
        const char *payload = mode == ROUTE_LOOKUP_BEARER ? by_date : by_ids;
        expect_lookup(mode, payload, candidates, 200);
        CHECK(lookup_route_destination_v5(mode, payload) == 0 && matched());
        CHECK(json_object_is_type(getJSONResponse(), json_type_array) && json_object_array_length(getJSONResponse()) == 2);
        json_object *first = json_object_array_get_idx(getJSONResponse(), 0);
        CHECK(json_object_object_get_ex(first, "recommended_insertion_stop_number", &field) && json_object_get_int(field) == 3);
        CHECK(json_object_object_get_ex(first, "extra", &field) && !strcmp(json_object_get_string(field), "retained"));
        expect_lookup(mode, payload, "{\"message\":\"no matching route\"}", 406);
        CHECK(lookup_route_destination_v5(mode, payload) == ERR_CURL_RESP &&
              transfers == 1 && !mismatch && !headers && !getJSONResponse());
        const char *const invalid_replies[] = {"{\"data\":[]}", "[null]", "[] trailing", ""};
        for (size_t j = 0; j < sizeof(invalid_replies) / sizeof(invalid_replies[0]); ++j) {
            expect_lookup(mode, payload, invalid_replies[j], 200);
            CHECK(lookup_route_destination_v5(mode, payload) == ERR_JSON && matched() && !getJSONResponse());
        }
        expect_lookup(mode, payload, "[]", 200);
        CHECK(lookup_route_destination_v5(mode, payload) == 0 && matched() && !getErrorCode() &&
              json_object_is_type(getJSONResponse(), json_type_array) && !json_object_array_length(getJSONResponse()));
    }
    const char *const invalid_inputs[] = {NULL, "{}", "{\"lat\":0,\"lng\":0}", "{\"scheduled_for\":\"x\",\"lat\":1}",
        "{\"lat\":\"0\",\"lng\":1,\"scheduled_for\":\"x\"}", "{\"lat\":0,\"lng\":1,\"scheduled_for\":\" \"}",
        "{\"lat\":0,\"lng\":1,\"route_ids\":[]}", "{\"lat\":0,\"lng\":1,\"route_ids\":[1]}",
        "{\"lat\":0,\"lng\":1,\"route_ids\":[\" \"]}"};
    expect(NULL, NULL, NULL, NULL);
    for (size_t i = 0; i < sizeof(invalid_inputs) / sizeof(invalid_inputs[0]); ++i)
        CHECK(lookup_route_destination_v5(ROUTE_LOOKUP_BEARER, invalid_inputs[i]) == ERR_PARAM);
    CHECK(lookup_route_destination_v5(ROUTE_LOOKUP_QUERY_KEY, by_date) == ERR_PARAM);
    CHECK(lookup_route_destination_v5(ROUTE_LOOKUP_QUERY_KEY,
          "{\"lat\":0,\"lng\":0,\"route_ids\":[\"a\"],\"route_info_server\":\"v4\"}") == ERR_PARAM);
    CHECK(lookup_route_destination_v5((enum RouteLookupAuth)99, by_date) == ERR_PARAM && !transfers);
done:
    return result;
}

static int check_bulk_move(void)
{
    const char route[] = "zone/4 +&?";
    const char endpoint[] = "https://api.route4me.com/api.v4/route.php?route_id=zone%2F4+%2B%26%3F" AUTH;
    const int yes = 1, no = 0, invalid = 2;
    const int64_t first = 0, last = INT64_MAX, negative = -1;
    struct RouteAddressMove addresses[] = {{42, NULL, &yes}, {INT64_MAX, &last, &no}, {7, &first, NULL}};
    const char body[] = "{\"addresses\":[{\"route_destination_id\":42,\"is_depot\":true},"
                        "{\"route_destination_id\":9223372036854775807,\"sequence_no\":9223372036854775807,"
                        "\"is_depot\":false},{\"route_destination_id\":7,\"sequence_no\":0}]}";
    const char *const success[] = {"{ \"addresses\":[],\"extra\":true }\n", "null", "[1,2]", "{\"errors\":[\"kept\"]}"};
    const long status[] = {200, 201, 303, 399};
    const struct { long code; const char *reply; const char *messages; } errors[] = {
        {400, "{\"errors\":[\"one OFF&LINE\",\"two off%26line\"],\"message\":\"unused\"}",
              "[\"one REDACTED\",\"two REDACTED\"]"},
        {422, "{\"errors\":false,\"messages\":{\"address\":[\"\",null,[1,2.5,\"bad\"]],\"route\":\"busy\"}}",
              "[\"1\",\"2.5\",\"bad\",\"busy\"]"},
        {500, "{\"errors\":[],\"messages\":{},\"message\":\"denied\",\"extra\":\"off&line\"}", "[\"denied\"]"},
        {199, "{\"message\":true,\"error\":\"conflict\"}", "[\"conflict\"]"},
        {403, "{\"errors\":[null,false,\"\"]}", "[\"Unexpected server response\"]"},
        {404, "[\"off&line\"]", "[\"Unexpected server response\"]"},
        {503, "service unavailable: off&line", "[\"Unexpected server response\"]"},
        {501, "", "[\"Unexpected server response\"]"}
    };
    int result = 0;
    for (size_t i = 0; i < sizeof(status) / sizeof(status[0]); ++i) {
        expect(endpoint, "PUT", body, success[i]);
        reply_status = status[i];
        CHECK(move_addresses_to_route_v4(route, addresses, 3) == 0 && matched() && !getErrorCode());
    }
    for (size_t i = 0; i < sizeof(errors) / sizeof(errors[0]); ++i) {
        expect(endpoint, "PUT", body, errors[i].reply);
        reply_status = errors[i].code;
        CHECK(move_addresses_to_route_v4(route, addresses, 3) == ERR_CURL_RESP &&
              getErrorCode() == ERR_CURL_RESP && transfers == 1 && !mismatch && !headers);
        json_object *messages = NULL;
        CHECK(json_object_object_get_ex(getJSONResponse(), "errors", &messages) &&
              json_object_object_length(getJSONResponse()) == 1 &&
              !strcmp(json_object_to_json_string_ext(messages, JSON_C_TO_STRING_PLAIN), errors[i].messages));
        CHECK(getRawResponse() && !strcmp(getRawResponse(), json_object_to_json_string_ext(getJSONResponse(), JSON_C_TO_STRING_PLAIN)));
        CHECK(getErrorMessage() && !strcmp(getErrorMessage(), "Address move failed"));
    }
    expect(endpoint, "PUT", body, "{} trailing");
    CHECK(move_addresses_to_route_v4(route, addresses, 3) == ERR_JSON && matched() && !getJSONResponse());
    expect(endpoint, "PUT", body, "");
    reply_status = 204;
    CHECK(move_addresses_to_route_v4(route, addresses, 3) == ERR_JSON && matched() && !getJSONResponse());
    expect(endpoint, "PUT", body, "{\"addresses\":[]}");
    CHECK(move_addresses_to_route_v4(route, addresses, 3) == 0 && matched() && !getErrorCode() && !getErrorMessage());
    expect(NULL, NULL, NULL, NULL);
    CHECK(move_addresses_to_route_v4(NULL, addresses, 3) == ERR_PARAM);
    CHECK(move_addresses_to_route_v4(route, NULL, 3) == ERR_PARAM && move_addresses_to_route_v4(route, addresses, 0) == ERR_PARAM);
    addresses[2].route_destination_id = 0;
    CHECK(move_addresses_to_route_v4(route, addresses, 3) == ERR_PARAM);
    addresses[2].route_destination_id = 7;
    addresses[2].sequence_no = &negative;
    CHECK(move_addresses_to_route_v4(route, addresses, 3) == ERR_PARAM);
    addresses[2].sequence_no = NULL;
    CHECK(move_addresses_to_route_v4(route, addresses, 3) == ERR_PARAM);
    addresses[2].is_depot = &invalid;
    CHECK(move_addresses_to_route_v4(route, addresses, 3) == ERR_PARAM && !transfers);
done:
    return result;
}

int __real_main(int argc, char **argv);

static int check_add_addresses_example(void)
{
    char *args[] = {"RouteDestinationAddress", "add-addresses", "r", ADD_ADDRESSES_EXAMPLE, NULL};
    json_object *sample = json_object_from_file(ADD_ADDRESSES_EXAMPLE);
    if (!sample)
        return 0;
    const char *body = json_object_to_json_string_ext(sample, JSON_C_TO_STRING_PLAIN);
    expect("https://api.route4me.com/api.v4/route.php?route_id=r" AUTH, "PUT", body,
           "{\"route_id\":\"r\",\"addresses\":[{\"route_destination_id\":41}]}");
    int ok = body && __real_main(4, args) == EXIT_SUCCESS && transfers == 1 && !mismatch;
    json_object_put(sample);
    return ok;
}

static int check_add_destinations(void)
{
    const char endpoint[] = "https://api.route4me.com/api.v4/route.php?route_id=zone%2F4%20%26%3F" AUTH;
    const char route[] = "zone/4 &?";
    const char body[] = "{\"addresses\":[{\"alias\":\"B\",\"unknown\":null},{\"alias\":\"A\",\"seq\":0}],"
                        "\"optimal_position\":false,\"extension\":{}}";
    const char response[] = "{ \"route_id\":\"new\", \"addresses\":[{\"id\":42}], \"extension\":true }";
    int result = 0;
    json_object *envelope = json_tokener_parse(body), *invalid = json_object_new_object(), *value = NULL;
    CHECK(envelope && invalid);
    expect(endpoint, "PUT", body, response);
    reply_status = 201;
    CHECK(add_route_destinations(route, envelope) == 0 && matched() &&
          json_object_object_get_ex(getJSONResponse(), "extension", &value) && json_object_get_boolean(value));
    CHECK(strcmp(json_object_to_json_string_ext(envelope, JSON_C_TO_STRING_PLAIN), body) == 0);
    json_object_object_del(envelope, "optimal_position");
    const char without_flag[] = "{\"addresses\":[{\"alias\":\"B\",\"unknown\":null},{\"alias\":\"A\",\"seq\":0}],"
                                "\"extension\":{}}";
    const char *bad[] = {"", "broken", "null", "[]"};
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); ++i) {
        expect(endpoint, "PUT", without_flag, bad[i]);
        CHECK(add_route_destinations(route, envelope) == ERR_JSON && matched() && !getJSONResponse());
    }
    expect(endpoint, "PUT", without_flag, "{}");
    reply_status = 303;
    CHECK(add_route_destinations(route, envelope) == ERR_CURL_RESP && transfers == 1 && !mismatch && !getJSONResponse());
    expect(endpoint, "PUT", without_flag, "{}");
    CHECK(add_route_destinations(route, envelope) == 0 && matched() && !getErrorCode());

    expect(NULL, NULL, NULL, NULL);
    CHECK(add_route_destinations("", envelope) == ERR_PARAM && add_route_destinations(route, NULL) == ERR_PARAM);
    CHECK(add_route_destinations(route, invalid) == ERR_PARAM);
    json_object_object_add(invalid, "addresses", json_object_new_string("invalid"));
    CHECK(add_route_destinations(route, invalid) == ERR_PARAM);
    json_object_object_add(envelope, "optimal_position", json_object_new_int(1));
    CHECK(add_route_destinations(route, envelope) == ERR_PARAM && !transfers);
done:
    json_object_put(invalid);
    json_object_put(envelope);
    return result;
}

static int run_bulk_move_cli(const char *input, int expected)
{
    char *args[] = {"RouteDestinationAddress", "move-addresses", "r", NULL};
    FILE *file = tmpfile();
    if (!file)
        return 0;
    int saved = dup(STDIN_FILENO);
    int ok = saved >= 0 && fputs(input, file) >= 0 && !fseek(file, 0L, SEEK_SET) &&
             dup2(fileno(file), STDIN_FILENO) >= 0;
    if (ok) {
        clearerr(stdin);
        ok = __real_main(3, args) == expected;
        if (dup2(saved, STDIN_FILENO) < 0)
            ok = 0;
        clearerr(stdin);
    }
    if (saved >= 0)
        close(saved);
    fclose(file);
    return ok;
}

int __wrap_main(void)
{
    char legacy_key[] = "offline", key[] = "off&line";
    const char route[] = "zone/4 &?";
    const char payload[] = "{ \"alias\" : \"North gate\", \"custom_fields\" : {\"bay\":\"A&B\"} }\n";
    const char address[] = "{\"route_destination_id\":9223372036854775807,\"alias\":\"North gate\"}";
    json_object *id = NULL, *options = NULL;
    json_object *merge_ids = NULL;
    int result = 0;
    char empty_key[] = "";
    const char *const no_key_ids[] = {"0123456789abcdef0123456789abcdef"};
    CHECK(setenv("ROUTE4ME_API_KEY", key, 1) == 0);
    CHECK(check_add_addresses_example());
    const char move_body[] = "{\"addresses\":[{\"route_destination_id\":1,\"is_depot\":true},"
                             "{\"route_destination_id\":2,\"sequence_no\":4}]}";
    expect("https://api.route4me.com/api.v4/route.php?route_id=r" AUTH, "PUT", move_body, "{\"addresses\":[]}");
    CHECK(run_bulk_move_cli(move_body, EXIT_SUCCESS) && transfers == 1 && !mismatch);
    expect(NULL, NULL, NULL, NULL);
    CHECK(run_bulk_move_cli("{\"addresses\":[{\"route_destination_id\":2,\"sequence_no\":4}]} trailing", EXIT_FAILURE) && !transfers);
    CHECK(run_bulk_move_cli("{\"addresses\":[{\"route_destination_id\":2,\"sequence_no\":4,\"unknown\":1}]}", EXIT_FAILURE) && !transfers);
    init(empty_key, 0);
    expect(NULL, NULL, NULL, NULL);
    options = json_tokener_parse("{\"addresses\":[]}");
    CHECK(options && add_route_destinations("r", options) == ERR_PARAM && !transfers);
    json_object_put(options);
    options = NULL;
    CHECK(rename_route_v4("r", "new") == ERR_PARAM && !transfers);
    const int is_move_depot = 1;
    const struct RouteAddressMove depot_move = {1, NULL, &is_move_depot};
    CHECK(move_addresses_to_route_v4("r", &depot_move, 1) == ERR_PARAM && !transfers);
    size_t visit_bytes = 1;
    CHECK(update_route_address_visited_raw("r", "a", 1, 0, &visit_bytes, NULL) == ERR_PARAM && !visit_bytes && !transfers);
    CHECK(request_route_geometry_v4(ROUTE_GEOMETRY_POINTS, "route", "{}") == ERR_PARAM && !transfers);
    options = json_object_new_object();
    CHECK(options && update_route_address_v4(options) == ERR_PARAM && !transfers);
    json_object_put(options);
    options = NULL;
    CHECK(remove_address_from_route("route", "stop") == ERR_PARAM && !transfers);
    int visit_status = -1;
    CHECK(mark_route_address_visited("r", "1", 1, 0, &visit_status) == ERR_PARAM && !visit_status && !transfers);
    const char lookup[] = "{\"lat\":0,\"lng\":0,\"route_ids\":[\"a\"],\"route_info_server\":\"v5\"}";
    CHECK(lookup_route_destination_v5(ROUTE_LOOKUP_BEARER, lookup) == ERR_PARAM &&
          lookup_route_destination_v5(ROUTE_LOOKUP_QUERY_KEY, lookup) == ERR_PARAM && !transfers);
    CHECK(get_route_custom_data_v5(no_key_ids[0]) == ERR_PARAM &&
          update_route_custom_data_v5(no_key_ids[0], "{}") == ERR_PARAM &&
          get_bulk_route_custom_data_v5(no_key_ids, 1) == ERR_PARAM &&
          list_route_custom_data_keys_v5() == ERR_PARAM && !transfers);
    cleanUp();
    init(legacy_key, 0);
    expect("https://www.route4me.com/api.v4/route.php?api_key=offline&route_id=r7&route_path_output=Points",
           "GET", NULL, "{\"path\":null}");
    CHECK(get_route_path_points("r7", "Points") == 0 && matched());
    expect("https://www.route4me.com/api.v4/route.php?api_key=offline&route_id=r7&directions=1",
           "GET", NULL, "{\"route_id\":\"r7\"}");
    CHECK(get_route_directions("r7", 1) == 0 && matched());
    expect("https://www.route4me.com/api.v4/route.php?api_key=offline&route_id=r7&route_destination_id=17",
           "GET", NULL, "{}");
    CHECK(get_address("r7", "17") == 0 && matched());
    expect("https://www.route4me.com/api.v4/address.php?api_key=offline&optimization_problem_id=opt7&route_destination_id=17",
           "DELETE", NULL, "{\"status\":true}");
    CHECK(remove_address_from_optimization("17", "opt7") == 0 && matched());
    cleanUp();
    init(key, 0);
    CHECK(check_route_geometry() == 0);
    CHECK(check_rename() == 0);
    CHECK(check_bulk_move() == 0);
    CHECK(check_visit_bytes() == 0);
    CHECK(check_add_destinations() == 0);
    CHECK(check_destination_update_profiles() == 0);
    CHECK(check_bearer_stop_status() == 0);
    CHECK(check_remove_address() == 0);
    CHECK(check_address_update() == 0);
    CHECK(check_route_lookup() == 0);
    CHECK(check_route_custom_data() == 0);
    CHECK(check_mark_visit() == 0);
    CHECK(check_visit_updates() == 0);

    const char collection[] = "[{\"route_id\":\"one\"}]";
    const char envelope[] = "{\"data\":[{\"route_id\":\"one\"}],\"links\":{},\"meta\":{}}";
    const char filter[] = "{ \"filters\" : { \"route_id\":\"one\" } }\n";
    const char by_date[] = "{\"page\":1,\"per_page\":10,\"filters\":{\"created_date\":[\"2026-11-01\",\"2026-11-02\"]}}";
    options = json_tokener_parse("{\"offset\":0,\"limit\":20,\"route_id\":\"one & two\",\"notes\":true}");
    CHECK(options != NULL);
    expect("https://api.route4me.com/api.v4/route.php" LIST_QUERY, "GET", NULL, collection);
    CHECK(get_route_list_v4(options) == 0 && matched() && json_object_array_length(getJSONResponse()) == 1);
    expect(LIST_V5 LIST_QUERY, "POST", filter, collection);
    CHECK(get_routes_v5(options, filter) == 0 && matched());
    expect(LIST_V5 STATUS_AUTH, "POST", NULL, collection);
    CHECK(get_routes_v5(NULL, NULL) == 0 && matched());
    expect(LIST_V5 "/fallback" LIST_QUERY, "GET", NULL, collection);
    CHECK(get_fallback_routes_v5(options) == 0 && matched());
    expect(LIST_V5 "/list" LIST_QUERY, "POST", filter, envelope);
    CHECK(get_route_list_v5(options, filter) == 0 && matched());
    expect("https://wh.route4me.com/modules/webapi/v5.0/routes" LIST_QUERY, "GET", NULL, envelope);
    CHECK(get_addon_routes_v5(options) == 0 && matched() && json_object_object_get_ex(getJSONResponse(), "meta", &id));
    expect("https://wh.route4me.com/modules/api/v5.1/routes" STATUS_AUTH, "POST", by_date, "{} trailing");
    CHECK(filter_routes_v51(by_date) == ERR_JSON && matched() && !getJSONResponse());
    expect("https://wh.route4me.com/modules/api/v5.1/routes" STATUS_AUTH, "POST", by_date, envelope);
    CHECK(filter_routes_v51(by_date) == 0 && matched());
    expect(NULL, NULL, NULL, NULL);
    CHECK(get_routes_v5(options, "") == ERR_PARAM && filter_routes_v51(NULL) == ERR_PARAM);
    json_object_object_add(options, "api_key", json_object_new_string("second"));
    CHECK(get_route_list_v5(options, filter) == ERR_PARAM && get_addon_routes_v5(options) == ERR_PARAM);
    json_object_object_del(options, "api_key");
    json_object_object_add(options, "bad", json_object_new_array());
    CHECK(get_fallback_routes_v5(options) == ERR_PARAM && transfers == 0);

    expect(DESTINATION, "GET", NULL, address);
    CHECK(get_route_destination_address(route, INT64_MAX) == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "route_destination_id", &id));
    CHECK(json_object_is_type(id, json_type_int) && json_object_get_int64(id) == INT64_MAX);
    expect(DESTINATION, "PUT", payload, address);
    CHECK(update_route_destination_address(route, INT64_MAX, payload) == 0 && matched());
    expect(DESTINATION, "GET", NULL, "{} trailing");
    CHECK(get_route_destination_address(route, INT64_MAX) == ERR_JSON && matched() && !getJSONResponse());
    CHECK(getErrorCode() == ERR_JSON && getErrorMessage() &&
          strcmp(getErrorMessage(), "json parse error(s)\n") == 0);

    const int64_t member = INT64_C(4294967301), invalid_member = 0;
    expect(VISITED ROUTE_ADDRESS "&is_visited=1" AUTH, "GET", NULL, "1");
    CHECK(set_route_address_visited(route, INT64_MAX, 1, NULL) == 0 && matched());
    CHECK(json_object_is_type(getJSONResponse(), json_type_int) && json_object_get_int(getJSONResponse()) == 1);
    expect(VISITED ROUTE_ADDRESS "&is_visited=0" MEMBER AUTH, "GET", NULL, "\"0\"");
    CHECK(set_route_address_visited(route, INT64_MAX, 0, &member) == 0 && matched());
    CHECK(json_object_is_type(getJSONResponse(), json_type_string) && !strcmp(json_object_get_string(getJSONResponse()), "0"));
    expect(DEPARTED ROUTE_ADDRESS "&is_departed=1" MEMBER AUTH, "GET", NULL, "{\"status\":true}");
    CHECK(set_route_address_departed(route, INT64_MAX, 1, &member) == 0 && matched());
    json_object *status = NULL;
    CHECK(json_object_object_get_ex(getJSONResponse(), "status", &status) && json_object_get_boolean(status));
    expect(DEPARTED ROUTE_ADDRESS "&is_departed=0" AUTH, "GET", NULL, "{\"status\":false,\"error\":\"sample\"}");
    CHECK(set_route_address_departed(route, INT64_MAX, 0, NULL) == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "status", &status) && !json_object_get_boolean(status));
    expect(DEPARTED ROUTE_ADDRESS "&is_departed=0" AUTH, "GET", NULL, "{} trailing");
    CHECK(set_route_address_departed(route, INT64_MAX, 0, NULL) == ERR_JSON && matched() && !getJSONResponse());

    const char updated_address[] = "{\"route_destination_id\":9223372036854775807,\"is_visited\":true}";
    expect(FLAG_QUERY "&is_visited=1" AUTH, "PUT", NULL, updated_address);
    CHECK(set_route_destination_visited_v4(route, INT64_MAX, 1) == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "is_visited", &status) && json_object_get_boolean(status));
    expect(FLAG_QUERY "&is_departed=0" AUTH, "PUT", NULL, "{\"is_departed\":false}");
    CHECK(set_route_destination_departed_v4(route, INT64_MAX, 0) == 0 && matched());
    expect(DEPARTED ROUTE_ADDRESS "&is_departed=0" MEMBER AUTH, "PUT", NULL, "{\"status\":true}");
    CHECK(update_route_address_departure(route, INT64_MAX, 0, member) == 0 && matched());
    expect(DEPARTED ROUTE_ADDRESS "&is_departed=1" MEMBER AUTH, "PUT", NULL, "{} trailing");
    CHECK(update_route_address_departure(route, INT64_MAX, 1, member) == ERR_JSON && matched() && !getJSONResponse());

    const char route_status[] = "{\"route_id\":\"zone/4 &?\",\"status\":\"planned\"}";
    const char history[] = "{\"data\":[{\"status\":\"planned\"}]}";
    const char update[] = "{ \"status\":\"started\", \"lat\":12.5, \"lng\":-30.25, \"event_timestamp\":4294967317 }\n";
    const char planned[] = "{\"route_ids\":[\"one\",\"two\"]}";
    const int64_t start = 0, end = INT64_C(4294967317);
    struct RouteStatusHistoryQuery range = {"desc", &start, &end};
    expect(STATUS_ITEM STATUS_AUTH, "GET", NULL, route_status);
    CHECK(get_route_status_v5(route) == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "status", &status) && !strcmp(json_object_get_string(status), "planned"));
    expect(STATUS_ITEM "/history" STATUS_AUTH, "GET", NULL, history);
    CHECK(get_route_status_history_v5(route, NULL) == 0 && matched());
    expect(STATUS_ITEM "/history" STATUS_AUTH "&order_by=desc&start=0&end=4294967317", "GET", NULL, history);
    CHECK(get_route_status_history_v5(route, &range) == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "data", &status) && json_object_array_length(status) == 1);
    range.order_by = NULL;
    range.start = NULL;
    expect(STATUS_ITEM "/history" STATUS_AUTH "&end=4294967317", "GET", NULL, history);
    CHECK(get_route_status_history_v5(route, &range) == 0 && matched());
    expect(STATUS_ITEM "/rollback" STATUS_AUTH, "GET", NULL, route_status);
    CHECK(rollback_route_status_v5(route) == 0 && matched());
    expect(STATUS_ITEM STATUS_AUTH, "POST", update, "{} trailing");
    CHECK(update_route_status_v5(route, update) == ERR_JSON && matched() && !getJSONResponse());
    expect(STATUS_ITEM STATUS_AUTH, "POST", update, "{\"status\":\"started\"}");
    CHECK(update_route_status_v5(route, update) == 0 && matched());
    expect(STATUS_BASE "planned" STATUS_AUTH, "POST", planned, history);
    CHECK(set_planned_route_status_v5(planned) == 0 && matched());

    const char stop_status_url[] = STOP_STATUS STATUS_AUTH;
    const char completed[] = "{ \"destination_ids\" : [4294967301,17,4294967301], \"status\" : \"Completed\" }\n";
    expect(stop_status_url, "POST", completed, "{ \"status\" : true, \"message\" : \"updated\" }\n");
    expect_accept = 1;
    CHECK(update_route_stop_status_v5(completed) == 0 && matched());
    json_object *message = NULL;
    CHECK(json_object_object_get_ex(getJSONResponse(), "message", &message) &&
          json_object_is_type(message, json_type_string) && !strcmp(json_object_get_string(message), "updated"));
    const char empty_status[] = "{\"destination_ids\":[17],\"status\":\"Empty\"}";
    expect(stop_status_url, "POST", empty_status, "{} trailing");
    expect_accept = 1;
    CHECK(update_route_stop_status_v5(empty_status) == ERR_JSON && matched() && !getJSONResponse());

    const int64_t destination = INT64_MAX, zero = 0;
    const char sequence[] = "{ \"addresses\":[{\"route_destination_id\":22,\"sequence_no\":1},"
                            "{\"route_destination_id\":11,\"sequence_no\":2}] }\n";
    expect("https://api.route4me.com/api.v4/address.php?optimization_problem_id=zone%2F4%20%26%3F"
           "&route_destination_id=9223372036854775807" AUTH, "DELETE", NULL, "{\"status\":true}");
    CHECK(remove_optimization_destination_v4(route, destination) == 0 && matched());
    expect("https://api.route4me.com/api.v4/route.php?route_id=zone%2F4%20%26%3F" AUTH,
           "PUT", sequence, "{\"addresses\":[]}");
    CHECK(resequence_route_v4(route, NULL, sequence) == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "addresses", &status) && json_object_is_type(status, json_type_array));
    expect("https://api.route4me.com/api.v4/route.php?route_id=zone%2F4%20%26%3F&route_destination_id=9223372036854775807"
           AUTH, "PUT", sequence, "broken");
    CHECK(resequence_route_v4(route, &destination, sequence) == ERR_JSON && matched() && !getJSONResponse());
    expect("https://api.route4me.com/api.v4/route.php?route_id=zone%2F4%20%26%3F&route_destination_id=9223372036854775807"
           AUTH, "PUT", sequence, "{\"addresses\":[]}");
    CHECK(resequence_route_v4(route, &destination, sequence) == 0 && matched());

    const int remaining = 1, all_stops = 0, bad_flag = -1;
    const char settings[] = "{ \"parameters\" : { \"optimize\":\"Time\", \"route_name\":\"North & west\" } }\n";
    const char criteria[] = "{\"disable_optimization\":\"0\",\"optimize\":\"TimeWithTraffic\"}";
    const char optimized[] = "{\"route_id\":\"zone/4 &?\",\"addresses\":[]}";
    expect(REOPT_V3 "&disable_optimization=0" AUTH "&optimize=Distance", "GET", NULL, "{\"status\":true}");
    CHECK(reoptimize_route_v3(route, 0, "Distance") == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "status", &status) && json_object_get_boolean(status));
    expect(REOPT_V3 "&disable_optimization=1" AUTH "&optimize=mode%2F2%20%26", "GET", NULL, "{\"status\":false}");
    CHECK(reoptimize_route_v3(route, 1, "mode/2 &") == 0 && matched());
    expect(REOPT_V4 "&reoptimize=1" AUTH, "PUT", NULL, optimized);
    CHECK(reoptimize_route_v4(route, NULL, NULL) == 0 && matched());
    expect(REOPT_V4 "&reoptimize=1&remaining=1" AUTH, "PUT", settings, optimized);
    CHECK(reoptimize_route_v4(route, &remaining, settings) == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "addresses", &status) && json_object_is_type(status, json_type_array));
    expect(REOPT_V4 "&reoptimize=1&remaining=0" AUTH, "PUT", NULL, optimized);
    CHECK(reoptimize_route_v4(route, &all_stops, NULL) == 0 && matched());
    expect(REOPT_V4 AUTH, "PUT", criteria, "{} trailing");
    CHECK(optimize_route_by_criteria_v4(route, criteria) == ERR_JSON && matched() && !getJSONResponse());
    expect(REOPT_V4 AUTH, "PUT", criteria, "{\"status\":true}");
    CHECK(optimize_route_by_criteria_v4(route, criteria) == 0 && matched());

    const char move_url[] = "https://api.route4me.com/actions/route/move_route_destination.php?api_key=off%26line";
    const char move[] = "to_route_id=zone%2F4%20%26%3F&route_destination_id=9223372036854775807";
    const char positioned[] = "to_route_id=zone%2F4%20%26%3F&route_destination_id=9223372036854775807&after_destination_id=4294967301";
    expect(move_url, "POST", positioned, "{\"success\":true}");
    expect_urlencoded = 1;
    CHECK(move_route_destination(route, INT64_MAX, &member) == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "success", &status) && json_object_get_boolean(status));
    expect(move_url, "POST", move, "{} trailing");
    expect_urlencoded = 1;
    CHECK(move_route_destination(route, INT64_MAX, NULL) == ERR_JSON && matched() && !getJSONResponse());
    expect(move_url, "POST", move, "{\"success\":false,\"error\":\"sample\"}");
    expect_urlencoded = 1;
    CHECK(move_route_destination(route, INT64_MAX, NULL) == 0 && matched());

    struct MapPoint depot = {12.5, -40.25};
    const char form_start[] = "route_ids=z%262%2Ca%2B1&depot_address=North%20%26%20Main%3D2&remove_origin=";
    char form[160];
    snprintf(form, sizeof(form), "%sFalse&depot_lat=12.5&depot_lng=-40.25", form_start);
    expect(MERGE_ACTION, "POST", form, "{\"status\":true,\"route_id\":\"combined\"}");
    expect_urlencoded = 1;
    CHECK(merge_routes("z&2,a+1", "North & Main=2", depot, 0) == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "route_id", &id) &&
          !strcmp(json_object_get_string(id), "combined"));
    snprintf(form, sizeof(form), "%sTrue&depot_lat=12.5&depot_lng=-40.25", form_start);
    expect(MERGE_ACTION, "POST", form, "{\"status\":false}");
    expect_urlencoded = 1;
    CHECK(merge_routes("z&2,a+1", "North & Main=2", depot, 1) == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "status", &id) && !json_object_get_boolean(id));
    const char ordered[] = "[\"z&2\",\"a\\\"1\",\"z&2\"]";
    merge_ids = json_tokener_parse(ordered);
    CHECK(merge_ids != NULL);
    expect(MERGE_ACTION, "POST", ordered, "{\"status\":true}");
    CHECK(merge_routes_by_ids(merge_ids) == 0 && matched() && json_object_array_length(merge_ids) == 3);
    expect(MERGE_ACTION, "POST", ordered, "{} trailing");
    CHECK(merge_routes_by_ids(merge_ids) == ERR_JSON && matched() && !getJSONResponse());

    expect(NULL, NULL, NULL, NULL);
    CHECK(merge_routes(NULL, "depot", depot, 0) == ERR_PARAM);
    CHECK(merge_routes("one", "depot", depot, 0) == ERR_PARAM);
    CHECK(merge_routes(",one", "depot", depot, 0) == ERR_PARAM);
    CHECK(merge_routes("one,two,", "depot", depot, 0) == ERR_PARAM);
    CHECK(merge_routes("one,,two", "depot", depot, 0) == ERR_PARAM);
    CHECK(merge_routes("one,two", "", depot, 0) == ERR_PARAM);
    CHECK(merge_routes("one,two", "depot", depot, -1) == ERR_PARAM);
    CHECK(merge_routes("one,two", "depot", (struct MapPoint){91, 0}, 0) == ERR_PARAM);
    CHECK(merge_routes("one,two", "depot", (struct MapPoint){0, -181}, 0) == ERR_PARAM);
    CHECK(merge_routes_by_ids(NULL) == ERR_PARAM);
    json_object_array_add(merge_ids, json_object_new_int(3));
    CHECK(merge_routes_by_ids(merge_ids) == ERR_PARAM);
    json_object_array_put_idx(merge_ids, 3, json_object_new_string(""));
    CHECK(merge_routes_by_ids(merge_ids) == ERR_PARAM);
    json_object_array_del_idx(merge_ids, 1, 3);
    CHECK(merge_routes_by_ids(merge_ids) == ERR_PARAM && transfers == 0);
    CHECK(move_route_destination(NULL, 1, NULL) == ERR_PARAM && move_route_destination(route, 0, NULL) == ERR_PARAM);
    CHECK(move_route_destination(route, 1, &zero) == ERR_PARAM);
    CHECK(reoptimize_route_v3("", 0, "Time") == ERR_PARAM && reoptimize_route_v3(route, 2, "Time") == ERR_PARAM);
    CHECK(reoptimize_route_v3(route, 0, NULL) == ERR_PARAM && reoptimize_route_v4(NULL, NULL, NULL) == ERR_PARAM);
    CHECK(reoptimize_route_v4(route, &bad_flag, NULL) == ERR_PARAM && reoptimize_route_v4(route, NULL, "") == ERR_PARAM);
    CHECK(optimize_route_by_criteria_v4(route, NULL) == ERR_PARAM && optimize_route_by_criteria_v4(NULL, criteria) == ERR_PARAM);
    CHECK(set_route_destination_visited_v4(NULL, 1, 0) == ERR_PARAM && set_route_destination_visited_v4(route, 1, -1) == ERR_PARAM);
    CHECK(set_route_destination_departed_v4(route, 0, 1) == ERR_PARAM && set_route_destination_departed_v4(route, 1, 2) == ERR_PARAM);
    CHECK(update_route_address_departure(route, 1, 0, 0) == ERR_PARAM);
    CHECK(remove_optimization_destination_v4(NULL, destination) == ERR_PARAM && remove_optimization_destination_v4(route, 0) == ERR_PARAM);
    CHECK(resequence_route_v4("", NULL, sequence) == ERR_PARAM && resequence_route_v4(route, &zero, sequence) == ERR_PARAM);
    CHECK(resequence_route_v4(route, NULL, NULL) == ERR_PARAM && resequence_route_v4(route, NULL, "") == ERR_PARAM);
    range.order_by = "sideways";
    CHECK(get_route_status_v5("") == ERR_PARAM && get_route_status_history_v5(route, &range) == ERR_PARAM);
    CHECK(get_route_status_history_v5(NULL, NULL) == ERR_PARAM && rollback_route_status_v5("..") == ERR_PARAM);
    CHECK(update_route_status_v5(".", update) == ERR_PARAM && update_route_status_v5(route, "") == ERR_PARAM);
    CHECK(set_planned_route_status_v5(NULL) == ERR_PARAM);
    CHECK(update_route_stop_status_v5(NULL) == ERR_PARAM && update_route_stop_status_v5("") == ERR_PARAM);
    CHECK(set_route_address_visited(NULL, 1, 1, NULL) == ERR_PARAM);
    CHECK(set_route_address_departed("", 1, 1, NULL) == ERR_PARAM);
    CHECK(set_route_address_visited(route, 0, 1, NULL) == ERR_PARAM);
    CHECK(set_route_address_departed(route, -1, 1, NULL) == ERR_PARAM);
    CHECK(set_route_address_visited(route, 1, 2, NULL) == ERR_PARAM);
    CHECK(set_route_address_departed(route, 1, -1, NULL) == ERR_PARAM);
    CHECK(set_route_address_visited(route, 1, 1, &invalid_member) == ERR_PARAM);
    CHECK(get_route_destination_address(NULL, 17) == ERR_PARAM && get_route_destination_address("", 17) == ERR_PARAM);
    CHECK(get_route_destination_address(route, 0) == ERR_PARAM && get_route_destination_address(route, -1) == ERR_PARAM);
    CHECK(update_route_destination_address("", 17, payload) == ERR_PARAM);
    CHECK(update_route_destination_address(route, 0, payload) == ERR_PARAM);
    CHECK(update_route_destination_address(route, 17, NULL) == ERR_PARAM && update_route_destination_address(route, 17, "") == ERR_PARAM);
    CHECK(transfers == 0);
done:
    json_object_put(merge_ids);
    json_object_put(options);
    cleanUp();
    return result;
}
