#include <curl/curl.h>
#include <route4me.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#define V4 "https://api.route4me.com/api.v4/route.php?route_id="
#define V5 "https://wh.route4me.com/modules/api/v5.0/routes/delete?route_id="
#define KEY "&api_key=off%26line"
#define IDS "A%2FB%2CB%20%26%2B%2CA%2FB"

static const char *expected_url, *reply, *url, *method, *body;
static struct curl_slist *headers;
static curl_write_callback writer;
static void *writer_data;
static int v5, transfers, mismatch;

static void expect(const char *endpoint, int use_v5, const char *response)
{
    expected_url = endpoint;
    v5 = use_v5;
    reply = response;
    url = method = body = NULL;
    transfers = mismatch = 0;
}

CURLcode __wrap_curl_easy_setopt(CURL *handle, CURLoption option, ...)
{
    (void)handle;
    va_list args;
    va_start(args, option);
    switch (option) {
        case CURLOPT_URL: url = va_arg(args, const char *); break;
        case CURLOPT_CUSTOMREQUEST: method = va_arg(args, const char *); break;
        case CURLOPT_POSTFIELDS: body = va_arg(args, const char *); break;
        case CURLOPT_HTTPHEADER: headers = va_arg(args, struct curl_slist *); break;
        case CURLOPT_WRITEFUNCTION: writer = va_arg(args, curl_write_callback); break;
        case CURLOPT_WRITEDATA: writer_data = va_arg(args, void *); break;
        case CURLOPT_POST: if (va_arg(args, long)) mismatch = 1; break;
        default: break;
    }
    va_end(args);
    return CURLE_OK;
}

CURLcode __wrap_curl_easy_perform(CURL *handle)
{
    (void)handle;
    ++transfers;
    if (!expected_url || !url || strcmp(expected_url, url) || !method || strcmp(method, "DELETE"))
        mismatch = 1;
    if (v5) {
        struct curl_slist *type = headers ? headers->next : NULL;
        struct curl_slist *accept = type ? type->next : NULL;
        if (!headers || strcmp(headers->data, "Authorization: Bearer off&line") ||
            !type || strcmp(type->data, "Content-Type: application/json") ||
            !accept || strcmp(accept->data, "Accept: application/json") || accept->next ||
            !body || strcmp(body, "{}"))
            mismatch = 1;
    } else if (headers || body) {
        mismatch = 1;
    }
    if (!writer || !reply || writer((char *)reply, 1, strlen(reply), writer_data) != strlen(reply))
        mismatch = 1;
    return CURLE_OK;
}

static int matched(void)
{
    return !mismatch && transfers == 1 && !headers &&
           getRawResponse() && !strcmp(getRawResponse(), reply);
}

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr, "Bulk route deletion check failed at line %d: %s\n", __LINE__, #condition); \
    result = 1; goto done; \
} } while (0)

int main(void)
{
    int result = 0;
    char key[] = "off&line";
    const char *const ids[] = {"A/B", "B &+", "A/B"};
    const char async_reply[] = "{\"deleted\":true,\"async\":true,\"route_ids\":[\"A/B\",\"B &+\"]}";
    const char single_reply[] = "{\"deleted\":true,\"route_id\":\"A/B\"}";
    json_object *field;
    init(key, 0);

    expect(V4 IDS KEY, 0, async_reply);
    CHECK(delete_routes_v4(ids, 3) == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "route_ids", &field) &&
          json_object_is_type(field, json_type_array) && json_object_array_length(field) == 2);
    expect(V5 IDS, 1, async_reply);
    CHECK(delete_routes_v5(ids, 3) == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "async", &field) && json_object_get_boolean(field));
    expect(V4 "A%2FB" KEY, 0, single_reply);
    CHECK(delete_routes_v4(ids, 1) == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "route_id", &field) &&
          !strcmp(json_object_get_string(field), ids[0]));
    expect(V5 "A%2FB", 1, "{} trailing");
    CHECK(delete_routes_v5(ids, 1) == ERR_JSON && matched() && !getJSONResponse());

    expect(NULL, 0, NULL);
    const char *bad[] = {"valid", NULL};
    CHECK(delete_routes_v4(NULL, 1) == ERR_PARAM && delete_routes_v5(ids, 0) == ERR_PARAM);
    const char *const invalid[] = {NULL, "", " \t", "one,two"};
    for (size_t i = 0; i < sizeof(invalid) / sizeof(invalid[0]); ++i) {
        bad[1] = invalid[i];
        CHECK(delete_routes_v4(bad, 2) == ERR_PARAM && delete_routes_v5(bad, 2) == ERR_PARAM);
    }
    CHECK(transfers == 0);
done:
    cleanUp();
    return result;
}
