#include <curl/curl.h>
#include <route4me.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

/* delete_route_schedule_items() stays covered while it is deprecated. */
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"

#define BASE "https://wh.route4me.com/modules/api/v5.0/recurring-routes"
#define CALENDAR "https://api.route4me.com/api/schedule_calendar_data.php"
#define ROUTE_BREAKS "https://wh.route4me.com/modules/api/v5.0/route-breaks"

static const char *endpoint, *method, *payload, *reply;
static const char *url, *verb, *body;
static const char *const *fields;
static size_t count;
static struct curl_slist *headers;
static curl_write_callback writer;
static void *writer_data;
static int calls, failed, expect_accept, forbid_accept;
static int expect_bearer, compare_json;
static long http_status;

CURLcode __wrap_curl_easy_setopt(CURL *handle, CURLoption option, ...)
{
    (void)handle;
    va_list args;
    va_start(args, option);
    switch (option) {
        case CURLOPT_URL: url = va_arg(args, char *); break;
        case CURLOPT_CUSTOMREQUEST: verb = va_arg(args, char *); break;
        case CURLOPT_POST: if (va_arg(args, long)) verb = "POST"; break;
        case CURLOPT_POSTFIELDS: body = va_arg(args, const char *); break;
        case CURLOPT_HTTPHEADER: headers = va_arg(args, struct curl_slist *); break;
        case CURLOPT_MIMEPOST: failed = 1; break;
        case CURLOPT_FOLLOWLOCATION: if (va_arg(args, long) && expect_bearer) failed = 1; break;
        case CURLOPT_WRITEFUNCTION: writer = va_arg(args, curl_write_callback); break;
        case CURLOPT_WRITEDATA: writer_data = va_arg(args, void *); break;
        default: break;
    }
    va_end(args);
    return CURLE_OK;
}

static int url_matches(void)
{
    if (!count)
        return url && !strcmp(endpoint, url);
    const char *p = url ? strchr(url, '?') : NULL;
    if (!p || strlen(endpoint) != (size_t)(p - url) || strncmp(url, endpoint, (size_t)(p - url)))
        return 0;
    unsigned seen = 0;
    while (*p) {
        ++p;
        size_t len = strcspn(p, "&");
        size_t i = 0;
        while (i < count && (len != strlen(fields[i]) || strncmp(p, fields[i], len)))
            ++i;
        if (i == count || (seen & (1u << i)))
            return 0;
        seen |= 1u << i;
        p += len;
    }
    return seen == (1u << count) - 1;
}

CURLcode __wrap_curl_easy_getinfo(CURL *handle, CURLINFO info, ...)
{
    (void)handle;
    va_list args;
    va_start(args, info);
    switch (info) {
        case CURLINFO_RESPONSE_CODE: *va_arg(args, long *) = http_status; break;
        case CURLINFO_REDIRECT_URL:
            *va_arg(args, char **) = http_status == 303 && calls == 1 ? "https://example.invalid/redirect" : NULL;
            break;
        default: va_end(args); return CURLE_UNKNOWN_OPTION;
    }
    va_end(args);
    return CURLE_OK;
}

static int payload_matches(void)
{
    if (!body)
        return 0;
    if (!compare_json)
        return !strcmp(body, payload);
    json_object *actual = json_tokener_parse(body);
    json_object *expected = json_tokener_parse(payload);
    int equal = actual && expected && json_object_equal(actual, expected);
    json_object_put(actual);
    json_object_put(expected);
    return equal;
}

CURLcode __wrap_curl_easy_perform(CURL *handle)
{
    (void)handle;
    ++calls;
    if (!endpoint || !writer || !url_matches() || !verb || strcmp(verb, method)) {
        failed = 1;
        return CURLE_OK;
    }
    struct curl_slist *accept = headers;
    if (expect_bearer) {
        if (!accept || strcmp(accept->data, "Authorization: Bearer demo&key"))
            failed = 1;
        accept = accept ? accept->next : NULL;
    }
    if (payload) {
        if (!payload_matches() || !accept || strcmp(accept->data, "Content-Type: application/json"))
            failed = 1;
        accept = accept ? accept->next : NULL;
    } else if (body)
        failed = 1;
    if (expect_accept && (!accept || !accept->data || strcmp(accept->data, "Accept: application/json") || accept->next))
        failed = 1;
    if (forbid_accept && accept)
        failed = 1;
    size_t bytes = strlen(reply);
    if (writer((char *)reply, 1, bytes, writer_data) != bytes) failed = 1;
    return CURLE_OK;
}

