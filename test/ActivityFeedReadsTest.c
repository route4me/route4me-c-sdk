#define _POSIX_C_SOURCE 200809L
#include <curl/curl.h>
#include <stdlib.h>
#include <route4me.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define ACCOUNT_FEED "https://wh.route4me.com/modules/api/v5.0/activity/feed"

static const char *url, *endpoint, *response;
static const char *const *fields;
static size_t field_count;
static int transfers, mismatch;
static long http_status;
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
        case CURLOPT_HTTPHEADER: if (va_arg(args, struct curl_slist *)) mismatch = 1; break;
        case CURLOPT_POSTFIELDS:
        case CURLOPT_MIMEPOST: mismatch = 1; break;
        default: break;
    }
    va_end(args);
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
        if (i == field_count || (seen & (1u << i)) || (!strcmp(endpoint, ACCOUNT_FEED) && i != count))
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
    http_status = 200;
    writer = NULL;
    writer_data = NULL;
    url = NULL;
}

#define CHECK(test) do { if (!(test)) { \
    fprintf(stderr, "Activity-feed check failed at line %d: %s\n", __LINE__, #test); \
    result = 1; goto done; \
} } while (0)
#define COUNT(array) (sizeof(array) / sizeof((array)[0]))

int __real_main(int argc, char **argv);

int __wrap_main(void)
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

    const char account_url[] = ACCOUNT_FEED;
    const char *account_page[] = {key, "offset=0", "limit=40"};
    const char *after[] = {key, "offset=4294967317", "limit=0"};
    const char detailed[] = "{\"results\":[{\"activity_id\":\"one\",\"member_id\":9007199254740993,"
                            "\"member\":{\"future\":[null,true]},\"route_destination_id\":null}],\"total\":4294967317}";
    expect(account_url, account_page, COUNT(account_page), detailed);
    CHECK(get_account_activities_v5(0, 40) == 0 && transfers == 1 && !mismatch);
    CHECK(getRawResponse() && !strcmp(getRawResponse(), detailed));
    CHECK(json_object_object_get_ex(getJSONResponse(), "results", &results) && json_object_array_length(results) == 1);
    json_object *row = json_object_array_get_idx(results, 0), *value = NULL;
    CHECK(json_object_object_get_ex(row, "member_id", &value) && json_object_get_int64(value) == INT64_C(9007199254740993));
    CHECK(json_object_object_get_ex(getJSONResponse(), "total", &value) && json_object_get_int64(value) == INT64_C(4294967317));
    expect(account_url, after, COUNT(after), "{\"results\":[],\"total\":0}");
    CHECK(get_account_activities_v5(INT64_C(4294967317), 0) == 0 && transfers == 1 && !mismatch);
    expect(account_url, account_page, COUNT(account_page), "{\"results\":null,\"total\":null}");
    CHECK(get_account_activities_v5(0, 40) == 0 && transfers == 1 && !mismatch);
    expect(account_url, account_page, COUNT(account_page), "{\"errors\":[\"unavailable\"]}");
    CHECK(get_account_activities_v5(0, 40) == ERR_API && transfers == 1 && !mismatch && getJSONResponse());
    expect(account_url, account_page, COUNT(account_page), "{\"message\":\"denied\"}");
    http_status = 403;
    CHECK(get_account_activities_v5(0, 40) == ERR_CURL_RESP && transfers == 1 && !mismatch && !getJSONResponse() &&
          !strcmp(getRawResponse(), response));
    const char *invalid_pages[] = {"[", "[]", "{\"results\":[false]}", "{\"total\":{}}"};
    for (size_t i = 0; i < COUNT(invalid_pages); ++i) {
        expect(account_url, account_page, COUNT(account_page), invalid_pages[i]);
        CHECK(get_account_activities_v5(0, 40) == ERR_JSON && transfers == 1 && !mismatch && !getJSONResponse());
    }
    expect(account_url, account_page, COUNT(account_page), detailed);
    CHECK(get_account_activities_v5(0, 40) == 0 && !getErrorCode() && transfers == 1 && !mismatch);

    expect("https://oa.route4me.com/api/v1/feed/all", range, COUNT(range), oa);
    CHECK(get_oa_activity_feed(INT64_C(4294967296), INT64_C(4294967320)) == 0 && transfers == 1 && !mismatch);
    CHECK(json_object_object_get_ex(getJSONResponse(), "data", &results));
    expect("https://oa.route4me.com/api/v1/feed/event/a%2Fb%20%26%3F", single, COUNT(single), oa);
    CHECK(get_oa_activity_feed_event("a/b &?") == 0 && transfers == 1 && !mismatch);

    expect(NULL, NULL, 0, NULL);
    CHECK(get_account_activities_v5(-1, 0) == ERR_PARAM && get_account_activities_v5(0, -1) == ERR_PARAM);
    CHECK(get_activity_feed(-1, 0) == ERR_PARAM && get_activity_feed(5, -1) == ERR_PARAM);
    CHECK(get_activity_feed_by_type(NULL, 1, 0) == ERR_PARAM && get_activity_feed_by_type("", 1, 0) == ERR_PARAM);
    CHECK(get_activity_feed_by_route(NULL, "type", 1, 0) == ERR_PARAM);
    CHECK(get_activity_feed_by_route("route", "", 1, 0) == ERR_PARAM);
    CHECK(get_oa_activity_feed_event(NULL) == ERR_PARAM && get_oa_activity_feed_event("") == ERR_PARAM);
    CHECK(get_oa_activity_feed_event(".") == ERR_PARAM && get_oa_activity_feed_event("..") == ERR_PARAM);
    CHECK(transfers == 0 && !mismatch);
    cleanUp();
    char no_key[] = "";
    init(no_key, 0);
    CHECK(get_account_activities_v5(0, 0) == ERR_PARAM && !transfers);
    cleanUp();
    if (setenv("ROUTE4ME_API_KEY", dummy_key, 1) != 0)
        return 1;
    char *default_cli[] = {"ActivityFeedReads", "account-v5", NULL};
    expect(account_url, account_page, COUNT(account_page), detailed);
    if (__real_main(2, default_cli) || transfers != 1 || mismatch)
        return 1;
    char *page_cli[] = {"ActivityFeedReads", "account-v5", "4294967317", "0", NULL};
    expect(account_url, after, COUNT(after), "{\"results\":[]}");
    if (__real_main(4, page_cli) || transfers != 1 || mismatch)
        return 1;
    page_cli[2] = "-1";
    expect(NULL, NULL, 0, NULL);
    return __real_main(4, page_cli) == EXIT_FAILURE && !transfers ? 0 : 1;

done:
    cleanUp();
    return result;
}
