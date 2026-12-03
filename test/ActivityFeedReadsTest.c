#include <curl/curl.h>
#include <route4me.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static const char *url, *endpoint, *response;
static const char *const *fields;
static size_t field_count;
static int transfers, mismatch;
static curl_write_callback writer;
static void *writer_data;

CURLcode __wrap_curl_easy_setopt(CURL *handle, CURLoption option, ...)
{
    (void)handle;
    va_list args;
    va_start(args, option);
    switch (option) {
        case CURLOPT_URL: url = va_arg(args, char *); break;
        case CURLOPT_WRITEFUNCTION: writer = va_arg(args, curl_write_callback); break;
        case CURLOPT_WRITEDATA: writer_data = va_arg(args, void *); break;
        case CURLOPT_POST:
            if (va_arg(args, long)) mismatch = 1;
            break;
        case CURLOPT_CUSTOMREQUEST: {
            const char *method = va_arg(args, char *);
            if (method && strcmp(method, "GET") != 0) mismatch = 1;
            break;
        }
        case CURLOPT_POSTFIELDS:
        case CURLOPT_MIMEPOST: mismatch = 1; break;
        default: break;
    }
    va_end(args);
    return CURLE_OK;
}

/* Each expected query field must appear once; extra fields could change the operation. */
static int correct_url(void)
{
    const char *query = url ? strchr(url, '?') : NULL;
    if (!query || (size_t)(query - url) != strlen(endpoint) ||
        strncmp(url, endpoint, strlen(endpoint)))
        return 0;
    size_t count = 0;
    unsigned seen = 0;
    while (*query) {
        ++query;
        size_t length = strcspn(query, "&");
        size_t i = 0;
        while (i < field_count &&
               (length != strlen(fields[i]) || strncmp(query, fields[i], length)))
            ++i;
        if (i == field_count || (seen & (1u << i)))
            return 0;
        seen |= 1u << i;
        ++count;
        query += length;
    }
    return count == field_count;
}

CURLcode __wrap_curl_easy_perform(CURL *handle)
{
    (void)handle;
    ++transfers;
    if (!endpoint || !correct_url() || !writer) {
        mismatch = 1;
        return CURLE_OK;
    }
    size_t length = strlen(response);
    if (writer((char *)response, 1, length, writer_data) != length)
        mismatch = 1;
    return CURLE_OK;
}

static void expect(const char *path, const char *const *query, size_t count, const char *json)
{
    endpoint = path;
    fields = query;
    field_count = count;
    response = json;
    transfers = mismatch = 0;
    writer = NULL;
    writer_data = NULL;
    url = NULL;
}

#define CHECK(test) do { if (!(test)) { \
    fprintf(stderr, "Activity-feed check failed at line %d: %s\n", __LINE__, #test); \
    result = 1; goto done; \
} } while (0)
#define COUNT(array) (sizeof(array) / sizeof((array)[0]))

int main(void)
{
    const char v4[] = "https://api.route4me.com/api.v4/activity_feed.php";
    const char key[] = "api_key=offline%26key";
    const char *all[] = {key, "limit=15", "offset=0"};
    const char *typed[] = {key, "limit=5", "offset=3", "activity_type=route-owner-changed"};
    const char *routed[] = {key, "limit=8", "offset=1", "route_id=route%2F7%26x",
                             "activity_type=event%20%26%20type"};
    const char *range[] = {key, "from_ts=4294967296", "trim_ts=4294967320"};
    const char *single[] = {key};
    const char feed[] = "{\"results\":[{\"activity_type\":\"route-owner-changed\"}],\"total\":1}";
    const char oa[] = "{\"metadata\":{},\"data\":[]}";
    char dummy_key[] = "offline&key";
    int result = 0;
    init(dummy_key, 0);

    expect(v4, all, COUNT(all), feed);
    CHECK(get_activity_feed(15, 0) == 0 && transfers == 1 && !mismatch);
    CHECK(getRawResponse() && strcmp(getRawResponse(), feed) == 0);
    json_object *results;
    CHECK(json_object_object_get_ex(getJSONResponse(), "results", &results));
    CHECK(json_object_is_type(results, json_type_array) && json_object_array_length(results) == 1);

    expect(v4, typed, COUNT(typed), feed);
    CHECK(get_activity_feed_by_type("route-owner-changed", 5, 3) == 0 && transfers == 1 && !mismatch);
    expect(v4, routed, COUNT(routed), feed);
    CHECK(get_activity_feed_by_route("route/7&x", "event & type", 8, 1) == 0 && transfers == 1 && !mismatch);

    expect("https://oa.route4me.com/api/v1/feed/all", range, COUNT(range), oa);
    CHECK(get_oa_activity_feed(INT64_C(4294967296), INT64_C(4294967320)) == 0 && transfers == 1 && !mismatch);
    CHECK(json_object_object_get_ex(getJSONResponse(), "data", &results));
    expect("https://oa.route4me.com/api/v1/feed/event/a%2Fb%20%26%3F", single, COUNT(single), oa);
    CHECK(get_oa_activity_feed_event("a/b &?") == 0 && transfers == 1 && !mismatch);

    expect(NULL, NULL, 0, NULL);
    CHECK(get_activity_feed(-1, 0) == ERR_PARAM && get_activity_feed(5, -1) == ERR_PARAM);
    CHECK(get_activity_feed_by_type(NULL, 1, 0) == ERR_PARAM && get_activity_feed_by_type("", 1, 0) == ERR_PARAM);
    CHECK(get_activity_feed_by_route(NULL, "type", 1, 0) == ERR_PARAM);
    CHECK(get_activity_feed_by_route("route", "", 1, 0) == ERR_PARAM);
    CHECK(get_oa_activity_feed_event(NULL) == ERR_PARAM && get_oa_activity_feed_event("") == ERR_PARAM);
    CHECK(get_oa_activity_feed_event(".") == ERR_PARAM && get_oa_activity_feed_event("..") == ERR_PARAM);
    CHECK(transfers == 0 && !mismatch);

done:
    cleanUp();
    return result;
}
