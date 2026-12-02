#include <curl/curl.h>
#include <route4me.h>
#include <stdarg.h>
#include <string.h>

static const char body[] = "{\"optimization_problem_ids\":[\"first\",\"second\"]}";
static int matched_method;
static int matched_body;
static int transfers;

CURLcode __wrap_curl_easy_setopt(CURL *handle, CURLoption option, ...)
{
    (void)handle;
    va_list args;
    va_start(args, option);
    if (option == CURLOPT_CUSTOMREQUEST) {
        const char *method = va_arg(args, char *);
        matched_method = method && strcmp(method, "DELETE") == 0;
    } else if (option == CURLOPT_POSTFIELDS) {
        const char *value = va_arg(args, const char *);
        matched_body = value && strcmp(value, body) == 0;
    }
    va_end(args);
    return CURLE_OK;
}

CURLcode __wrap_curl_easy_perform(CURL *handle)
{
    (void)handle;
    ++transfers;
    return CURLE_OK;
}

int main(void)
{
    char key[] = "test";
    init(key, 0);
    int missing = remove_optimization(NULL);
    int empty = remove_optimization("");
    remove_optimization(body);
    cleanUp();

    return missing != ERR_PARAM || empty != ERR_PARAM ||
           transfers != 1 || !matched_method || !matched_body;
}