static void expect(const char *path, const char *http_method, const char *const *query,
                   size_t query_count, const char *json, const char *response)
{
    endpoint = path;
    method = http_method;
    fields = query;
    count = query_count;
    payload = json;
    reply = response;
    url = body = NULL;
    verb = "GET";
    calls = failed = expect_accept = forbid_accept = 0;
    expect_bearer = compare_json = 0;
    http_status = 200;
    writer = NULL;
    writer_data = NULL;
}

static void expect_write(const char *path, const char *http_method, const char *const *query,
                         size_t query_count, const char *json, const char *response)
{
    expect(path, http_method, query, query_count, json, response);
    expect_accept = 1;
}

static int matched(void)
{
    return !failed && calls == 1 && !headers && getJSONResponse() && getRawResponse() &&
           !strcmp(getRawResponse(), reply);
}

#define CHECK(test) do { if (!(test)) { \
    fprintf(stderr, "Schedule check failed at line %d: %s\n", __LINE__, #test); \
    result = 1; goto done; \
} } while (0)
#define COUNT(a) (sizeof(a) / sizeof((a)[0]))

static void expect_breaks(enum RouteBreakAuth auth, const char *json, const char *response, long status)
{
    static const char *const key_query[] = {"api_key=demo%26key"};
    int bearer = auth == ROUTE_BREAK_BEARER;
    expect_write(ROUTE_BREAKS, "POST", bearer ? NULL : key_query, bearer ? 0 : 1, json, response);
    expect_bearer = bearer;
    http_status = status;
}

