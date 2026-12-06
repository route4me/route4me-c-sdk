#include <curl/curl.h>
#include <route4me.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#define OA "https://oa.route4me.com/api/v1/analysis/"
#define OA_PROXY "https://oa.route4me.com/api/v1/route-data-proxy/"
#define REPORT_SETTINGS "https://oa.route4me.com/api/v1/report/settings/?" KEY
#define DETECTED "https://oa.route4me.com/api/v1/audit/members/4294967321/detected-routes"
#define DEPOTS "https://oa.route4me.com/api/v1/depot/"
#define DEPOT_API "https://apps.route4me.com/depots/api/v0.1/"
#define DEPOT_DOCS "https://apps.route4me.com/depots/docs/"
#define KEY "api_key=off%26line"
#define JSON_ACCEPT "Accept: application/json"
#define XLS_ACCEPT "Accept: application/vnd.openxmlformats-officedocument.spreadsheetml.sheet"

static const char *path, *query, *expected_accept, *url;
static const char *method, *expected_method;
static const char *body, *expected_body;
static int expect_export_form;
static const char *reply;
static size_t reply_size;
static long http_status;
static int transfers, mismatch;
static struct curl_slist *headers;
static curl_write_callback writer;
static void *writer_data;

static void expect(const char *endpoint, const char *fields, const char *header,
                   const char *data, size_t size, long status)
{
    path = endpoint;
    method = expected_method = "GET";
    body = expected_body = NULL;
    expect_export_form = 0;
    query = fields;
    expected_accept = header;
    reply = data;
    reply_size = size;
    http_status = status;
    url = NULL;
    writer = NULL;
    writer_data = NULL;
    transfers = mismatch = 0;
}

/* Query order is immaterial. Require exactly the expected unique fields. */
static int matches_url(void)
{
    if (!url || !path)
        return 0;
    if (!query)
        return strcmp(url, path) == 0;
    size_t length = strlen(path);
    if (strncmp(url, path, length) || url[length] != '?')
        return 0;
    const char *actual = url + length + 1;
    if (strlen(actual) != strlen(query))
        return 0;
    for (const char *field = query; *field;) {
        size_t size = strcspn(field, "&");
        int found = 0;
        for (const char *item = actual; *item;) {
            size_t n = strcspn(item, "&");
            if (n == size && memcmp(item, field, n) == 0)
                ++found;
            item += n;
            if (*item)
                ++item;
        }
        if (found != 1)
            return 0;
        field += size;
        if (*field)
            ++field;
    }
    return 1;
}

CURLcode __wrap_curl_easy_setopt(CURL *handle, CURLoption option, ...)
{
    (void)handle;
    va_list args;
    va_start(args, option);
    switch (option) {
        case CURLOPT_URL: url = va_arg(args, const char *); break;
        case CURLOPT_HTTPHEADER: headers = va_arg(args, struct curl_slist *); break;
        case CURLOPT_WRITEFUNCTION: writer = va_arg(args, curl_write_callback); break;
        case CURLOPT_WRITEDATA: writer_data = va_arg(args, void *); break;
        case CURLOPT_CUSTOMREQUEST: method = va_arg(args, const char *); break;
        case CURLOPT_POST: if (va_arg(args, long)) method = "POST"; break;
        case CURLOPT_POSTFIELDS: body = va_arg(args, const char *); break;
        case CURLOPT_MIMEPOST: mismatch = 1; break;
        default: break;
    }
    va_end(args);
    return CURLE_OK;
}

CURLcode __wrap_curl_easy_perform(CURL *handle)
{
    (void)handle;
    ++transfers;
    int content_count = 0, accept_count = 0;
    const char *content_type = expect_export_form ? "Content-Type: application/x-www-form-urlencoded" :
                                                    "Content-Type: application/json";
    for (const struct curl_slist *h = headers; h; h = h->next) {
        if (!strcmp(h->data, content_type))
            ++content_count;
        else if (expected_accept && !strcmp(h->data, expected_accept))
            ++accept_count;
        else
            mismatch = 1;
    }
    /* libcurl supplies the form media type and wildcard Accept by default on a POST. */
    int header_counts_match = expect_export_form ? accept_count <= 1 && content_count <= 1 :
                              accept_count == (expected_accept != NULL) && content_count == (expected_body != NULL);
    if (!matches_url() || !header_counts_match ||
        !writer || !method || strcmp(method, expected_method) ||
        (expected_body ? !body || strcmp(body, expected_body) : body != NULL)) {
        mismatch = 1;
        return CURLE_OK;
    }
    size_t half = reply_size / 2;
    if (writer((char *)reply, 1, half, writer_data) != half ||
        writer((char *)reply + half, 1, reply_size - half, writer_data) != reply_size - half)
        mismatch = 1;
    return CURLE_OK;
}

CURLcode __wrap_curl_easy_getinfo(CURL *handle, CURLINFO info, ...)
{
    (void)handle;
    if (info != CURLINFO_RESPONSE_CODE)
        return CURLE_UNKNOWN_OPTION;
    va_list args;
    va_start(args, info);
    *va_arg(args, long *) = http_status;
    va_end(args);
    return CURLE_OK;
}

static int matched(void)
{
    return transfers == 1 && !mismatch && !headers;
}

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr, "Route analysis check failed at line %d: %s\n", __LINE__, #condition); \
    result = 1; goto done; \
} } while (0)

static void expect_depot_read(const char *endpoint, const char *fields, const char *response, long status)
{
    expect(endpoint, fields, NULL, response, strlen(response), status);
}

static void expect_report_settings(const char *endpoint, const char *verb, const char *payload,
                                   const char *response, long status)
{
    expect(endpoint, NULL, JSON_ACCEPT, response, strlen(response), status);
    expected_method = verb;
    expected_body = payload;
}

static void expect_stop_detection(const char *request, const char *response, long code)
{
    expect("https://oa.route4me.com/api/v1/stops/detect", KEY, JSON_ACCEPT, response, strlen(response), code);
    expected_method = "POST";
    expected_body = request;
}

static int check_stop_detection(void)
{
    int result = 0;
    const char request[] = "{ \"vehicle_median_int\":30, \"max_distance\":50, \"extension\":false,"
                           "\"trace\":[[41.0,-73.0,1700000000,0],[41.0,-73.0,1700000300,0]] }\n";
    const char response[] = "{\"stops\":[{\"index\":0,\"point\":[41.0,-73.0],\"timestamp\":1700000000,"
                            "\"timestamp_next\":1700000300,\"stop_duration\":300,\"label\":\"yard\"}],\"version\":1}";
    expect_stop_detection(request, response, 200);
    CHECK(detect_oa_stops(request) == 0 && matched() && !strcmp(getRawResponse(), response));
    json_object *stops = NULL, *field = NULL;
    CHECK(json_object_object_get_ex(getJSONResponse(), "stops", &stops) && json_object_array_length(stops) == 1);
    json_object *stop = json_object_array_get_idx(stops, 0);
    CHECK(json_object_object_get_ex(stop, "stop_duration", &field) && json_object_get_int(field) == 300 &&
          json_object_object_get_ex(stop, "label", &field) && json_object_object_get_ex(getJSONResponse(), "version", &field));

    const char *bad[] = {"{}", "{\"stops\":{}}", "[]", "null", "{\"stops\":[]} tail", ""};
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); ++i) {
        expect_stop_detection(request, bad[i], 200);
        CHECK(detect_oa_stops(request) == ERR_JSON && matched() && !getJSONResponse() && !strcmp(getRawResponse(), bad[i]));
    }
    expect_stop_detection(request, response, 403);
    CHECK(detect_oa_stops(request) == ERR_CURL_RESP && matched() && !getJSONResponse());
    expect_stop_detection(request, "{\"stops\":[]}", 200);
    CHECK(detect_oa_stops(request) == 0 && matched() && !getErrorCode());
    expect(NULL, NULL, NULL, NULL, 0, 0);
    CHECK(detect_oa_stops(NULL) == ERR_PARAM && detect_oa_stops("[]") == ERR_PARAM &&
          detect_oa_stops("{} trailing") == ERR_PARAM && !transfers);
