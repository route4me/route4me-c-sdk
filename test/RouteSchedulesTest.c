#include <curl/curl.h>
#include <route4me.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#define BASE "https://wh.route4me.com/modules/api/v5.0/recurring-routes"
#define CALENDAR "https://api.route4me.com/api/schedule_calendar_data.php"

static const char *endpoint, *method, *payload, *reply;
static const char *url, *verb, *body;
static const char *const *fields;
static size_t count;
static struct curl_slist *headers;
static curl_write_callback writer;
static void *writer_data;
static int calls, failed, expect_accept;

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
        case CURLOPT_WRITEFUNCTION: writer = va_arg(args, curl_write_callback); break;
        case CURLOPT_WRITEDATA: writer_data = va_arg(args, void *); break;
        default: break;
    }
    va_end(args);
    return CURLE_OK;
}

static int url_matches(void)
{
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

CURLcode __wrap_curl_easy_perform(CURL *handle)
{
    (void)handle;
    ++calls;
    if (!endpoint || !writer || !url_matches() || !verb || strcmp(verb, method)) {
        failed = 1;
        return CURLE_OK;
    }
    struct curl_slist *accept = headers;
    if (payload) {
        if (!body || strcmp(body, payload) || !headers ||
            strcmp(headers->data, "Content-Type: application/json"))
            failed = 1;
        accept = headers ? headers->next : NULL;
    } else if (body)
        failed = 1;
    if (expect_accept && (!accept || !accept->data || strcmp(accept->data, "Accept: application/json") || accept->next))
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
    calls = failed = expect_accept = 0;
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
    init(key, 0);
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
    expect(BASE "/route-schedules/north%2F3%20%26/items", "DELETE", key_only, 1, NULL, status);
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
