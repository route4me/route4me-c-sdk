#define _POSIX_C_SOURCE 200809L
#include <curl/curl.h>
#include <route4me.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define API "https://api.route4me.com/api/track/get_device_location.php?route_id=route%2F7&api_key=off%26line"
#define WWW "https://www.route4me.com/api/track/get_device_location.php?api_key=offline&route_id=route7"
#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr, "Device history check failed at line %d: %s\n", __LINE__, #condition); \
    result = 1; goto done; \
} } while (0)

static const char *expected_url, *url, *reply;
static curl_write_callback writer;
static void *writer_data;
static struct curl_slist *headers;
static int expect_accept, calls, mismatch;
static long status;

static void expect(const char *endpoint, int accept_json, long code, const char *response)
{
    expected_url = endpoint;
    expect_accept = accept_json;
    status = code;
    reply = response;
    url = NULL;
    writer = NULL;
    writer_data = NULL;
    calls = mismatch = 0;
}

CURLcode __wrap_curl_easy_setopt(CURL *handle, CURLoption option, ...)
{
    (void)handle;
    va_list args;
    va_start(args, option);
    switch (option) {
        case CURLOPT_URL: url = va_arg(args, const char *); break;
        case CURLOPT_WRITEFUNCTION: writer = va_arg(args, curl_write_callback); break;
        case CURLOPT_WRITEDATA: writer_data = va_arg(args, void *); break;
        case CURLOPT_HTTPHEADER: headers = va_arg(args, struct curl_slist *); break;
        case CURLOPT_POST: if (va_arg(args, long)) mismatch = 1; break;
        case CURLOPT_CUSTOMREQUEST: {
            const char *method = va_arg(args, const char *);
            if (method && strcmp(method, "GET"))
                mismatch = 1;
            break;
        }
        case CURLOPT_MIMEPOST:
        case CURLOPT_POSTFIELDS: mismatch = 1; break;
        default: break;
    }
    va_end(args);
    return CURLE_OK;
}

CURLcode __wrap_curl_easy_perform(CURL *handle)
{
    (void)handle;
    ++calls;
    if (!expected_url || !url || strcmp(expected_url, url) || !writer || !reply ||
        (expect_accept ? !headers || strcmp(headers->data, "Accept: application/json") || headers->next : headers != NULL)) {
        mismatch = 1;
        return CURLE_OK;
    }
    size_t length = strlen(reply);
    if (length && writer((char *)reply, 1, length, writer_data) != length)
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
    *va_arg(args, long *) = status;
    va_end(args);
    return CURLE_OK;
}

static int matched(void)
{
    return calls == 1 && !mismatch && !headers;
}

int __real_main(int argc, char **argv);