done:
    return result;
}

#define DIRECTORY "https://oa.route4me.com/api/v1/user/"

static void expect_member_device(const char *endpoint, const char *response, long status)
{
    expect(endpoint, KEY, JSON_ACCEPT, response, strlen(response), status);
}

static int check_member_devices(void)
{
    int result = 0;
    const char devices[] = DIRECTORY "members/devices";
    const char member_devices[] = DIRECTORY "members/m%20%26%2F%3F/devices";
    const char device[] = DIRECTORY "members/devices/d%20%26%2F%3F";
    const char track[] = DIRECTORY "members/devices/d%20%26%2F%3F/track";
    const char stop[] = DIRECTORY "members/devices/d%20%26%2F%3F/stops/4294967301";
    const char id[] = "d &/?";
    const char rows[] = "{ \"data\":[{\"external_id\":\"first\",\"vehicle_model\":null},{\"external_id\":\"second\"}],"
                        "\"metadata\":{\"total\":2},\"future_field\":true }\n";
    const char positions[] = "[{\"timestamp\":4294967301,\"latitude\":1.5,\"longitude\":-2.0,"
                             "\"custom_data\":{\"extra\":false}},{\"timestamp\":4294967302}]";
    const char record[] = "{\"data\":{\"stop_timestamp\":4294967301,\"stop_duration\":12,\"extra\":null}}";
    const char failure[] = "{\"code\":\"argument.required\",\"error\":\"Stop missing\",\"message\":\"Missing stop\","
                           "\"method\":\"GET\",\"details\":{\"device_id\":\"sample\",\"stop_timestamp\":\"0\"}}";
    json_object *data = NULL, *field = NULL, *value = NULL;

    expect_member_device(devices, rows, 200);
    CHECK(list_oa_member_devices(NULL) == 0 && matched() && !strcmp(getRawResponse(), rows));
    CHECK(json_object_object_get_ex(getJSONResponse(), "metadata", &field) &&
          json_object_object_get_ex(field, "total", &value) && json_object_get_int(value) == 2);
    expect_member_device(member_devices, "{\"data\":[],\"metadata\":{\"total\":0}}", 200);
    CHECK(list_oa_member_devices("m &/?") == 0 && matched() && json_object_object_get_ex(getJSONResponse(), "data", &data) &&
          json_object_array_length(data) == 0);
    expect_member_device(device, rows, 200);
    CHECK(get_oa_member_device(id) == 0 && matched() && json_object_object_get_ex(getJSONResponse(), "future_field", &field));
    CHECK(json_object_object_get_ex(getJSONResponse(), "data", &data) && json_object_array_length(data) == 2 &&
          json_object_object_get_ex(json_object_array_get_idx(data, 0), "vehicle_model", &field) && !field &&
          json_object_object_get_ex(json_object_array_get_idx(data, 1), "external_id", &field) &&
          !strcmp(json_object_get_string(field), "second"));
    expect_member_device(track, positions, 200);
    CHECK(get_oa_member_device_track(id) == 0 && matched() && !strcmp(getRawResponse(), positions) &&
          json_object_array_length(getJSONResponse()) == 2);
    CHECK(json_object_object_get_ex(json_object_array_get_idx(getJSONResponse(), 0), "custom_data", &field) &&
          json_object_object_get_ex(field, "extra", &value) && !json_object_get_boolean(value));
    expect_member_device(stop, record, 200);
    CHECK(get_oa_member_device_stop(id, UINT64_C(4294967301)) == 0 && matched() &&
          json_object_object_get_ex(getJSONResponse(), "data", &data) && json_object_object_get_ex(data, "stop_timestamp", &field) &&
          json_object_get_uint64(field) == UINT64_C(4294967301));
    expect_member_device(DIRECTORY "members/devices/id/stops/18446744073709551615", record, 200);
    CHECK(get_oa_member_device_stop("id", UINT64_MAX) == 0 && matched());

    expect_member_device(device, "{\"data\":{}}", 200);
    CHECK(get_oa_member_device(id) == ERR_JSON && matched() && !getJSONResponse());
    expect_member_device(devices, "{\"data\":[null]}", 200);
    CHECK(list_oa_member_devices(NULL) == ERR_JSON && matched() && !getJSONResponse());
    expect_member_device(track, "{\"data\":[]}", 200);
    CHECK(get_oa_member_device_track(id) == ERR_JSON && matched() && !getJSONResponse());
    expect_member_device(track, "[42]", 200);
    CHECK(get_oa_member_device_track(id) == ERR_JSON && matched() && !getJSONResponse());
    expect_member_device(stop, "{\"data\":[]}", 200);
    CHECK(get_oa_member_device_stop(id, UINT64_C(4294967301)) == ERR_JSON && matched() && !getJSONResponse());
    expect_member_device(stop, failure, 200);
    CHECK(get_oa_member_device_stop(id, UINT64_C(4294967301)) == ERR_CURL_RESP && matched() && !getJSONResponse());
    expect_member_device(DIRECTORY "members/devices/id/stops/0", failure, 404);
    CHECK(get_oa_member_device_stop("id", 0) == ERR_CURL_RESP && matched() && !getJSONResponse());
    expect_member_device(devices, rows, 302);
    CHECK(list_oa_member_devices(NULL) == ERR_CURL_RESP && matched());
    expect_member_device(track, "[] trailing", 200);
    CHECK(get_oa_member_device_track(id) == ERR_JSON && matched());
    expect_member_device(track, "[]", 200);
    CHECK(get_oa_member_device_track(id) == 0 && matched() && !getErrorCode());
    expect(NULL, NULL, NULL, NULL, 0, 0);
    CHECK(list_oa_member_devices("") == ERR_PARAM && get_oa_member_device(NULL) == ERR_PARAM &&
          get_oa_member_device_track("..") == ERR_PARAM && get_oa_member_device_stop(" \t", 0) == ERR_PARAM && !transfers);
done:
    return result;
}

