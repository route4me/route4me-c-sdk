#include <curl/curl.h>
#include <route4me.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

static const char device[] = "unit \"7\"\\A";
static const char *url, *body, *reply, *format;
static curl_write_callback writer;
static void *writer_data;
static struct curl_slist *headers, *owned;
static long status;
static int transfers, mismatch, releases, post, status_reads, fail_status_read;

static void expect(const char *response, long http_code, const char *requested_format)
{
    reply = response;
    status = http_code;
    format = requested_format;
    url = body = NULL;
    writer = NULL;
    writer_data = NULL;
    transfers = releases = mismatch = post = status_reads = fail_status_read = 0;
}

CURLcode __wrap_curl_easy_setopt(CURL *handle, CURLoption option, ...)
{
    (void)handle;
    va_list args;
    va_start(args, option);
    switch (option) {
        case CURLOPT_URL: url = va_arg(args, const char *); break;
        case CURLOPT_POST: post = va_arg(args, long) != 0; break;
        case CURLOPT_POSTFIELDS: body = va_arg(args, const char *); break;
        case CURLOPT_WRITEFUNCTION: writer = va_arg(args, curl_write_callback); break;
        case CURLOPT_WRITEDATA: writer_data = va_arg(args, void *); break;
        case CURLOPT_HTTPHEADER:
            headers = va_arg(args, struct curl_slist *);
            if (headers) {
                if (owned) mismatch = 1;
                owned = headers;
            }
            break;
        case CURLOPT_MIMEPOST:
        case CURLOPT_CUSTOMREQUEST: mismatch = 1; break;
        default: break;
    }
    va_end(args);
    return CURLE_OK;
}

CURLcode __wrap_curl_easy_getinfo(CURL *handle, CURLINFO info, ...)
{
    (void)handle;
    if (info != CURLINFO_RESPONSE_CODE) return CURLE_UNKNOWN_OPTION;
    ++status_reads;
    if (transfers != 1) mismatch = 1;
    if (fail_status_read) return CURLE_BAD_FUNCTION_ARGUMENT;
    va_list args;
    va_start(args, info);
    long *code = va_arg(args, long *);
    *code = transfers ? status : 0;
    va_end(args);
    return CURLE_OK;
}

void __real_curl_slist_free_all(struct curl_slist *);
void __wrap_curl_slist_free_all(struct curl_slist *list)
{
    if (list) {
        if (list != owned || headers) mismatch = 1;
        owned = NULL;
        ++releases;
    }
    __real_curl_slist_free_all(list);
}

static int field_matches(json_object *obj, const char *name, const char *expected)
{
    json_object *value = NULL;
    return json_object_object_get_ex(obj, name, &value) && json_object_is_type(value, json_type_string) &&
           !strcmp(json_object_get_string(value), expected);
}

CURLcode __wrap_curl_easy_perform(CURL *handle)
{
    (void)handle;
    ++transfers;
    if (!post || !url || strcmp(url, "https://api.route4me.com/api/device/verify_device_license.php?api_key=off%26line") ||
        !headers || headers->next || !headers->data || strcmp(headers->data, "Content-Type: application/json"))
        mismatch = 1;
    json_object *obj = body ? json_tokener_parse(body) : NULL;
    if (!json_object_is_type(obj, json_type_object) || json_object_object_length(obj) != 3 ||
        !field_matches(obj, "device_id", device) || !field_matches(obj, "device_type", "ipad") ||
        !format || !field_matches(obj, "format", format))
        mismatch = 1;
    json_object_put(obj);
    if (!writer || !reply) {
        mismatch = 1;
        return CURLE_OK;
    }
    size_t length = strlen(reply);
    if (length && writer((char *)reply, 1, length, writer_data) != length)
        mismatch = 1;
    return CURLE_OK;
}

static int matched(void)
{
    return transfers == 1 && status_reads == 1 && releases == 1 && !mismatch && !headers && !owned;
}

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr, "Device license check failed at line %d: %s\n", __LINE__, #condition); \
    result = 1; goto done; \
} } while (0)

int main(void)
{
    char key[] = "off&line";
    int result = 0;
    init(key, 0);

    expect("{\"status\":\"valid\"}", 200, "json");
    CHECK(verify_device_license(device, "ipad", "json") == 0 && matched());
    CHECK(getRawResponse() && !strcmp(getRawResponse(), reply));
    CHECK(field_matches(getJSONResponse(), "status", "valid"));
    expect("unknown device", 403, "text");
    CHECK(verify_device_license(device, "ipad", "text") == ERR_CURL_RESP && matched());
    CHECK(getErrorCode() == ERR_CURL_RESP && !getJSONResponse() && !getRawResponse());
    expect("ignored", 200, "text");
    fail_status_read = 1;
    CHECK(verify_device_license(device, "ipad", "text") == ERR_CURL_RESP && matched());
    CHECK(!getJSONResponse() && !getRawResponse());
    expect("No license", 200, "text");
    CHECK(verify_device_license(device, "ipad", "text") == 0 && matched());
    CHECK(getErrorCode() == 0 && !getJSONResponse() && getRawResponse() && !strcmp(getRawResponse(), reply));
    expect("", 204, "json");
    CHECK(verify_device_license(device, "ipad", "json") == 0 && matched());
    CHECK(!getJSONResponse() && getRawResponse() && !*getRawResponse());

    expect(NULL, 200, NULL);
    CHECK(verify_device_license(NULL, "ipad", "json") == ERR_PARAM);
    CHECK(verify_device_license("", "ipad", "json") == ERR_PARAM);
    CHECK(verify_device_license(device, NULL, "json") == ERR_PARAM);
    CHECK(verify_device_license(device, "", "json") == ERR_PARAM);
    CHECK(verify_device_license(device, "ipad", NULL) == ERR_PARAM);
    CHECK(verify_device_license(device, "ipad", "") == ERR_PARAM);
    CHECK(!transfers && !releases && !mismatch);
done:
    cleanUp();
    return result;
}
