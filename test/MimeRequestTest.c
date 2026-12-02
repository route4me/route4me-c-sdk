#include <curl/curl.h>
#include <route4me.h>
#include <stdarg.h>
#include <string.h>

static const char *names[] = {"recipient_email", "strEmail", "strPassword", "format"};
static const char *values[] = {"team@example.invalid", "user@example.invalid", "test-value", "json"};
static size_t named, populated;
static int attached, detached, transfers, released, mismatch;
static curl_mime *active_form;

CURLcode __real_curl_mime_name(curl_mimepart *, const char *);
CURLcode __real_curl_mime_data(curl_mimepart *, const char *, size_t);
void __real_curl_mime_free(curl_mime *);

CURLcode __wrap_curl_mime_name(curl_mimepart *part, const char *name)
{
    if (named >= sizeof(names) / sizeof(names[0]) || strcmp(name, names[named]) != 0)
        mismatch = 1;
    ++named;
    return __real_curl_mime_name(part, name);
}

CURLcode __wrap_curl_mime_data(curl_mimepart *part, const char *data, size_t size)
{
    if (populated >= sizeof(values) / sizeof(values[0]) ||
        size != CURL_ZERO_TERMINATED || strcmp(data, values[populated]) != 0)
        mismatch = 1;
    ++populated;
    return __real_curl_mime_data(part, data, size);
}

CURLcode __wrap_curl_easy_setopt(CURL *handle, CURLoption option, ...)
{
    (void)handle;
    if (option == CURLOPT_MIMEPOST) {
        va_list args;
        va_start(args, option);
        curl_mime *form = va_arg(args, curl_mime *);
        va_end(args);
        if (form) {
            active_form = form;
            ++attached;
        } else {
            ++detached;
        }
    }
    return CURLE_OK;
}

CURLcode __wrap_curl_easy_perform(CURL *handle)
{
    (void)handle;
    if (!active_form || attached != transfers + 1 || detached != transfers)
        mismatch = 1;
    ++transfers;
    return CURLE_OK;
}

void __wrap_curl_mime_free(curl_mime *form)
{
    if (form && form == active_form) {
        ++released;
        active_form = NULL;
    }
    __real_curl_mime_free(form);
}

int main(void)
{
    char key[] = "test";
    const struct Member member = {
        .email = "user@example.invalid",
        .password1 = "test-value",
        .format = "json"
    };
    init(key, 0);
    share_routes("route", "team@example.invalid", "json");
    authenticate_user(&member);
    cleanUp();
    return mismatch || named != 4 || populated != 4 || transfers != 2 ||
           attached != 2 || detached != 2 || released != 2;
}