static int check_directory_reads(void)
{
    const struct { enum OaDirectoryGroup group; enum OaDirectoryView view; const char *path; } lists[] = {
        {OA_DIRECTORY_ADMINS, OA_DIRECTORY_ALL, DIRECTORY "admins"},
        {OA_DIRECTORY_ADMINS, OA_DIRECTORY_ACTIVE, DIRECTORY "admins/active"},
        {OA_DIRECTORY_AFFILIATES, OA_DIRECTORY_ALL, DIRECTORY "affiliates"},
        {OA_DIRECTORY_AFFILIATES, OA_DIRECTORY_ACTIVE, DIRECTORY "affiliates/active"},
        {OA_DIRECTORY_PARTICIPANTS, OA_DIRECTORY_PLAIN, DIRECTORY "participants/plain"},
        {OA_DIRECTORY_PARTICIPANTS, OA_DIRECTORY_INACTIVE, DIRECTORY "participants/non-active"},
        {OA_DIRECTORY_VENDORS, OA_DIRECTORY_ALL, DIRECTORY "vendors"},
        {OA_DIRECTORY_VENDORS, OA_DIRECTORY_ACTIVE, DIRECTORY "vendors/active"}
    };
    const struct { enum OaDirectoryGroup group; const char *path; } users[] = {
        {OA_DIRECTORY_ADMINS, DIRECTORY "admins/id%2F1%20%26%3F"},
        {OA_DIRECTORY_AFFILIATES, DIRECTORY "affiliates/id%2F1%20%26%3F"},
        {OA_DIRECTORY_PARTICIPANTS, DIRECTORY "participants/id%2F1%20%26%3F"},
        {OA_DIRECTORY_VENDORS, DIRECTORY "vendors/id%2F1%20%26%3F"}
    };
    const char list[] = "{ \"data\": [{\"user_id\":\"example\",\"locale\":null}], \"metadata\":{\"recordsTotal\":2},\"extra\":true }\n";
    const char user[] = "{\"data\":{\"user_id\":\"example\",\"vendor_id\":9,\"timezone\":null},\"extra\":1}";
    const char empty[] = "{\"data\":[]}";
    json_object *data = NULL, *meta = NULL, *field = NULL;
    const uint32_t limit = 500, max_limit = UINT32_MAX;
    int result = 0;
    for (size_t i = 0; i < sizeof(lists) / sizeof(lists[0]); ++i) {
        expect(lists[i].path, KEY, JSON_ACCEPT, list, strlen(list), 200);
        CHECK(list_oa_directory_users(lists[i].group, lists[i].view, NULL) == 0 && matched() && !strcmp(getRawResponse(), list));
        CHECK(json_object_object_get_ex(getJSONResponse(), "data", &data) && json_object_array_length(data) == 1);
        CHECK(json_object_object_get_ex(getJSONResponse(), "metadata", &meta) &&
              json_object_object_get_ex(meta, "recordsTotal", &field) && json_object_get_int(field) == 2);
    }
    for (size_t i = 0; i < sizeof(users) / sizeof(users[0]); ++i) {
        expect(users[i].path, KEY, JSON_ACCEPT, user, strlen(user), 200);
        CHECK(get_oa_directory_user(users[i].group, "id/1 &?") == 0 && matched() && !strcmp(getRawResponse(), user));
        CHECK(json_object_object_get_ex(getJSONResponse(), "data", &data) && json_object_object_get_ex(data, "user_id", &field));
        CHECK(json_object_object_get_ex(data, "timezone", &field) && !field);
    }
    expect(DIRECTORY "affiliates", KEY "&limit=500", JSON_ACCEPT, empty, strlen(empty), 200);
    CHECK(list_oa_directory_users(OA_DIRECTORY_AFFILIATES, OA_DIRECTORY_ALL, &limit) == 0 && matched());
    expect(DIRECTORY "affiliates", KEY "&limit=4294967295", JSON_ACCEPT, empty, strlen(empty), 200);
    CHECK(list_oa_directory_users(OA_DIRECTORY_AFFILIATES, OA_DIRECTORY_ALL, &max_limit) == 0 && matched());

    const char *const malformed[] = {"null", "[]", "{}", "{\"data\":null}", "{\"data\":{}}", "{\"data\":[null]}", "{} trailing"};
    for (size_t i = 0; i < sizeof(malformed) / sizeof(malformed[0]); ++i) {
        expect(DIRECTORY "vendors", KEY, JSON_ACCEPT, malformed[i], strlen(malformed[i]), 200);
        CHECK(list_oa_directory_users(OA_DIRECTORY_VENDORS, OA_DIRECTORY_ALL, NULL) == ERR_JSON &&
              matched() && !getJSONResponse() && !strcmp(getRawResponse(), malformed[i]));
    }
    expect(DIRECTORY "admins/id", KEY, JSON_ACCEPT, empty, strlen(empty), 200);
    CHECK(get_oa_directory_user(OA_DIRECTORY_ADMINS, "id") == ERR_JSON && matched() && !getJSONResponse());
    expect(DIRECTORY "admins/id", KEY, JSON_ACCEPT, user, strlen(user), 403);
    CHECK(get_oa_directory_user(OA_DIRECTORY_ADMINS, "id") == ERR_CURL_RESP && matched() && !getJSONResponse());
    expect(DIRECTORY "admins/id", KEY, JSON_ACCEPT, user, strlen(user), 200);
    CHECK(get_oa_directory_user(OA_DIRECTORY_ADMINS, "id") == 0 && matched() && !getErrorCode());
    expect(NULL, NULL, NULL, NULL, 0, 0);
    CHECK(get_oa_directory_user(OA_DIRECTORY_VENDORS, NULL) == ERR_PARAM && get_oa_directory_user(OA_DIRECTORY_ADMINS, " \t") == ERR_PARAM);
    CHECK(get_oa_directory_user(OA_DIRECTORY_AFFILIATES, "..") == ERR_PARAM && get_oa_directory_user((enum OaDirectoryGroup)-1, "x") == ERR_PARAM);
    CHECK(list_oa_directory_users(OA_DIRECTORY_PARTICIPANTS, OA_DIRECTORY_ACTIVE, NULL) == ERR_PARAM);
    CHECK(list_oa_directory_users(OA_DIRECTORY_VENDORS, OA_DIRECTORY_PLAIN, NULL) == ERR_PARAM);
    CHECK(list_oa_directory_users(OA_DIRECTORY_ADMINS, OA_DIRECTORY_ALL, &limit) == ERR_PARAM);
    CHECK(list_oa_directory_users(OA_DIRECTORY_AFFILIATES, OA_DIRECTORY_ACTIVE, &limit) == ERR_PARAM);
    CHECK(list_oa_directory_users((enum OaDirectoryGroup)99, OA_DIRECTORY_ALL, NULL) == ERR_PARAM);
    CHECK(list_oa_directory_users(OA_DIRECTORY_ADMINS, (enum OaDirectoryView)-1, NULL) == ERR_PARAM && !transfers);
done:
    return result;
}

static void expect_directory_write(const char *endpoint, const char *verb, const char *payload,
                                   const char *response, long code)
{
    expect(endpoint, KEY, JSON_ACCEPT, response, strlen(response), code);
    expected_method = verb;
    expected_body = payload;
}

