#include <curl/curl.h>
#include <route4me.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#define ENDPOINT "https://api.route4me.com/api/track/view_user_locations.php"
#define ASSET "https://api.route4me.com/api/asset/find_route.php"
#define LEGACY "https://www.route4me.com/api.v4/status.php"
#define KEY "api_key=off%26line"
#define QUERY "query=A%26B%20%23%2F"
#define HISTORY "https://api.route4me.com/api.v4/route.php?device_tracking_history=1&route_id=r%2F7%20%26%23&" KEY

static const char *url, *expected_url, *alternate_url, *reply;
static curl_write_callback writer;
static void *writer_data;
static int mismatch, transfers;

static void expect(const char *first, const char *alternate, const char *response)
{
    expected_url = first;
    alternate_url = alternate;
    reply = response;
    url = NULL;
    writer = NULL;
    writer_data = NULL;
    mismatch = transfers = 0;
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
        case CURLOPT_POST: if (va_arg(args, long)) mismatch = 1; break;
        case CURLOPT_CUSTOMREQUEST: {
            const char *method = va_arg(args, const char *);
            if (method && strcmp(method, "GET")) mismatch = 1;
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
    ++transfers;
    if (!expected_url || !url || !writer || !reply ||
        (strcmp(url, expected_url) && (!alternate_url || strcmp(url, alternate_url)))) {
        mismatch = 1;
        return CURLE_OK;
    }
    size_t length = strlen(reply);
    if (writer((char *)reply, 1, length, writer_data) != length)
        mismatch = 1;
    return CURLE_OK;
}

static int matched(void)
{
    return transfers == 1 && !mismatch && getRawResponse() && !strcmp(getRawResponse(), reply);
}

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr, "User locations check failed at line %d: %s\n", __LINE__, #condition); \
    result = 1; goto done; \
} } while (0)

int main(void)
{
    char key[] = "off&line";
    const char locations[] = "[{\"member_id\":17}]";
    int result = 0;
    char legacy_key[] = "offline";
    init(legacy_key, 0);
    expect(LEGACY "?api_key=offline&tracking=sample-id", NULL, "{\"status\":true}");
    CHECK(asset_tracking("sample-id") == 0 && matched());
    cleanUp();

    init(key, 0);

    expect(ENDPOINT "?" KEY "&" QUERY, ENDPOINT "?" QUERY "&" KEY, locations);
    CHECK(search_user_locations("A&B #/") == 0 && matched());
    json_object *items = getJSONResponse(), *member_id = NULL;
    CHECK(json_object_is_type(items, json_type_array) && json_object_array_length(items) == 1);
    CHECK(json_object_object_get_ex(json_object_array_get_idx(items, 0), "member_id", &member_id));
    CHECK(json_object_is_type(member_id, json_type_int) && json_object_get_int(member_id) == 17);

    expect(ENDPOINT "?" KEY, NULL, "[]");
    CHECK(get_user_locations() == 0 && matched());
    CHECK(json_object_is_type(getJSONResponse(), json_type_array) && json_object_array_length(getJSONResponse()) == 0);

    expect(ASSET "?" QUERY "&" KEY, ASSET "?" KEY "&" QUERY, "{\"route_id\":\"r7\"}");
    CHECK(find_asset_route("A&B #/") == 0 && matched());
    json_object *route_id = NULL;
    CHECK(json_object_object_get_ex(getJSONResponse(), "route_id", &route_id));
    CHECK(json_object_is_type(route_id, json_type_string) && !strcmp(json_object_get_string(route_id), "r7"));

    const char route[] = "{\"route_id\":\"r/7 &#\",\"tracking_history\":["
                         "{\"ts\":\"2020-01-01 00:00:00\"},{\"ts\":\"2020-01-01 00:01:00\"}]}";
    expect(HISTORY, NULL, route);
    CHECK(get_route_tracking_history("r/7 &#") == 0 && matched());
    json_object *history = NULL;
    CHECK(json_object_object_get_ex(getJSONResponse(), "route_id", &route_id));
    CHECK(json_object_is_type(route_id, json_type_string) && !strcmp(json_object_get_string(route_id), "r/7 &#"));
    CHECK(json_object_object_get_ex(getJSONResponse(), "tracking_history", &history));
    CHECK(json_object_is_type(history, json_type_array) && json_object_array_length(history) == 2);
    expect(HISTORY, NULL, "{} trailing");
    CHECK(get_route_tracking_history("r/7 &#") == ERR_JSON && matched() && !getJSONResponse());

    expect(ENDPOINT "?" KEY, NULL, "[] trailing");
    CHECK(get_user_locations() == ERR_JSON && matched() && !getJSONResponse());

    expect(NULL, NULL, NULL);
    CHECK(search_user_locations(NULL) == ERR_PARAM && search_user_locations("") == ERR_PARAM);
    CHECK(find_asset_route(NULL) == ERR_PARAM && find_asset_route("") == ERR_PARAM);
    CHECK(get_route_tracking_history(NULL) == ERR_PARAM && get_route_tracking_history("") == ERR_PARAM);
    CHECK(transfers == 0);
done:
    cleanUp();
    return result;
}