static int check_route_breaks(enum RouteBreakAuth auth)
{
    int result = 0;
    const char raw[] = "{ \"breaks\" : [{\"type\":\"approximate_time_of_day\",\"duration\":15,\"params\":[8,30]},"
                       "{\"type\":\"certain_number_of_locations\",\"duration\":5,\"params\":[2]}],"
                       " \"route_id\":[\"west/1\",\"east & 2\"], \"replace_existing_breaks\":false,\"extra\":true }\n";
    const char empty[] = "{\"route_id\":[],\"breaks\":[],\"replace_existing_breaks\":false}";
    const char success[] = "{\"status\":true,\"accepted\":2}";
    const char *const ids[] = {"west/1", "east \"dock\""};
    const struct {
        enum RouteBreakRule rule;
        const char *type;
    } rules[] = {
        {ROUTE_BREAK_AFTER_ELAPSED_TIME, "certain_number_of_total_elapsed_time"},
        {ROUTE_BREAK_AFTER_LOCATIONS, "certain_number_of_locations"},
        {ROUTE_BREAK_AFTER_SERVICE_TIME, "certain_number_of_service_time"},
        {ROUTE_BREAK_AFTER_TRAVEL_TIME, "certain_number_of_travel_time"}
    };
    json_object *field = NULL;

    expect_breaks(auth, raw, success, 200);
    CHECK(create_route_breaks_v5(auth, raw) == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "accepted", &field) && json_object_get_int(field) == 2);
    expect_breaks(auth, empty, "{}", 200);
    CHECK(create_route_breaks_v5(auth, empty) == 0 && matched());

    for (size_t i = 0; i < COUNT(rules); ++i) {
        char generated[320];
        int replace = (int)(i % 2);
        int size = snprintf(generated, sizeof(generated),
                            "{\"route_id\":[\"west/1\",\"east \\\"dock\\\"\"],"
                            "\"breaks\":[{\"type\":\"%s\",\"duration\":15,\"params\":[7,7]}],"
                            "\"replace_existing_breaks\":%s}", rules[i].type, replace ? "true" : "false");
        CHECK(size > 0 && (size_t)size < sizeof(generated));
        expect_breaks(auth, generated, "{\"status\":false}", 200);
        compare_json = 1;
        CHECK(insert_route_break_v5(auth, rules[i].rule, 15, 7, replace, ids, COUNT(ids)) == 0 && matched());
        CHECK(json_object_object_get_ex(getJSONResponse(), "status", &field) &&
              json_object_is_type(field, json_type_boolean) && !json_object_get_boolean(field));
    }
    const char no_ids[] = "{\"route_id\":[],\"breaks\":[{\"type\":\"certain_number_of_locations\","
                          "\"duration\":0,\"params\":[]}],\"replace_existing_breaks\":false}";
    expect_breaks(auth, no_ids, success, 200);
    compare_json = 1;
    CHECK(insert_route_break_v5(auth, ROUTE_BREAK_AFTER_LOCATIONS, 0, 0, 0, NULL, 0) == 0 && matched());

    expect_breaks(auth, raw, "{\"status\":false,\"code\":406}", 406);
    CHECK(create_route_breaks_v5(auth, raw) == ERR_CURL_RESP && calls == 1 && !failed && !headers && !getJSONResponse());
    expect_breaks(auth, raw, success, 201);
    CHECK(create_route_breaks_v5(auth, raw) == ERR_CURL_RESP && calls == 1 && !failed && !headers && !getJSONResponse());
    const char *const malformed[] = {"", "[]", "{\"status\":1}", "{} trailing"};
    for (size_t i = 0; i < COUNT(malformed); ++i) {
        expect_breaks(auth, raw, malformed[i], 200);
        CHECK(create_route_breaks_v5(auth, raw) == ERR_JSON && calls == 1 && !failed && !headers && !getJSONResponse());
    }
    expect_breaks(auth, raw, success, 200);
    CHECK(create_route_breaks_v5(auth, raw) == 0 && matched() && !getErrorCode());

    const char *const invalid[] = {
        "{}", "{\"route_id\":[1],\"breaks\":[],\"replace_existing_breaks\":false}",
        "{\"route_id\":[],\"breaks\":[],\"replace_existing_breaks\":0}",
        "{\"route_id\":[],\"breaks\":[{\"type\":\"unlisted\",\"duration\":1,\"params\":[]}],\"replace_existing_breaks\":true}",
        "{\"route_id\":[],\"breaks\":[{\"type\":\"certain_number_of_locations\",\"duration\":\"1\",\"params\":[]}],\"replace_existing_breaks\":true}",
        "{\"route_id\":[],\"breaks\":[{\"type\":\"certain_number_of_locations\",\"duration\":1,\"params\":[\"7\"]}],\"replace_existing_breaks\":true}"
    };
    expect(NULL, NULL, NULL, 0, NULL, NULL);
    for (size_t i = 0; i < COUNT(invalid); ++i)
        CHECK(create_route_breaks_v5(auth, invalid[i]) == ERR_PARAM);
    CHECK(create_route_breaks_v5((enum RouteBreakAuth)99, raw) == ERR_PARAM);
    CHECK(insert_route_break_v5(auth, (enum RouteBreakRule)99, 15, 7, 1, ids, COUNT(ids)) == ERR_PARAM);
    CHECK(insert_route_break_v5(auth, ROUTE_BREAK_AFTER_LOCATIONS, 15, 7, 2, ids, COUNT(ids)) == ERR_PARAM);
    CHECK(insert_route_break_v5(auth, ROUTE_BREAK_AFTER_LOCATIONS, 15, 7, 0, NULL, 1) == ERR_PARAM && !calls);
done:
    return result;
}

static void expect_bearer_schedule(const char *path, const char *method_name, const char *json,
                                   const char *response, long code)
{
    expect_write(path, method_name, NULL, 0, json, response);
    expect_bearer = 1;
    http_status = code;
}