static int check_directory_writes(void)
{
    const struct { enum OaDirectoryGroup group; const char *collection; const char *member; } users[] = {
        {OA_DIRECTORY_ADMINS, DIRECTORY "admins", DIRECTORY "admins/id%2F1%20%26%3F"},
        {OA_DIRECTORY_AFFILIATES, DIRECTORY "affiliates", DIRECTORY "affiliates/id%2F1%20%26%3F"},
        {OA_DIRECTORY_PARTICIPANTS, DIRECTORY "participants", DIRECTORY "participants/id%2F1%20%26%3F"},
        {OA_DIRECTORY_VENDORS, DIRECTORY "vendors", DIRECTORY "vendors/id%2F1%20%26%3F"}
    };
    const char user[] = "id/1 &?";
    const char body[] = "{ \"company_name\" : \"A & B\", \"extra\" : null, \"vendor_id\" : 4294967331 }\n";
    const char envelope[] = "{ \"data\": {\"user_id\":\"example\",\"locale\":null},\"extra\":true }\n";
    json_object *data = NULL, *field = NULL;
    int result = 0;
    for (size_t i = 0; i < sizeof(users) / sizeof(users[0]); ++i) {
        if (users[i].group != OA_DIRECTORY_AFFILIATES) {
            expect_directory_write(users[i].collection, "POST", body, envelope, 201);
            CHECK(create_oa_directory_user(users[i].group, body) == 0 && matched() && !strcmp(getRawResponse(), envelope));
        }
        expect_directory_write(users[i].member, "PUT", body, envelope, 200);
        CHECK(update_oa_directory_user(users[i].group, user, body) == 0 && matched());
        for (int active = 0; active <= 1; ++active) {
            expect_directory_write(users[i].member, "PATCH", active ? "{\"is_active\":true}" : "{\"is_active\":false}",
                                   envelope, 200);
            CHECK(set_oa_directory_user_active(users[i].group, user, active) == 0 && matched() && !strcmp(getRawResponse(), envelope));
            CHECK(json_object_object_get_ex(getJSONResponse(), "data", &data) &&
                  json_object_object_get_ex(data, "locale", &field) && !field &&
                  json_object_object_get_ex(getJSONResponse(), "extra", &field));
        }
    }
    expect_directory_write(users[0].collection, "POST", body, "{\"data\":[]}", 200);
    CHECK(create_oa_directory_user(OA_DIRECTORY_ADMINS, body) == ERR_JSON && matched() && !getJSONResponse());
    expect_directory_write(users[2].member, "PUT", body, "{} trailing", 200);
    CHECK(update_oa_directory_user(OA_DIRECTORY_PARTICIPANTS, user, body) == ERR_JSON && matched() && !getJSONResponse());
    expect_directory_write(users[1].member, "PATCH", "{\"is_active\":false}", envelope, 403);
    CHECK(set_oa_directory_user_active(OA_DIRECTORY_AFFILIATES, user, 0) == ERR_CURL_RESP && matched() && !getJSONResponse());
    expect_directory_write(users[1].member, "PATCH", "{\"is_active\":false}", envelope, 200);
    CHECK(set_oa_directory_user_active(OA_DIRECTORY_AFFILIATES, user, 0) == 0 && matched() && !getErrorCode());
    expect(NULL, NULL, NULL, NULL, 0, 0);
    CHECK(create_oa_directory_user(OA_DIRECTORY_AFFILIATES, body) == ERR_PARAM);
    CHECK(create_oa_directory_user(OA_DIRECTORY_VENDORS, "[]") == ERR_PARAM);
    CHECK(create_oa_directory_user((enum OaDirectoryGroup)-1, body) == ERR_PARAM);
    CHECK(update_oa_directory_user(OA_DIRECTORY_AFFILIATES, NULL, body) == ERR_PARAM);
    CHECK(update_oa_directory_user(OA_DIRECTORY_ADMINS, user, "{} x") == ERR_PARAM);
    CHECK(update_oa_directory_user(OA_DIRECTORY_VENDORS, "..", body) == ERR_PARAM);
    CHECK(set_oa_directory_user_active(OA_DIRECTORY_PARTICIPANTS, user, -1) == ERR_PARAM);
    CHECK(set_oa_directory_user_active(OA_DIRECTORY_VENDORS, "", 0) == ERR_PARAM && !transfers);
done:
    return result;
}

static int check_report_settings(void)
{
    int result = 0;
    const char user[] = "team /?&+";
    const char item[] = REPORT_SETTINGS "&user_id=team%20%2F%3F%26%2B";
    const char payload[] = "{ \"settings\" : {\"miles_per_gallon\":18,\"extra\":false},"
                           " \"user_id\":\"team /?&+\", \"description\":\"Test settings\" }\n";
    const char record[] = "{\"user_id\":\"team /?&+\",\"settings_id\":\"settings-7\","
                          "\"description\":\"Test settings\",\"created_at\":10,\"updated_at\":20,"
                          "\"settings\":{\"miles_per_gallon\":18},\"report_settings\":{\"ID\":\"ref-7\"}}";
    const char acknowledgment[] = "{\"message\":\"Removed test settings\"}";
    const char minimal[] = "{\"user_id\":\"u\",\"settings\":{}}";
    json_object *field = NULL, *value = NULL;

    expect_report_settings(REPORT_SETTINGS, "POST", payload, record, 201);
    CHECK(create_oa_report_settings(payload) == 0 && matched());
    CHECK(getRawResponse() && !strcmp(getRawResponse(), record));
    CHECK(json_object_object_get_ex(getJSONResponse(), "report_settings", &field) &&
          json_object_object_get_ex(field, "ID", &value) && !strcmp(json_object_get_string(value), "ref-7"));
    expect_report_settings(item, "GET", NULL, record, 200);
    CHECK(get_oa_report_settings(user) == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "settings", &field) &&
          json_object_object_get_ex(field, "miles_per_gallon", &value) && json_object_get_int(value) == 18);
    CHECK(json_object_object_get_ex(getJSONResponse(), "user_id", &field) && !strcmp(json_object_get_string(field), user));
    expect_report_settings(item, "DELETE", NULL, acknowledgment, 200);
    CHECK(delete_oa_report_settings(user) == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "message", &field) &&
          !strcmp(json_object_get_string(field), "Removed test settings"));
    expect_report_settings(REPORT_SETTINGS, "POST", minimal, "{\"settings\":{}}", 200);
    CHECK(create_oa_report_settings(minimal) == 0 && matched());

    expect_report_settings(item, "GET", NULL, "{\"message\":\"forbidden\"}", 403);
    CHECK(get_oa_report_settings(user) == ERR_CURL_RESP && matched() && !getJSONResponse());
    expect_report_settings(item, "GET", NULL, "{\"settings\":[]}", 200);
    CHECK(get_oa_report_settings(user) == ERR_JSON && matched() && !getJSONResponse());
    expect_report_settings(REPORT_SETTINGS, "POST", payload, "{\"settings\":{}} trailing", 200);
    CHECK(create_oa_report_settings(payload) == ERR_JSON && matched() && !getJSONResponse());
    expect_report_settings(item, "DELETE", NULL, "{\"message\":3}", 200);
    CHECK(delete_oa_report_settings(user) == ERR_JSON && matched() && !getJSONResponse());
    expect_report_settings(item, "DELETE", NULL, "", 204);
    CHECK(delete_oa_report_settings(user) == ERR_JSON && matched() && !getJSONResponse());
    expect_report_settings(item, "GET", NULL, record, 200);
    CHECK(get_oa_report_settings(user) == 0 && matched() && !getErrorCode());
    CHECK(getRawResponse() && !strcmp(getRawResponse(), record));

    expect(NULL, NULL, NULL, NULL, 0, 0);
    CHECK(get_oa_report_settings(NULL) == ERR_PARAM && delete_oa_report_settings("") == ERR_PARAM);
    CHECK(create_oa_report_settings(NULL) == ERR_PARAM && create_oa_report_settings("[]") == ERR_PARAM);
    CHECK(create_oa_report_settings("{\"settings\":{}}") == ERR_PARAM);
    CHECK(create_oa_report_settings("{\"user_id\":\" \",\"settings\":{}}") == ERR_PARAM);
    CHECK(create_oa_report_settings("{\"user_id\":\"u\",\"settings\":[]}") == ERR_PARAM);
    CHECK(!transfers);
done:
    return result;
}

static int check_oa_vehicle_info(void)
{
    const char endpoint[] = "https://oa.route4me.com/api/v1/vehicles_info/all";
    const char query[] = KEY "&limit=4294967300";
    const char page[] = "{\"metadata\":{\"total\":4294967301},\"data\":[{\"vehicle_id\":\"v2\",\"external_id\":\"0001\"},"
                        "{\"vehicle_id\":\"v1\",\"last_moved_at\":null}],\"more\":true}";
    const char empty[] = "{\"metadata\":{\"total\":0},\"data\":[]}";
    int result = 0;
    expect(endpoint, query, JSON_ACCEPT, page, sizeof(page) - 1, 200);
    CHECK(list_oa_vehicle_info(INT64_C(4294967300)) == 0 && matched() && !strcmp(getRawResponse(), page));
    json_object *obj = getJSONResponse(), *rows = NULL, *meta = NULL;
    CHECK(json_object_object_get_ex(obj, "metadata", &meta) &&
          json_object_get_int64(json_object_object_get(meta, "total")) == INT64_C(4294967301));
    CHECK(json_object_object_get_ex(obj, "data", &rows) && json_object_array_length(rows) == 2 &&
          !strcmp(json_object_get_string(json_object_object_get(json_object_array_get_idx(rows, 0), "external_id")), "0001"));
    const char *invalid[] = {"[]", "{}", "{\"data\":[null]}", "{\"data\":{}}", "{\"data\":[]} extra"};
    for (size_t i = 0; i < sizeof(invalid) / sizeof(invalid[0]); ++i) {
        expect(endpoint, query, JSON_ACCEPT, invalid[i], strlen(invalid[i]), 200);
        CHECK(list_oa_vehicle_info(INT64_C(4294967300)) == ERR_JSON && matched() && !getJSONResponse());
    }
    expect(endpoint, query, JSON_ACCEPT, page, sizeof(page) - 1, 403);
    CHECK(list_oa_vehicle_info(INT64_C(4294967300)) == ERR_CURL_RESP && matched() && !getJSONResponse());
    expect(endpoint, KEY "&limit=2", JSON_ACCEPT, empty, sizeof(empty) - 1, 200);
    CHECK(list_oa_vehicle_info(2) == 0 && matched() && !getErrorCode());
    expect(NULL, NULL, NULL, NULL, 0, 0);
    CHECK(list_oa_vehicle_info(0) == ERR_PARAM && list_oa_vehicle_info(-1) == ERR_PARAM && !transfers);
done:
    return result;
}