int __wrap_main(void)
{
    char api_key[] = "off&line", legacy_key[] = "offline", empty_key[] = "";
    const char *route = "route/7";
    int64_t start = 0, end = INT64_C(4294967317);
    const char full_page[] = "{\"data\":[{\"lat\":40,\"lng\":-75,\"extra\":0}],\"mmd\":{\"count\":1}}";
    const char empty_page[] = "{ \"data\": [], \"mmd\": {} }";
    const char named[] = API "&time_period=all_time&format=json";
    const char custom[] = API "&time_period=custom&format=json&start_date=0&end_date=4294967317";
    const char from[] = API "&time_period=custom&format=json&start_date=0";
    const char last[] = WWW "&format=json&last_position=1&time_period=custom&start_date=0&end_date=17";
    int result = 0, initialized = 1;
    init(api_key, 0);
    expect(named, 0, 200, full_page);
    CHECK(get_device_location_history_v4(route, "all_time", NULL, NULL, DEVICE_HISTORY_FULL_RESPONSE) == 0 && matched());
    CHECK(getRawResponse() && !strcmp(getRawResponse(), full_page) && json_object_object_get_ex(getJSONResponse(), "mmd", NULL));
    expect(custom, 0, 200, empty_page);
    CHECK(get_device_location_history_v4(route, "custom", &start, &end, DEVICE_HISTORY_FULL_RESPONSE) == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "data", NULL));
    expect(from, 0, 200, full_page);
    CHECK(get_device_location_history_v4(route, "custom", &start, NULL, DEVICE_HISTORY_FULL_RESPONSE) == 0 && matched());
    expect(API "&time_period=custom&format=json&end_date=4294967317", 0, 200, full_page);
    CHECK(get_device_location_history_v4(route, "custom", NULL, &end, DEVICE_HISTORY_FULL_RESPONSE) == 0 && matched());
    expect(custom, 1, 200, full_page);
    CHECK(get_device_location_history_v4(route, "custom", &start, &end, DEVICE_HISTORY_NONEMPTY_DATA) == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "mmd", NULL));
    expect(named, 1, 200, empty_page);
    CHECK(get_device_location_history_v4(route, "all_time", NULL, NULL, DEVICE_HISTORY_NONEMPTY_DATA) == 0 && matched());
    CHECK(!getJSONResponse() && getRawResponse() && !strcmp(getRawResponse(), empty_page));
    expect(named, 1, 200, "{\"data\":{}}");
    CHECK(get_device_location_history_v4(route, "all_time", NULL, NULL, DEVICE_HISTORY_NONEMPTY_DATA) == ERR_JSON && matched());
    CHECK(!getJSONResponse());
    expect(named, 0, 403, "{\"error\":\"denied\"}");
    CHECK(get_device_location_history_v4(route, "all_time", NULL, NULL, DEVICE_HISTORY_FULL_RESPONSE) == ERR_CURL_RESP && matched());
    CHECK(!getJSONResponse() && !strcmp(getRawResponse(), reply));
    expect(named, 1, 200, "not JSON");
    CHECK(get_device_location_history_v4(route, "all_time", NULL, NULL, DEVICE_HISTORY_NONEMPTY_DATA) == ERR_JSON && matched());
    expect(named, 1, 200, full_page);
    CHECK(get_device_location_history_v4(route, "all_time", NULL, NULL, DEVICE_HISTORY_NONEMPTY_DATA) == 0 && matched() && !getErrorCode());
    expect(NULL, 0, 0, NULL);
    CHECK(get_device_location_history_v4(NULL, "today", NULL, NULL, DEVICE_HISTORY_FULL_RESPONSE) == ERR_PARAM);
    CHECK(get_device_location_history_v4(route, "custom", NULL, NULL, DEVICE_HISTORY_FULL_RESPONSE) == ERR_PARAM);
    CHECK(get_device_location_history_v4(route, "today", &start, NULL, DEVICE_HISTORY_FULL_RESPONSE) == ERR_PARAM);
    CHECK(get_device_location_history_v4(route, "custom", &end, &start, DEVICE_HISTORY_FULL_RESPONSE) == ERR_PARAM);
    CHECK(get_device_location_history_v4(route, "today", NULL, NULL, (enum DeviceLocationHistoryResult)99) == ERR_PARAM && !calls);
    cleanUp();
    init(empty_key, 0);
    CHECK(get_device_location_history_v4(route, "today", NULL, NULL, DEVICE_HISTORY_FULL_RESPONSE) == ERR_PARAM && !calls);
    cleanUp();
    init(legacy_key, 0);
    expect(last, 0, 200, empty_page);
    CHECK(get_device_location("route7", 0, 17, "custom", 1, "json") == 0 && matched() && getJSONResponse());
    expect(WWW "&format=csv&last_position=0&time_period=custom&start_date=0&end_date=17", 0, 200, "time,lat,lng\n");
    CHECK(get_device_location("route7", 0, 17, "custom", 0, "csv") == ERR_JSON && matched());
    CHECK(getRawResponse() && !strcmp(getRawResponse(), reply));
    expect(last, 0, 200, "{ }");
    CHECK(get_device_location("route7", 0, 17, "custom", 1, "json") == 0 && matched() && !getErrorCode());
    cleanUp();
    initialized = 0;

    CHECK(!setenv("ROUTE4ME_API_KEY", api_key, 1));
    char *named_argv[] = {"DeviceLocationHistory", "history", "route/7", "all_time", NULL};
    expect(named, 0, 200, full_page);
    CHECK(__real_main(4, named_argv) == EXIT_SUCCESS && matched());
    char *range_argv[] = {"DeviceLocationHistory", "nonempty", "route/7", "custom", "0", "4294967317", NULL};
    expect(custom, 1, 200, empty_page);
    CHECK(__real_main(6, range_argv) == EXIT_SUCCESS && matched());
    char *from_argv[] = {"DeviceLocationHistory", "history", "route/7", "custom", "0", NULL};
    expect(from, 0, 200, full_page);
    CHECK(__real_main(5, from_argv) == EXIT_SUCCESS && matched());

    CHECK(!setenv("ROUTE4ME_API_KEY", legacy_key, 1));
    char *format_argv[] = {"DeviceLocationHistory", "formatted", "route7", "custom", "0", "17", "1", "json", NULL};
    expect(last, 0, 200, full_page);
    CHECK(__real_main(8, format_argv) == EXIT_SUCCESS && matched());
    expect(NULL, 0, 0, NULL);
    format_argv[6] = "2";
    CHECK(__real_main(8, format_argv) == EXIT_FAILURE && !calls);
    from_argv[4] = "bad";
    CHECK(__real_main(5, from_argv) == EXIT_FAILURE && !calls);
done:
    if (initialized)
        cleanUp();
    return result;
}
