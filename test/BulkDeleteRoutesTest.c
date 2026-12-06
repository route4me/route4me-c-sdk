#include <curl/curl.h>
#include <route4me.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#define V4 "https://api.route4me.com/api.v4/route.php?route_id="
#define V5 "https://wh.route4me.com/modules/api/v5.0/routes/delete?route_id="
#define KEY "&api_key=off%26line"
#define IDS "A%2FB%2CB%20%26%2B%2CA%2FB"
#define DELETE_DESTINATIONS "https://api.route4me.com/actions/route/delete_route_destination.php?format=json" KEY

static const char *expected_url, *reply, *url, *method, *body;
static struct curl_slist *headers;
static curl_write_callback writer;
static void *writer_data;
static int v5, transfers, mismatch;
static const char *expected_ids;
static curl_mime *attached_form, *created_form;
static curl_mimepart *created_part;
static struct curl_slist *owned_headers;
static int parts, names, values, form_releases, header_releases;
static long status, post;

static void expect(const char *endpoint, int use_v5, const char *response)
{
    expected_url = endpoint;
    v5 = use_v5;
    reply = response;
    url = method = body = NULL;
    expected_ids = NULL;
    status = 200;
    post = 0;
    transfers = mismatch = 0;
    parts = names = values = form_releases = header_releases = 0;
}

static void expect_destinations(const char *ids, long code, const char *response)
{
    expect(DELETE_DESTINATIONS, 0, response);
    expected_ids = ids;
    status = code;
}

curl_mimepart *__real_curl_mime_addpart(curl_mime *);
CURLcode __real_curl_mime_name(curl_mimepart *, const char *);
CURLcode __real_curl_mime_data(curl_mimepart *, const char *, size_t);
void __real_curl_mime_free(curl_mime *);
void __real_curl_slist_free_all(struct curl_slist *);

curl_mimepart *__wrap_curl_mime_addpart(curl_mime *form)
{
    ++parts;
    created_form = form;
    created_part = __real_curl_mime_addpart(form);
    return created_part;
}

CURLcode __wrap_curl_mime_name(curl_mimepart *part, const char *name)
{
    ++names;
    if (part != created_part || !name || strcmp(name, "route_destination_ids"))
        mismatch = 1;
    return __real_curl_mime_name(part, name);
}

CURLcode __wrap_curl_mime_data(curl_mimepart *part, const char *data, size_t size)
{
    ++values;
    size_t bytes = size == CURL_ZERO_TERMINATED && data ? strlen(data) : size;
    if (part != created_part || !expected_ids || !data || bytes != strlen(expected_ids) ||
        memcmp(data, expected_ids, bytes))
        mismatch = 1;
    return __real_curl_mime_data(part, data, size);
}

void __wrap_curl_mime_free(curl_mime *form)
{
    if (form) {
        if (form != created_form || attached_form)
            mismatch = 1;
        ++form_releases;
        created_form = NULL;
        created_part = NULL;
    }
    __real_curl_mime_free(form);
}

void __wrap_curl_slist_free_all(struct curl_slist *list)
{
    if (list && expected_ids) {
        if (list != owned_headers || headers)
            mismatch = 1;
        ++header_releases;
        owned_headers = NULL;
    }
    __real_curl_slist_free_all(list);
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
        case CURLOPT_HTTPHEADER:
            headers = va_arg(args, struct curl_slist *);
            if (expected_ids && headers)
                owned_headers = headers;
            break;
        case CURLOPT_MIMEPOST: attached_form = va_arg(args, curl_mime *); break;
        case CURLOPT_WRITEFUNCTION: writer = va_arg(args, curl_write_callback); break;
        case CURLOPT_WRITEDATA: writer_data = va_arg(args, void *); break;
        case CURLOPT_POST: post = va_arg(args, long); break;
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
    *va_arg(args, long *) = status;
    va_end(args);
    return CURLE_OK;
}