static int check_grouped_statistics(void)
{
    static const struct { enum OaStatistic statistic; const char *path; } cases[] = {
        {OA_STATS_GPS_TRACKS, "gps-track/received"}, {OA_STATS_ANALYSIS_SESSIONS, "analysis-session/created"},
        {OA_STATS_DEPOTS, "depot/detected"}, {OA_STATS_ROUTES, "route/created"},
        {OA_STATS_ROUTE_DESTINATIONS, "route-destination/created"}, {OA_STATS_STOPS, "stop/detected"},
        {OA_STATS_TELEMATICS_CONNECTIONS, "telematic-connection/created"}
    };
    const char query[] = KEY "&from_ts=0&trim_ts=4294967400";
    const char full[] = "{\"data\":[{\"time\":\"2025-01-01T00:00:00Z\",\"counter\":4294967401},"
                        "{\"time\":\"2025-01-02T00:00:00Z\",\"counter\":0}],\"units\":\"groups\"}";
    int result = 0;
    char endpoint[128];
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        snprintf(endpoint, sizeof(endpoint), "https://oa.route4me.com/api/v1/statistics/%s/count-grouped", cases[i].path);
        expect(endpoint, query, JSON_ACCEPT, full, sizeof(full) - 1, 200);
        CHECK(get_oa_grouped_statistics(cases[i].statistic, 0, INT64_C(4294967400)) == 0 && matched());
        json_object *data = NULL, *counter = NULL;
        CHECK(getRawResponse() && !strcmp(getRawResponse(), full) && json_object_object_get_ex(getJSONResponse(), "data", &data));
        CHECK(json_object_array_length(data) == 2 && json_object_object_get_ex(json_object_array_get_idx(data, 0), "counter", &counter));
        CHECK(json_object_get_int64(counter) == INT64_C(4294967401));
    }
    const char *invalid[] = {"broken", "null", "[]", "{}", "{\"data\":{}}", "{\"data\":[null]}", "{\"data\":[{\"counter\":1}]}",
                             "{\"data\":[{\"time\":\"t\",\"counter\":\"1\"}]}"};
    for (size_t i = 0; i < sizeof(invalid) / sizeof(invalid[0]); ++i) {
        expect(endpoint, query, JSON_ACCEPT, invalid[i], strlen(invalid[i]), 200);
        CHECK(get_oa_grouped_statistics(OA_STATS_TELEMATICS_CONNECTIONS, 0, INT64_C(4294967400)) == ERR_JSON &&
              matched() && !getJSONResponse());
    }
    const char empty[] = "{\"data\":[]}";
    expect(endpoint, query, JSON_ACCEPT, empty, sizeof(empty) - 1, 403);
    CHECK(get_oa_grouped_statistics(OA_STATS_TELEMATICS_CONNECTIONS, 0, INT64_C(4294967400)) == ERR_CURL_RESP && matched());
    expect(endpoint, query, JSON_ACCEPT, empty, sizeof(empty) - 1, 200);
    CHECK(get_oa_grouped_statistics(OA_STATS_TELEMATICS_CONNECTIONS, 0, INT64_C(4294967400)) == 0 && matched() && !getErrorCode());
    expect(NULL, NULL, NULL, NULL, 0, 0);
    CHECK(get_oa_grouped_statistics((enum OaStatistic)-1, 0, 1) == ERR_PARAM && !transfers);
    CHECK(get_oa_grouped_statistics(OA_STATS_ROUTES, -1, 1) == ERR_PARAM && !transfers);
    CHECK(get_oa_grouped_statistics(OA_STATS_ROUTES, 2, 1) == ERR_PARAM && !transfers);
done:
    return result;
}

static int check_route_data_proxy(void)
{
    int result = 0;
    const char id[] = "route /+?&";
    const char planned_url[] = OA_PROXY "route%20%2F%2B%3F%26";
    const char actual_url[] = OA_PROXY "actual/route%20%2F%2B%3F%26";
    const char combined_url[] = OA_PROXY "combined/route%20%2F%2B%3F%26";
    const char planned[] = "{\"route_id\":\"plan-1\",\"extra\":{\"revision\":3}}";
    const char actual[] = "{\"addresses\":[],\"vehicle\":{},\"raw_track\":[],\"trip_time\":90,"
                          "\"trip_distance\":1.25,\"trip_costs\":2,\"label\":\"Example\"}";
    const char combined[] = "{\"data\":{\"depots\":[],\"routes\":{},\"savings\":{}},"
                            "\"metadata\":{\"is_round_trip\":false,\"is_eligible\":true,"
                            "\"analyzed_route_id\":\"analysis-1\"},\"extension\":null}";
    json_object *field = NULL, *value = NULL;

    expect(planned_url, KEY, JSON_ACCEPT, planned, sizeof(planned) - 1, 200);
    CHECK(get_oa_route_data_proxy(OA_ROUTE_DATA_PLANNED, id) == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "extra", &field) &&
          json_object_object_get_ex(field, "revision", &value) && json_object_get_int(value) == 3);
    expect(actual_url, KEY, JSON_ACCEPT, actual, sizeof(actual) - 1, 200);
    CHECK(get_oa_route_data_proxy(OA_ROUTE_DATA_ACTUAL, id) == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "trip_distance", &field) &&
          json_object_get_double(field) == 1.25);
    expect(combined_url, KEY, JSON_ACCEPT, combined, sizeof(combined) - 1, 200);
    CHECK(get_oa_route_data_proxy(OA_ROUTE_DATA_COMBINED, id) == 0 && matched());
    CHECK(getRawResponse() && !strcmp(getRawResponse(), combined));
    CHECK(json_object_object_get_ex(getJSONResponse(), "metadata", &field) &&
          json_object_object_get_ex(field, "is_round_trip", &value) &&
          json_object_is_type(value, json_type_boolean) && !json_object_get_boolean(value));

    const struct {
        enum OaRouteDataView view;
        const char *url;
        const char *json;
    } invalid[] = {
        {OA_ROUTE_DATA_PLANNED, planned_url, "[]"},
        {OA_ROUTE_DATA_ACTUAL, actual_url, "{\"trip_time\":\"90\"}"},
        {OA_ROUTE_DATA_ACTUAL, actual_url, "{\"raw_track\":{}}"},
        {OA_ROUTE_DATA_COMBINED, combined_url, "{\"data\":{\"routes\":[]}}"},
        {OA_ROUTE_DATA_COMBINED, combined_url, "{\"metadata\":{\"is_eligible\":1}}"},
        {OA_ROUTE_DATA_COMBINED, combined_url, "{} trailing"}
    };
    for (size_t i = 0; i < sizeof(invalid) / sizeof(invalid[0]); ++i) {
        expect(invalid[i].url, KEY, JSON_ACCEPT, invalid[i].json, strlen(invalid[i].json), 200);
        CHECK(get_oa_route_data_proxy(invalid[i].view, id) == ERR_JSON && matched() && !getJSONResponse());
        CHECK(getRawResponse() && !strcmp(getRawResponse(), invalid[i].json));
    }
    expect(actual_url, KEY, JSON_ACCEPT, "{}", 2, 404);
    CHECK(get_oa_route_data_proxy(OA_ROUTE_DATA_ACTUAL, id) == ERR_CURL_RESP && matched() && !getJSONResponse());
    const struct {
        enum OaRouteDataView view;
        const char *url;
    } views[] = {
        {OA_ROUTE_DATA_PLANNED, planned_url}, {OA_ROUTE_DATA_ACTUAL, actual_url}, {OA_ROUTE_DATA_COMBINED, combined_url}
    };
    for (size_t i = 0; i < sizeof(views) / sizeof(views[0]); ++i) {
        expect(views[i].url, KEY, JSON_ACCEPT, "{}", 2, 200);
        CHECK(get_oa_route_data_proxy(views[i].view, id) == 0 && matched() && !getErrorCode());
        CHECK(json_object_is_type(getJSONResponse(), json_type_object) && !json_object_object_length(getJSONResponse()));
    }

    expect(NULL, NULL, NULL, NULL, 0, 0);
    CHECK(get_oa_route_data_proxy((enum OaRouteDataView)99, id) == ERR_PARAM);
    CHECK(get_oa_route_data_proxy(OA_ROUTE_DATA_PLANNED, NULL) == ERR_PARAM);
    CHECK(get_oa_route_data_proxy(OA_ROUTE_DATA_ACTUAL, "") == ERR_PARAM);
    CHECK(get_oa_route_data_proxy(OA_ROUTE_DATA_COMBINED, ".") == ERR_PARAM);
    CHECK(get_oa_route_data_proxy(OA_ROUTE_DATA_COMBINED, "..") == ERR_PARAM && !transfers);