static int check_schedule_copies_and_replacement(void)
{
    int result = 0;
    const char *const key[] = {"api_key=demo%26key"};
    const char copies_path[] = BASE "/scheduled-routes/get-copies";
    const char replace_path[] = BASE "/route-schedules/replace/r%20%2F%2B%3F";
    const char route_id[] = "r /+?";
    const char php_copies[] = "{ \"route_id\":\"r /+?\", \"schedule_uid\":\"weekday\", \"route_date\":\"2027-01-07\" }\n";
    const char net_copies[] = "{ \"route_id\":\"r /+?\", \"schedule_id\":\"weekday\", \"route_date\":\"2027-01-07\" }\n";
    const char replacement[] = "{ \"schedule_uid\":\"weekday\", \"member_id\":4294967300, \"schedule_blacklist\":[],"
                               " \"schedule\":[{\"enabled\":false}], \"timezone\":\"UTC\" }\n";
    const char copies[] = "{\"parent_route_id\":\"r /+?\",\"scheduled_routes\":[{\"schedule_uid\":\"weekday\","
                          "\"child_route_id\":\"copy-2\",\"route_date\":\"2027-01-07\"}]}";
    const char wrapped[] = "{\"data\":[{\"route_id\":\"r /+?\",\"schedule_uid\":\"weekday\"}]}";
    const char direct[] = "{\"route_id\":\"r /+?\",\"schedule_uid\":\"weekday\"}";
    json_object *field = NULL, *value = NULL;

    expect(copies_path, "POST", key, COUNT(key), php_copies, copies);
    forbid_accept = 1;
    CHECK(get_scheduled_route_copies(php_copies) == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "parent_route_id", &field) && !strcmp(json_object_get_string(field), route_id));
    expect_write(replace_path, "PUT", key, COUNT(key), replacement, wrapped);
    CHECK(replace_route_schedule(route_id, replacement) == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "data", &field) && json_object_array_length(field) == 1);

    expect_bearer_schedule(copies_path, "POST", net_copies, copies, 200);
    CHECK(get_scheduled_route_copies_bearer_v5(net_copies) == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "scheduled_routes", &field) &&
          json_object_is_type(field, json_type_array) && json_object_array_length(field) == 1);
    CHECK(json_object_object_get_ex(json_object_array_get_idx(field, 0), "child_route_id", &value) &&
          !strcmp(json_object_get_string(value), "copy-2"));
    expect_bearer_schedule(replace_path, "PUT", replacement, wrapped, 200);
    CHECK(replace_route_schedule_bearer_v5(route_id, replacement) == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "data", &field) &&
          json_object_object_get_ex(json_object_array_get_idx(field, 0), "schedule_uid", &value) &&
          !strcmp(json_object_get_string(value), "weekday"));
    expect_bearer_schedule(replace_path, "PUT", replacement, direct, 200);
    CHECK(replace_route_schedule_bearer_v5(route_id, replacement) == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "route_id", &field) && !strcmp(json_object_get_string(field), route_id));
    expect_bearer_schedule(copies_path, "POST", "{}", "{}", 200);
    CHECK(get_scheduled_route_copies_bearer_v5("{}") == 0 && matched());

    expect_bearer_schedule(replace_path, "PUT", replacement, "{}", 303);
    CHECK(replace_route_schedule_bearer_v5(route_id, replacement) == ERR_CURL_RESP &&
          calls == 1 && !failed && !headers && !getJSONResponse());
    expect_bearer_schedule(copies_path, "POST", net_copies, copies, 201);
    CHECK(get_scheduled_route_copies_bearer_v5(net_copies) == ERR_CURL_RESP && calls == 1 && !failed && !headers && !getJSONResponse());
    expect_bearer_schedule(copies_path, "POST", net_copies, "{\"scheduled_routes\":{}}", 200);
    CHECK(get_scheduled_route_copies_bearer_v5(net_copies) == ERR_JSON && calls == 1 && !failed && !headers && !getJSONResponse());
    CHECK(getRawResponse() && !strcmp(getRawResponse(), reply));
    expect_bearer_schedule(replace_path, "PUT", replacement, "{\"data\":{}}", 200);
    CHECK(replace_route_schedule_bearer_v5(route_id, replacement) == ERR_JSON && calls == 1 && !failed && !headers && !getJSONResponse());
    expect_bearer_schedule(copies_path, "POST", net_copies, "{} trailing", 200);
    CHECK(get_scheduled_route_copies_bearer_v5(net_copies) == ERR_JSON && calls == 1 && !failed && !headers && !getJSONResponse());
    expect_bearer_schedule(copies_path, "POST", net_copies, copies, 200);
    CHECK(get_scheduled_route_copies_bearer_v5(net_copies) == 0 && matched() && !getErrorCode());

    expect(NULL, NULL, NULL, 0, NULL, NULL);
    CHECK(get_scheduled_route_copies_bearer_v5(NULL) == ERR_PARAM && get_scheduled_route_copies_bearer_v5("[]") == ERR_PARAM);
    CHECK(get_scheduled_route_copies_bearer_v5("{\"schedule_id\":7}") == ERR_PARAM);
    CHECK(replace_route_schedule_bearer_v5("..", replacement) == ERR_PARAM &&
          replace_route_schedule_bearer_v5(route_id, "{} trailing") == ERR_PARAM && !calls);
