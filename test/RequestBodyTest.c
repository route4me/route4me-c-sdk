#include <curl/curl.h>
#include <route4me.h>
#include <stdarg.h>
#include <string.h>

static const char *expected;
static int matches;

CURLcode __wrap_curl_easy_setopt(CURL *handle, CURLoption option, ...)
{
    (void)handle;
    if (option == CURLOPT_POSTFIELDS) {
        va_list args;
        va_start(args, option);
        const char *body = va_arg(args, const char *);
        if (body && strcmp(body, expected) == 0)
            ++matches;
        va_end(args);
    }
    return CURLE_OK;
}

CURLcode __wrap_curl_easy_perform(CURL *handle)
{
    (void)handle;
    return CURLE_OK;
}

int main(void)
{
    char key[] = "test";
    json_object *order = json_object_new_object();
    json_object_object_add(order, "name", json_object_new_string("sample"));

    init(key, 0);
    expected = json_object_to_json_string(order);
    add_order(order);
    update_order(order, 0);
    remove_order(order, 0);
    cleanUp();
    json_object_put(order);
    return matches == 3 ? 0 : 1;
}