done:
    return result;
}

static void expect_depot_delete(const char *endpoint, const char *response, long status)
{
    expect(endpoint, KEY, NULL, response, strlen(response), status);
    expected_method = "DELETE";
}

static int check_depot_api(void)
{
    int result = 0;
    const char id[] = "job /&+";
    const char job_url[] = DEPOT_API "jobs/job%20%2F%26%2B";
    const char routes_url[] = DEPOT_API "routes/job%20%2F%26%2B";
    const char jobs[] = "[{\"pk\":\"example-7\"}]";
    const char routes[] = "{\"routes\":[{\"route_id\":\"example-route\"}]}";
    const char docs[] = "{\"swagger\":\"2.0\",\"paths\":{}}";
    json_object *field = NULL;

    expect_depot_read(DEPOT_API "jobs/", KEY, jobs, 200);
    CHECK(list_depot_jobs() == 0 && matched() && getRawResponse() && !strcmp(getRawResponse(), jobs));
    CHECK(json_object_is_type(getJSONResponse(), json_type_array) && json_object_array_length(getJSONResponse()) == 1);
    CHECK(json_object_object_get_ex(json_object_array_get_idx(getJSONResponse(), 0), "pk", &field) &&
          !strcmp(json_object_get_string(field), "example-7"));
    expect_depot_read(job_url, KEY, jobs, 200);
    CHECK(get_depot_job(id, NULL) == 0 && matched() && json_object_is_type(getJSONResponse(), json_type_array));
    expect_depot_read(job_url, KEY "&page=2%20%26%2F%2B", "[]", 200);
    CHECK(get_depot_job(id, "2 &/+") == 0 && matched() &&
          json_object_is_type(getJSONResponse(), json_type_array) && !json_object_array_length(getJSONResponse()));
    expect_depot_read(routes_url, KEY, routes, 200);
    CHECK(get_depot_routes(id) == 0 && matched() && json_object_object_get_ex(getJSONResponse(), "routes", &field));
    CHECK(json_object_is_type(field, json_type_array) && json_object_array_length(field) == 1);
    expect_depot_read(DEPOT_DOCS, NULL, docs, 200);
    CHECK(get_depot_docs() == 0 && matched() && json_object_object_get_ex(getJSONResponse(), "swagger", &field));
    CHECK(json_object_is_type(field, json_type_string) && !strcmp(json_object_get_string(field), "2.0"));

    expect_depot_read(job_url, KEY, "{}", 200);
    CHECK(get_depot_job(id, NULL) == ERR_JSON && matched() && !getJSONResponse());
    expect_depot_read(DEPOT_API "jobs/", KEY, "[1]", 200);
    CHECK(list_depot_jobs() == ERR_JSON && matched() && !getJSONResponse());
    expect_depot_read(routes_url, KEY, "{\"routes\":{}}", 200);
    CHECK(get_depot_routes(id) == ERR_JSON && matched() && !getJSONResponse());
    expect_depot_read(DEPOT_DOCS, NULL, "{\"swagger\":\"2.0\"}", 200);
    CHECK(get_depot_docs() == ERR_JSON && matched() && !getJSONResponse());
    expect_depot_read(DEPOT_API "jobs/", KEY, "{\"error\":true}", 403);
    CHECK(list_depot_jobs() == ERR_CURL_RESP && matched() && !getJSONResponse());
    expect_depot_read(job_url, KEY, "[] trailing", 200);
    CHECK(get_depot_job(id, NULL) == ERR_JSON && matched() && !getJSONResponse());
    expect_depot_read(routes_url, KEY, "{\"routes\":[]}", 200);
    CHECK(get_depot_routes(id) == 0 && matched() && !getErrorCode());
    CHECK(json_object_object_get_ex(getJSONResponse(), "routes", &field) && !json_object_array_length(field));

    expect_depot_delete(job_url, "", 204);
    CHECK(delete_depot_job(id) == 0 && matched() && !getJSONResponse());
    CHECK(getRawResponse() && !*getRawResponse() && !getErrorCode());
    expect_depot_delete(job_url, "", 200);
    CHECK(delete_depot_job(id) == ERR_CURL_RESP && matched() && !getJSONResponse());
    expect_depot_delete(job_url, "{}", 204);
    CHECK(delete_depot_job(id) == ERR_CURL_RESP && matched() && !getJSONResponse());
    expect_depot_delete(job_url, "{\"error\":\"job missing\"}", 404);
    CHECK(delete_depot_job(id) == ERR_CURL_RESP && matched() && !getJSONResponse());
    expect_depot_read(job_url, KEY, jobs, 200);
    CHECK(get_depot_job(id, NULL) == 0 && matched() && !getErrorCode());
    CHECK(json_object_is_type(getJSONResponse(), json_type_array) && json_object_array_length(getJSONResponse()) == 1);

    expect(NULL, NULL, NULL, NULL, 0, 0);
    CHECK(get_depot_job(NULL, NULL) == ERR_PARAM && get_depot_job("..", NULL) == ERR_PARAM);
    CHECK(get_depot_job(id, "") == ERR_PARAM && get_depot_routes("") == ERR_PARAM && get_depot_routes(".") == ERR_PARAM);
    CHECK(delete_depot_job(NULL) == ERR_PARAM && delete_depot_job("") == ERR_PARAM);
    CHECK(delete_depot_job(".") == ERR_PARAM && delete_depot_job("..") == ERR_PARAM);
    CHECK(!transfers);
done:
    return result;
}

static void expect_route_export(const char *encoded_form, const char *bytes, size_t size, long code)
{
    expect("https://wh.route4me.com/modules/api/v5.0/route-export/route%20%2F%3F%2B%26/export",
           KEY, "Accept: */*", bytes, size, code);
    expected_method = "POST";
    expected_body = encoded_form;
    expect_export_form = 1;
}