done:
    return result;
}

int main(void)
{
    const char key_field[] = "api_key=demo%26key";
    const char *key_only[] = {key_field};
    const char *full[] = {key_field, "date_from_string=2026-11-01", "date_to_string=2026-11-30",
                          "timezone_offset_minutes=-240", "orders=true", "ab=false", "routes_count=true",
                          "member_id=101"};
    const char *basic[] = {key_field, "timezone_offset_minutes=0", "orders=false", "ab=true", "routes_count=false"};
    const char calendar_reply[] = "{\"address_book\":[],\"orders\":[],\"routes_count\":{}}";
    const char status[] = "{\"status\":true}";
    const char schedule[] = "{ \"name\": \"Weekdays\", \"timezone\": \"America/New_York\" }\n";
    const char route_schedule[] = "{ \"schedule_uid\": \"weekday\", \"member_id\": 101 }";
    const char route[] = "north/3 &";
    const char uid[] = "weekday?2";
    char key[] = "demo&key";
    struct ScheduleCalendarQuery q = {
        .date_from_string = "2026-11-01", .date_to_string = "2026-11-30", .member_id = "101",
        .timezone_offset_minutes = -240, .orders = 1, .ab = 0, .routes_count = 1
    };
    int result = 0;
    char empty_key[] = "";
    const char empty_breaks[] = "{\"route_id\":[],\"breaks\":[],\"replace_existing_breaks\":false}";
    init(empty_key, 0);
    expect(NULL, NULL, NULL, 0, NULL, NULL);
    CHECK(create_route_breaks_v5(ROUTE_BREAK_QUERY_KEY, empty_breaks) == ERR_PARAM);
    CHECK(create_route_breaks_v5(ROUTE_BREAK_BEARER, empty_breaks) == ERR_PARAM && !calls);
    CHECK(get_scheduled_route_copies_bearer_v5("{}") == ERR_PARAM &&
          replace_route_schedule_bearer_v5("route", "{}") == ERR_PARAM && !calls);
    cleanUp();
    init(key, 0);
    CHECK(check_route_breaks(ROUTE_BREAK_QUERY_KEY) == 0);
    CHECK(check_route_breaks(ROUTE_BREAK_BEARER) == 0);
    CHECK(check_schedule_copies_and_replacement() == 0);
    expect(CALENDAR, "GET", full, COUNT(full), NULL, calendar_reply);
    CHECK(get_schedule_calendar(&q) == 0 && matched());
    q.member_id = NULL;
    q.date_from_string = q.date_to_string = NULL;
    q.timezone_offset_minutes = 0;
    q.orders = q.routes_count = 0;
    q.ab = 1;
    expect(CALENDAR, "GET", basic, COUNT(basic), NULL, calendar_reply);
    CHECK(get_schedule_calendar(&q) == 0 && matched());

    const char assignment[] = "{ \"route_id\":\"north/3 &\", \"schedule_uid\":\"weekday?2\" }\n";
    const char master[] = "{ \"route_id\":\"r7\", \"route_name\":\"North\", \"name\":\"Weekdays\","
        " \"schedule\":\"RRULE:FREQ=DAILY\", \"timezone\":\"UTC\" }\n";
    const char schedules[] = "{\"data\":[{\"schedule_uid\":\"weekday?2\"}]}";
    const char assigned[] = "{\"data\":[{\"route_id\":\"north/3 &\",\"schedule_uid\":\"weekday?2\"}]}";
    json_object *write_result = NULL;
    expect_write(BASE "/schedules", "POST", key_only, 1, schedule, schedules);
    CHECK(create_schedule(schedule) == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "data", &write_result) && json_object_array_length(write_result) == 1);
    expect_write(BASE "/route-schedules", "POST", key_only, 1, assignment, assigned);
    CHECK(create_route_schedule(assignment) == 0 && matched());
    expect_write(BASE "/master-routes", "POST", key_only, 1, master, "{\"status\":false,\"data\":{}}");
    CHECK(create_master_route(master) == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "status", &write_result) &&
          json_object_is_type(write_result, json_type_boolean) && !json_object_get_boolean(write_result));
    expect_write(BASE "/route-schedules/replace/north%2F3%20%26", "PUT", key_only, 1, route_schedule, assigned);
    CHECK(replace_route_schedule(route, route_schedule) == 0 && matched());
    const char *keep_routes[] = {key_field, "with_routes=false"}, *remove_routes[] = {key_field, "with_routes=true"};
    expect_write(BASE "/schedules/weekday%3F2", "DELETE", keep_routes, COUNT(keep_routes), NULL, schedules);
    CHECK(delete_schedule(uid, 0) == 0 && matched());
    expect_write(BASE "/schedules/weekday%3F2", "DELETE", remove_routes, COUNT(remove_routes), NULL, schedules);
    CHECK(delete_schedule(uid, 1) == 0 && matched());
    expect_write(BASE "/schedules/weekday%3F2", "DELETE", keep_routes, COUNT(keep_routes), NULL, "{} trailing");
    CHECK(delete_schedule(uid, 0) == ERR_JSON && calls == 1 && !failed && !headers && !getJSONResponse() &&
          getRawResponse() && !strcmp(getRawResponse(), "{} trailing"));
    expect(NULL, NULL, NULL, 0, NULL, NULL);
    const char *invalid_write_ids[] = {NULL, "", ".", ".."};
    for (size_t i = 0; i < COUNT(invalid_write_ids); ++i) {
        CHECK(delete_schedule(invalid_write_ids[i], 0) == ERR_PARAM);
        CHECK(replace_route_schedule(invalid_write_ids[i], route_schedule) == ERR_PARAM);
    }
    CHECK(create_schedule(NULL) == ERR_PARAM && create_schedule("") == ERR_PARAM);
    CHECK(create_route_schedule(NULL) == ERR_PARAM && create_route_schedule("") == ERR_PARAM);
    CHECK(create_master_route(NULL) == ERR_PARAM && create_master_route("") == ERR_PARAM);
    CHECK(replace_route_schedule(route, NULL) == ERR_PARAM && replace_route_schedule(route, "") == ERR_PARAM);
    CHECK(delete_schedule(uid, -1) == ERR_PARAM && delete_schedule(uid, 2) == ERR_PARAM);
    CHECK(calls == 0 && !failed);

    expect(BASE "/schedules/weekday%3F2", "PUT", key_only, 1, schedule, "{\"data\":{}}");
    CHECK(update_schedule(uid, schedule) == 0 && matched());
    expect(BASE "/route-schedules", "GET", key_only, 1, NULL, "{\"data\":[]}");
    CHECK(get_route_schedules() == 0 && matched());
    expect(BASE "/route-schedules/north%2F3%20%26", "PUT", key_only, 1, route_schedule, "{\"data\":{}}");
    CHECK(update_route_schedule(route, route_schedule) == 0 && matched());
    expect(BASE "/route-schedules/north%2F3%20%26", "DELETE", key_only, 1, NULL, status);
    CHECK(delete_route_schedule(route) == 0 && matched());
    /* The deprecated name must send the delete_route_schedule() request. */
    expect(BASE "/route-schedules/north%2F3%20%26", "DELETE", key_only, 1, NULL, status);
    CHECK(delete_route_schedule_items(route) == 0 && matched());

    const uint32_t page = 2, per_page = 5, zero = 0;
    const char *default_page[] = {key_field, "with_pagination=true"};
    const char *page_args[] = {key_field, "with_pagination=true", "page=2", "per_page=5"};
    const char *range[] = {key_field, "start=2026-11-01", "end=2026-11-30"};
    const char copies[] = "{ \"route_id\":\"north/3 &\", \"schedule_id\":\"weekday?2\", \"route_date\":\"2026-11-02\" }\n";
    const char results[] = "{\"data\":[]}";
    expect(BASE "/schedules", "GET", key_only, 1, NULL, results);
    CHECK(list_schedules() == 0 && matched());
    expect(BASE "/schedules/pagination", "GET", default_page, COUNT(default_page), NULL, results);
    CHECK(list_schedules_page(NULL, NULL) == 0 && matched());
    expect(BASE "/schedules/pagination", "GET", page_args, COUNT(page_args), NULL, results);
    CHECK(list_schedules_page(&page, &per_page) == 0 && matched());
    expect(BASE "/schedules/weekday%3F2", "GET", key_only, 1, NULL, "{\"data\":{\"name\":\"Weekdays\"}}");
    CHECK(get_schedule(uid) == 0 && matched());
    expect(BASE "/route-schedules/north%2F3%20%26", "GET", key_only, 1, NULL, "{\"data\":{}}");
    CHECK(get_route_schedule(route) == 0 && matched());
    expect(BASE "/route-schedules/north%2F3%20%26/preview", "GET", range, COUNT(range), NULL, results);
    CHECK(get_route_schedule_preview(route, "2026-11-01", "2026-11-30") == 0 && matched());
    expect(BASE "/scheduled-routes/is-copy/north%2F3%20%26", "GET", key_only, 1, NULL, "{\"is_copy\":true}");
    CHECK(is_scheduled_route_copy(route) == 0 && matched());
    expect(BASE "/scheduled-routes/get-copies", "POST", key_only, 1, copies, "{} trailing");
    CHECK(get_scheduled_route_copies(copies) == ERR_JSON && calls == 1 && !failed && !headers && !getJSONResponse());
    expect(BASE "/scheduled-routes/get-copies", "POST", key_only, 1, copies, results);
    CHECK(get_scheduled_route_copies(copies) == 0 && matched());
    json_object *data = NULL;
    CHECK(json_object_object_get_ex(getJSONResponse(), "data", &data) && json_object_is_type(data, json_type_array));

    expect(NULL, NULL, NULL, 0, NULL, NULL);
    CHECK(list_schedules_page(&zero, NULL) == ERR_PARAM && list_schedules_page(NULL, &zero) == ERR_PARAM);
    CHECK(get_route_schedule_preview(route, NULL, "2026-11-30") == ERR_PARAM);
    CHECK(get_route_schedule_preview(route, "2026-11-01", "") == ERR_PARAM && get_scheduled_route_copies("") == ERR_PARAM);
    CHECK(get_schedule_calendar(NULL) == ERR_PARAM);
    q.orders = -1;
    CHECK(get_schedule_calendar(&q) == ERR_PARAM);
    q.orders = 1; q.ab = 2;
    CHECK(get_schedule_calendar(&q) == ERR_PARAM);
    q.ab = 0; q.routes_count = 2;
    CHECK(get_schedule_calendar(&q) == ERR_PARAM);
    q.routes_count = 0; q.date_to_string = "";
    CHECK(get_schedule_calendar(&q) == ERR_PARAM);
    q.date_to_string = "2026-11-30"; q.date_from_string = "";
    CHECK(get_schedule_calendar(&q) == ERR_PARAM);
    const char *invalid[] = {NULL, "", ".", ".."};
    for (size_t i = 0; i < COUNT(invalid); ++i) {
        CHECK(get_schedule(invalid[i]) == ERR_PARAM && get_route_schedule(invalid[i]) == ERR_PARAM);
        CHECK(is_scheduled_route_copy(invalid[i]) == ERR_PARAM);
        CHECK(get_route_schedule_preview(invalid[i], "2026-11-01", "2026-11-30") == ERR_PARAM);
        CHECK(update_schedule(invalid[i], schedule) == ERR_PARAM);
        CHECK(update_route_schedule(invalid[i], route_schedule) == ERR_PARAM);
        CHECK(delete_route_schedule(invalid[i]) == ERR_PARAM);
        CHECK(delete_route_schedule_items(invalid[i]) == ERR_PARAM);
    }
    CHECK(update_schedule(uid, NULL) == ERR_PARAM && update_route_schedule(route, "") == ERR_PARAM);
    CHECK(calls == 0 && !failed);
done:
    cleanUp();
    return result;
}