CURLcode __wrap_curl_easy_perform(CURL *handle)
{
    (void)handle;
    ++transfers;
    if (!expected_url || !url || strcmp(expected_url, url))
        mismatch = 1;
    if (expected_ids) {
        if (!post || method || body || !headers || strcmp(headers->data, "Accept: application/json") ||
            headers->next || !attached_form || attached_form != created_form ||
            parts != 1 || names != 1 || values != 1)
            mismatch = 1;
    } else if (!method || strcmp(method, "DELETE") || post || attached_form) {
        mismatch = 1;
    }
    if (v5) {
        struct curl_slist *type = headers ? headers->next : NULL;
        struct curl_slist *accept = type ? type->next : NULL;
        if (!headers || strcmp(headers->data, "Authorization: Bearer off&line") ||
            !type || strcmp(type->data, "Content-Type: application/json") ||
            !accept || strcmp(accept->data, "Accept: application/json") || accept->next ||
            !body || strcmp(body, "{}"))
            mismatch = 1;
    } else if (!expected_ids && (headers || body)) {
        mismatch = 1;
    }
    if (!writer || !reply || (*reply && writer((char *)reply, 1, strlen(reply), writer_data) != strlen(reply)))
        mismatch = 1;
    return CURLE_OK;
}

static int transfer_matched(void)
{
    return !mismatch && transfers == 1 && !headers && !attached_form &&
           (!expected_ids || (form_releases == 1 && header_releases == 1));
}

static int matched(void)
{
    return transfer_matched() && getRawResponse() && !strcmp(getRawResponse(), reply);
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

    expect_destinations("A/B,B &+,A/B", 200, "{\"errors\":null,\"count\":3}");
    CHECK(delete_route_destinations_v4(ids, 3) == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "count", &field) && json_object_get_int(field) == 3);
    expect_destinations("A/B", 201, "[\"queued\"]");
    CHECK(delete_route_destinations_v4(ids, 1) == 0 && matched() &&
          json_object_is_type(getJSONResponse(), json_type_array));
    expect_destinations("A/B", 202, "false");
    CHECK(delete_route_destinations_v4(ids, 1) == 0 && matched() &&
          json_object_is_type(getJSONResponse(), json_type_boolean));
    expect_destinations("A/B", 200, "{\"errors\":[]}");
    CHECK(delete_route_destinations_v4(ids, 1) == ERR_API && matched() && getErrorCode() == ERR_API);
    expect_destinations("A/B", 200, "{} trailing");
    CHECK(delete_route_destinations_v4(ids, 1) == ERR_JSON && matched() && !getJSONResponse());
    expect_destinations("A/B", 203, "{}");
    CHECK(delete_route_destinations_v4(ids, 1) == ERR_CURL_RESP && transfer_matched() &&
          !getRawResponse() && !getJSONResponse());
    expect_destinations("A/B", 403, "{\"errors\":[\"denied\"]}");
    CHECK(delete_route_destinations_v4(ids, 1) == ERR_CURL_RESP && transfer_matched() &&
          !getRawResponse() && !getJSONResponse());
    expect_destinations("A/B", 204, "");
    CHECK(delete_route_destinations_v4(ids, 1) == 0 && matched() && !getJSONResponse() && !getErrorCode());
    expect(V4 "A%2FB" KEY, 0, single_reply);
    CHECK(delete_routes_v4(ids, 1) == 0 && matched());

    expect(NULL, 0, NULL);
    const char *bad[] = {"valid", NULL};
    CHECK(delete_routes_v4(NULL, 1) == ERR_PARAM && delete_routes_v5(ids, 0) == ERR_PARAM);
    CHECK(delete_route_destinations_v4(NULL, 1) == ERR_PARAM && delete_route_destinations_v4(ids, 0) == ERR_PARAM);
    const char *const invalid[] = {NULL, "", " \t", "one,two"};
    for (size_t i = 0; i < sizeof(invalid) / sizeof(invalid[0]); ++i) {
        bad[1] = invalid[i];
        CHECK(delete_routes_v4(bad, 2) == ERR_PARAM && delete_routes_v5(bad, 2) == ERR_PARAM);
        CHECK(delete_route_destinations_v4(bad, 2) == ERR_PARAM);
    }
    CHECK(transfers == 0);
    cleanUp();
    init("", 0);
    CHECK(delete_route_destinations_v4(ids, 1) == ERR_PARAM && !transfers);
done:
    cleanUp();
    return result;
}