static int check_route_export(void)
{
    int result = 0;
    size_t length = 88;
    const char route[] = "route /?+&";
    const char csv[] = "stop,name\r\n1,Example\r\n";
    const char binary[] = {'P', 'K', '\0', '\1', (char)0xff, '\0', 'x'};
    const char defaults[] = "all_custom_fields=True&format=csv";
    const char custom[] = "all_custom_fields=False&format=custom+%2F%2B"
                          "&columns=stop+name&columns=id%26%2F%3D&columns=stop+name&columns=";
    const char *const columns[] = {"stop name", "id&/=", "stop name", ""};
    const int off = 0, invalid = 2;
    struct RouteExportOptions options = {.format = "custom /+", .all_custom_fields = &off,
                                         .columns = columns, .column_count = sizeof(columns) / sizeof(columns[0])};

    expect_route_export(defaults, csv, sizeof(csv) - 1, 200);
    CHECK(export_route_v5(route, NULL, &length) == 0 && matched() && length == sizeof(csv) - 1);
    CHECK(getRawResponse() && !memcmp(getRawResponse(), csv, length) && !getJSONResponse());
    expect_route_export(custom, binary, sizeof(binary), 200);
    CHECK(export_route_v5(route, &options, &length) == 0 && matched() && length == sizeof(binary));
    CHECK(getRawResponse() && !memcmp(getRawResponse(), binary, length) && !getJSONResponse());
    struct RouteExportOptions empty = {0};
    expect_route_export(defaults, "", 0, 200);
    CHECK(export_route_v5(route, &empty, &length) == 0 && matched() && !length);
    CHECK(getRawResponse() && !*getRawResponse() && !getJSONResponse());

    expect_route_export(defaults, "{\"code\":406}", sizeof("{\"code\":406}") - 1, 406);
    length = 42;
    CHECK(export_route_v5(route, NULL, &length) == ERR_CURL_RESP && matched() && !length && !getJSONResponse());
    expect_route_export(defaults, csv, sizeof(csv) - 1, 200);
    CHECK(export_route_v5(route, NULL, &length) == 0 && matched() && !getErrorCode());
    CHECK(length == sizeof(csv) - 1 && getRawResponse() && !memcmp(getRawResponse(), csv, length));

    expect(NULL, NULL, NULL, NULL, 0, 0);
    CHECK(export_route_v5(NULL, NULL, &length) == ERR_PARAM && !length);
    CHECK(export_route_v5("..", NULL, &length) == ERR_PARAM);
    CHECK(export_route_v5(route, NULL, NULL) == ERR_PARAM);
    options.all_custom_fields = &invalid;
    CHECK(export_route_v5(route, &options, &length) == ERR_PARAM);
    options = (struct RouteExportOptions){.column_count = 1};
    CHECK(export_route_v5(route, &options, &length) == ERR_PARAM);
    const char *const bad_columns[] = {"valid", NULL};
    options = (struct RouteExportOptions){.columns = bad_columns, .column_count = 2};
    CHECK(export_route_v5(route, &options, &length) == ERR_PARAM && !transfers);
done:
    return result;
}

