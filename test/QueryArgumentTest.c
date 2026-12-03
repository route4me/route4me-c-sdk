#include <curl/curl.h>
#include <route4me.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char text[] = "quote \" and slash \\";
static const char serialized_text[] = "\"quote \\\" and slash \\\\\"";
static const char expected_url[] =
    "https://www.route4me.com/track/set.php?"
    "text=quote \\\" and slash \\\\&empty=&count=42&enabled=true&missing=null&api_key=test";
static void *duplicates[32];
static int tracking, failed, matched_requests, transfers;

char *__real_strdup(const char *);
void __real_free(void *);

char *__wrap_strdup(const char *value)
{
    char *copy = __real_strdup(value);
    if (tracking && copy) {
        size_t i;
        for (i = 0; i < sizeof(duplicates) / sizeof(duplicates[0]); ++i) {
            if (!duplicates[i]) {
                duplicates[i] = copy;
                break;
            }
        }
        if (i == sizeof(duplicates) / sizeof(duplicates[0]))
            failed = 1;
    }
    return copy;
}

void __wrap_free(void *value)
{
    for (size_t i = 0; i < sizeof(duplicates) / sizeof(duplicates[0]); ++i) {
        if (duplicates[i] == value)
            duplicates[i] = NULL;
    }
    __real_free(value);
}

CURLcode __wrap_curl_easy_setopt(CURL *handle, CURLoption option, ...)
{
    (void)handle;
    if (option == CURLOPT_URL) {
        va_list args;
        va_start(args, option);
        const char *url = va_arg(args, char *);
        if (url && strcmp(url, expected_url) == 0)
            ++matched_requests;
        else {
            fprintf(stderr, "Unexpected query: %s\n", url ? url : "(null)");
            failed = 1;
        }
        va_end(args);
    }
    return CURLE_OK;
}

CURLcode __wrap_curl_easy_perform(CURL *handle)
{
    (void)handle;
    ++transfers;
    return CURLE_OK;
}

static void check_duplicates_released(void)
{
    for (size_t i = 0; i < sizeof(duplicates) / sizeof(duplicates[0]); ++i) {
        if (duplicates[i]) {
            fprintf(stderr, "Request retained a duplicated query parameter\n");
            failed = 1;
            __real_free(duplicates[i]);
            duplicates[i] = NULL;
        }
    }
}

int main(void)
{
    char key[] = "test";
    json_object *props = json_object_new_object();
    json_object *value = json_object_new_string(text);
    json_object_object_add(props, "text", value);
    json_object_object_add(props, "empty", json_object_new_string(""));
    json_object_object_add(props, "count", json_object_new_int(42));
    json_object_object_add(props, "enabled", json_object_new_boolean(1));
    json_object_object_add(props, "missing", NULL);

    init(key, 0);
    for (int i = 0; i < 32; ++i) {
        tracking = 1;
        int result = set_gps(props);
        tracking = 0;
        check_duplicates_released();
        if (result != ERR_CURL_EMPTY || strcmp(json_object_get_string(value), text) != 0 ||
            strcmp(json_object_to_json_string(value), serialized_text) != 0)
            failed = 1;
    }
    cleanUp();
    json_object_put(props);
    return failed || matched_requests != 32 || transfers != 32;
}
