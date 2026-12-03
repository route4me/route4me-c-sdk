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
static int calls, failed;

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
    if (payload) {
        if (!body || strcmp(body, payload) || !headers ||
            strcmp(headers->data, "Content-Type: application/json"))
            failed = 1;
    } else if (body)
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
    calls = failed = 0;
    writer = NULL;
    writer_data = NULL;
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

    expect(NULL, NULL, NULL, 0, NULL, NULL);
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
