#include <curl/curl.h>
#include <route4me.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

static const char *expected_url;
static int matched_requests;
static int failed;

CURLcode __wrap_curl_easy_setopt(CURL *handle, CURLoption option, ...)
{
    if (option == CURLOPT_URL) {
        va_list args;
        va_start(args, option);
        const char *url = va_arg(args, char *);
        if (strcmp(url, expected_url) == 0)
            ++matched_requests;
        else {
            fprintf(stderr, "Expected %s, got %s\n", expected_url, url);
            failed = 1;
        }
        va_end(args);
    }
    return CURLE_OK;
}

CURLcode __wrap_curl_easy_perform(CURL *handle)
{
    return CURLE_OK;
}

int main(void)
{
    char key[] = "test";
    const struct Limit page = {37, 10};
    init(key, 0);

    expected_url = "https://rapid.route4me.com/street_data/1234567890/?api_key=test";
    get_street_address(1234567890);
    expected_url = "https://rapid.route4me.com/street_data/37/10/?api_key=test";
    get_all_streets(&page);
    expected_url = "https://rapid.route4me.com/street_data/?api_key=test";
    get_all_streets(NULL);

    cleanUp();
    return failed || matched_requests != 3;
}
