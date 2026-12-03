#include <curl/curl.h>
#include <route4me.h>
#include <stdarg.h>
#include <string.h>

static const char *expected_key;
static const char *url, *method, *body;
static struct curl_slist *attached_headers, *owned_headers;
static curl_write_callback write_response;
static void *response_data;
static int attachments, detachments, releases, transfers, mismatch;

void __real_curl_slist_free_all(struct curl_slist *);

CURLcode __wrap_curl_easy_setopt(CURL *handle, CURLoption option, ...)
{
    (void)handle;
    va_list args;
    va_start(args, option);
    switch (option) {
        case CURLOPT_URL: url = va_arg(args, const char *); break;
        case CURLOPT_CUSTOMREQUEST: method = va_arg(args, const char *); break;
        case CURLOPT_POSTFIELDS: body = va_arg(args, const char *); break;
        case CURLOPT_WRITEFUNCTION: write_response = va_arg(args, curl_write_callback); break;
        case CURLOPT_WRITEDATA: response_data = va_arg(args, void *); break;
        case CURLOPT_HTTPHEADER:
            attached_headers = va_arg(args, struct curl_slist *);
            if (attached_headers) {
                if (owned_headers)
                    mismatch = 1;
                owned_headers = attached_headers;
                ++attachments;
            } else {
                ++detachments;
            }
            break;
        case CURLOPT_POST:
            if (va_arg(args, long) != 0)
                mismatch = 1;
            break;
        default: break;
    }
    va_end(args);
    return CURLE_OK;
}

void __wrap_curl_slist_free_all(struct curl_slist *headers)
{
    if (headers) {
        if (headers != owned_headers || attached_headers)
            mismatch = 1;
        owned_headers = NULL;
        ++releases;
    }
    __real_curl_slist_free_all(headers);
}

/* Inspect the actual SDK request options without contacting a provider. */
CURLcode __wrap_curl_easy_perform(CURL *handle)
{
    (void)handle;
    ++transfers;
    if (!url || strcmp(url,
            "https://www.route4me.com/api.v4/configuration-settings.php?api_key=offline") ||
        !method || strcmp(method, "DELETE") || !body || !attached_headers ||
        strcmp(attached_headers->data, "Content-Type: application/json") ||
        attached_headers->next)
        mismatch = 1;

    json_object *payload = body ? json_tokener_parse(body) : NULL;
    json_object *key = NULL;
    if (!payload || !json_object_is_type(payload, json_type_object) ||
        json_object_object_length(payload) != 1 ||
        !json_object_object_get_ex(payload, "config_key", &key) ||
        !json_object_is_type(key, json_type_string) || !expected_key ||
        strcmp(json_object_get_string(key), expected_key))
        mismatch = 1;
    json_object_put(payload);

    char response[] = "{\"result\":true}\n";
    if (!write_response ||
        write_response(response, 1, sizeof(response) - 1, response_data) != sizeof(response) - 1)
        mismatch = 1;
    return CURLE_OK;
}

int main(void)
{
    char api_key[] = "offline";
    init(api_key, 0);

    mismatch |= remove_config(NULL) != ERR_PARAM;
    mismatch |= remove_config("") != ERR_PARAM;
    mismatch |= transfers != 0 || attachments != 0 || releases != 0;

    const char *keys[] = {"team \"mode\"\\value & flag=1", "example_configuration"};
    for (size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); ++i) {
        expected_key = keys[i];
        url = method = body = NULL;
        write_response = NULL;
        response_data = NULL;
        mismatch |= remove_config(expected_key) != 0;
        mismatch |= attached_headers != NULL || owned_headers != NULL;
    }

    cleanUp();
    return mismatch || transfers != 2 || attachments != 2 || detachments != 2 || releases != 2;
}