int main(void)
{
    char key[] = "off&line";
    const char json[] = "{\"data\":[]}";
    const char binary[] = {'P', 'K', '\0', '\2', (char)0xff, '\0'};
    const int off = 0, on = 1, invalid = 2;
    struct OaAnalysisSections sections = {.show_savings = &on, .show_business_summary = &off,
        .show_location_analysis_summary = &on, .show_location_analysis = &off,
        .show_detailed_routes_analysis = &on};
    const char *route = "route/x &";
    const int64_t member = INT64_C(4294967321), end = INT64_C(4294967400);
    size_t length = 99;
    int result = 0;
    char empty_key[] = "";
    init(empty_key, 0);
    expect(NULL, NULL, NULL, NULL, 0, 0);
    CHECK(get_oa_grouped_statistics(OA_STATS_ROUTES, 0, 1) == ERR_PARAM && !transfers);
    CHECK(list_oa_member_devices(NULL) == ERR_PARAM && get_oa_member_device("id") == ERR_PARAM &&
          get_oa_member_device_track("id") == ERR_PARAM && get_oa_member_device_stop("id", 0) == ERR_PARAM && !transfers);
    CHECK(create_oa_directory_user(OA_DIRECTORY_ADMINS, "{}") == ERR_PARAM &&
          update_oa_directory_user(OA_DIRECTORY_VENDORS, "id", "{}") == ERR_PARAM &&
          set_oa_directory_user_active(OA_DIRECTORY_VENDORS, "id", 0) == ERR_PARAM && !transfers);
    CHECK(list_oa_directory_users(OA_DIRECTORY_ADMINS, OA_DIRECTORY_ALL, NULL) == ERR_PARAM &&
          get_oa_directory_user(OA_DIRECTORY_VENDORS, "sample") == ERR_PARAM && !transfers);
    CHECK(list_oa_vehicle_info(2) == ERR_PARAM && !transfers);
    CHECK(export_route_v5("sample", NULL, &length) == ERR_PARAM && !length && !transfers);
    CHECK(list_depot_jobs() == ERR_PARAM && get_depot_job("job", NULL) == ERR_PARAM &&
          get_depot_routes("job") == ERR_PARAM && delete_depot_job("job") == ERR_PARAM && !transfers);
    CHECK(get_oa_report_settings("u") == ERR_PARAM && delete_oa_report_settings("u") == ERR_PARAM &&
          create_oa_report_settings("{\"user_id\":\"u\",\"settings\":{}}") == ERR_PARAM && !transfers);
    CHECK(get_oa_route_data_proxy(OA_ROUTE_DATA_PLANNED, "p") == ERR_PARAM && !transfers);
    CHECK(detect_oa_stops("{}") == ERR_PARAM && !transfers);
    expect_depot_read(DEPOT_DOCS, NULL, "{\"swagger\":\"2.0\",\"paths\":{}}", 200);
    CHECK(get_depot_docs() == 0 && matched());
    cleanUp();
    init(key, 0);
    CHECK(check_route_data_proxy() == 0);
    CHECK(check_directory_reads() == 0);
    CHECK(check_member_devices() == 0);
    CHECK(check_directory_writes() == 0);
    CHECK(check_grouped_statistics() == 0);
    CHECK(check_oa_vehicle_info() == 0);
    CHECK(check_report_settings() == 0);
    CHECK(check_stop_detection() == 0);
    CHECK(check_depot_api() == 0);
    CHECK(check_route_export() == 0);

    expect(OA "monitoring", KEY "&start=0&length=10&ts_from=0&ts_to=4294967400",
           JSON_ACCEPT, json, sizeof(json) - 1, 200);
    CHECK(get_oa_analysis_monitoring(0, 10, 0, end) == 0 && matched() && getJSONResponse());
    expect(OA "report/route%2Fx%20%26", KEY "&show_savings=1&show_business_summary=0"
           "&show_location_analysis_summary=1&show_location_analysis=0&show_detailed_routes_analysis=1",
           JSON_ACCEPT, json, sizeof(json) - 1, 200);
    CHECK(get_oa_analysis_report(route, &sections) == 0 && matched());
    expect(OA "summary", KEY "&member_id=4294967321&from_ts=0&trim_ts=4294967400",
           JSON_ACCEPT, json, sizeof(json) - 1, 200);
    CHECK(get_oa_analysis_member_summary(member, 0, end, NULL) == 0 && matched());
    expect(OA "summary/route%2Fx%20%26", KEY, JSON_ACCEPT, json, sizeof(json) - 1, 200);
    CHECK(get_oa_analysis_original_route_summary(route, NULL) == 0 && matched());
    expect(OA "route/route%2Fx%20%26", KEY, JSON_ACCEPT, json, sizeof(json) - 1, 200);
    CHECK(get_oa_analysis_route_summary(route, NULL) == 0 && matched());

    expect(OA "download/report", KEY "&member_id=4294967321&from_ts=0&trim_ts=4294967400&format=xls",
           XLS_ACCEPT, binary, sizeof(binary), 200);
    CHECK(download_oa_analysis_report(member, 0, end, &length) == 0 && matched());
    CHECK(length == sizeof(binary) && getRawResponse() && !memcmp(getRawResponse(), binary, length));
    CHECK(!getJSONResponse());
    expect(OA "routes_comparison/route%2Fx%20%26/download/report",
           KEY "&analyzed_route_id=route%2Fx%20%26&format=xls", XLS_ACCEPT, binary, sizeof(binary), 200);
    CHECK(download_oa_routes_comparison_report(route, &length) == 0 && matched());
    CHECK(length == sizeof(binary) && !memcmp(getRawResponse(), binary, length));

    expect(OA "route/r", KEY, JSON_ACCEPT, "{} trailing", 11, 200);
    CHECK(get_oa_analysis_route_summary("r", NULL) == ERR_JSON && matched() && !getJSONResponse());
    expect(OA "routes_comparison/r/download/report", KEY "&analyzed_route_id=r&format=xls",
           XLS_ACCEPT, json, sizeof(json) - 1, 403);
    CHECK(download_oa_routes_comparison_report("r", &length) == ERR_CURL_RESP && matched() && length == 0);
    expect(OA "routes_comparison/r/download/report", KEY "&analyzed_route_id=r&format=xls",
           XLS_ACCEPT, "", 0, 200);
    CHECK(download_oa_routes_comparison_report("r", &length) == ERR_CURL_EMPTY && matched() && length == 0);
    expect(OA "report/r", KEY, JSON_ACCEPT, json, sizeof(json) - 1, 404);
    CHECK(get_oa_analysis_report("r", NULL) == ERR_CURL_RESP && matched());
    expect(OA "report/r", KEY, JSON_ACCEPT, json, sizeof(json) - 1, 200);
    CHECK(get_oa_analysis_report("r", NULL) == 0 && matched() && getJSONResponse());

    const char detected[] = "{\"data\":[{\"internal_route_id\":\"route/x &\",\"stops_count\":3}]}";
    const char *range = KEY "&timestamp_from=0&timestamp_to=4294967400";
    json_object *data = NULL, *stops = NULL;
    expect(DETECTED, range, JSON_ACCEPT, json, sizeof(json) - 1, 200);
    CHECK(get_oa_detected_routes(member, 0, end) == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "data", &data) && json_object_array_length(data) == 0);
    expect(DETECTED "/route%2Fx%20%26", range, JSON_ACCEPT, detected, sizeof(detected) - 1, 200);
    CHECK(get_oa_detected_route(member, route, 0, end) == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "data", &data) && json_object_array_length(data) == 1);
    CHECK(json_object_object_get_ex(json_object_array_get_idx(data, 0), "stops_count", &stops));
    CHECK(json_object_get_int(stops) == 3);
    expect(DETECTED, range, JSON_ACCEPT, json, sizeof(json) - 1, 403);
    CHECK(get_oa_detected_routes(member, 0, end) == ERR_CURL_RESP && matched());
    expect(DETECTED "/r", range, JSON_ACCEPT, "{} trailing", 11, 200);
    CHECK(get_oa_detected_route(member, "r", 0, end) == ERR_JSON && matched());

    const char *depot_query = KEY "&algo_id=algo%20%2B%2F%26&member_id=4294967321";
    const char depot_list[] = "{\"data\":[{\"detected_depot_id\":\"d /&\",\"polygon\":[]}]}";
    const char depot_detail[] = "{\"data\":{\"algo_id\":\"algo +/&\",\"source_type\":1},"
                                "\"metadata\":{\"algo_name\":\"Sample\",\"algo_params\":{}}}";
    json_object *depot_id = NULL, *metadata = NULL, *algorithm = NULL;
    expect(DEPOTS, depot_query, JSON_ACCEPT, depot_list, sizeof(depot_list) - 1, 200);
    CHECK(list_oa_depots("algo +/&", member) == 0 && matched());
    CHECK(getRawResponse() && !strcmp(getRawResponse(), depot_list));
    CHECK(json_object_object_get_ex(getJSONResponse(), "data", &data) && json_object_is_type(data, json_type_array));
    CHECK(json_object_array_length(data) == 1);
    CHECK(json_object_object_get_ex(json_object_array_get_idx(data, 0), "detected_depot_id", &depot_id));
    CHECK(!strcmp(json_object_get_string(depot_id), "d /&"));
    expect(DEPOTS "d%20%2F%26", KEY, JSON_ACCEPT, depot_detail, sizeof(depot_detail) - 1, 200);
    CHECK(get_oa_depot("d /&") == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "data", &data) && json_object_is_type(data, json_type_object));
    CHECK(json_object_object_get_ex(data, "algo_id", &algorithm) && !strcmp(json_object_get_string(algorithm), "algo +/&"));
    CHECK(json_object_object_get_ex(getJSONResponse(), "metadata", &metadata));
    CHECK(json_object_object_get_ex(metadata, "algo_name", &algorithm) && !strcmp(json_object_get_string(algorithm), "Sample"));
    expect(DEPOTS "d", KEY, JSON_ACCEPT, depot_detail, sizeof(depot_detail) - 1, 404);
    CHECK(get_oa_depot("d") == ERR_CURL_RESP && matched() && !getJSONResponse());
    expect(DEPOTS, depot_query, JSON_ACCEPT, "[] trailing", 11, 200);
    CHECK(list_oa_depots("algo +/&", member) == ERR_JSON && matched() && !getJSONResponse());
    expect(DEPOTS, depot_query, JSON_ACCEPT, json, sizeof(json) - 1, 200);
    CHECK(list_oa_depots("algo +/&", member) == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "data", &data) && json_object_array_length(data) == 0);

    expect(NULL, NULL, NULL, NULL, 0, 0);
    sections.show_savings = &invalid;
    CHECK(get_oa_analysis_report("r", &sections) == ERR_PARAM);
    CHECK(get_oa_analysis_original_route_summary("..", NULL) == ERR_PARAM);
    CHECK(get_oa_analysis_route_summary(NULL, NULL) == ERR_PARAM);
    CHECK(download_oa_analysis_report(member, 0, end, NULL) == ERR_PARAM);
    CHECK(download_oa_routes_comparison_report("", &length) == ERR_PARAM);
    CHECK(get_oa_analysis_monitoring(-1, 10, 0, end) == ERR_PARAM);
    CHECK(get_oa_analysis_monitoring(0, 0, 0, end) == ERR_PARAM);
    CHECK(get_oa_analysis_member_summary(0, 0, end, NULL) == ERR_PARAM);
    CHECK(download_oa_analysis_report(member, end, 0, &length) == ERR_PARAM && length == 0);
    CHECK(get_oa_detected_routes(0, 0, end) == ERR_PARAM);
    CHECK(get_oa_detected_routes(member, end, 0) == ERR_PARAM);
    CHECK(get_oa_detected_route(member, "..", 0, end) == ERR_PARAM);
    CHECK(get_oa_detected_route(member, NULL, 0, end) == ERR_PARAM);
    CHECK(list_oa_depots(NULL, member) == ERR_PARAM && list_oa_depots("", member) == ERR_PARAM);
    CHECK(list_oa_depots("algo", 0) == ERR_PARAM && list_oa_depots("algo", -1) == ERR_PARAM);
    CHECK(get_oa_depot(NULL) == ERR_PARAM && get_oa_depot("") == ERR_PARAM);
    CHECK(get_oa_depot(".") == ERR_PARAM && get_oa_depot("..") == ERR_PARAM);
    CHECK(transfers == 0);

done:
    cleanUp();
    return result;
}
