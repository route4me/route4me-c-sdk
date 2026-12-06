#define _POSIX_C_SOURCE 200809L
#include <curl/curl.h>
#include <route4me.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr, "Address distance check failed at line %d: %s\n", __LINE__, #condition); \
    exit(EXIT_FAILURE); \
} } while (0)
static const char *url, *reply;
static curl_write_callback writer;
static void *destination;
static int calls;
static long status = 200;

CURLcode __wrap_curl_easy_setopt(CURL *handle, CURLoption option, ...)
{
    (void)handle;
    va_list args;
    va_start(args, option);
    switch (option) {
        case CURLOPT_URL: url = va_arg(args, const char *); break;
        case CURLOPT_WRITEFUNCTION: writer = va_arg(args, curl_write_callback); break;
        case CURLOPT_WRITEDATA: destination = va_arg(args, void *); break;
        case CURLOPT_HTTPHEADER: CHECK(!va_arg(args, struct curl_slist *)); break;
        case CURLOPT_CUSTOMREQUEST: case CURLOPT_POST: case CURLOPT_POSTFIELDS: case CURLOPT_MIMEPOST: CHECK(0); break;
        default: break;
    }
    va_end(args);
    return CURLE_OK;
}

CURLcode __wrap_curl_easy_perform(CURL *handle)
{
    (void)handle;
    ++calls;
    CHECK(url && !strcmp(url, "https://api.route4me.com/api/distance.php?api_key=off%26line&end=C%2FD&start=A%20%26%20B"));
    size_t length = strlen(reply);
    CHECK(writer && destination && (!length || writer((char *)reply, 1, length, destination) == length));
    return CURLE_OK;
}

CURLcode __wrap_curl_easy_getinfo(CURL *handle, CURLINFO info, ...)
{
    (void)handle;
    CHECK(info == CURLINFO_RESPONSE_CODE);
    va_list args;
    va_start(args, info);
    *va_arg(args, long *) = status;
    va_end(args);
    return CURLE_OK;
}

int __real_main(int argc, char **argv);

int __wrap_main(void)
{
    char key[] = "off&line";
    init(key, 0);
    size_t size = 99;
    CHECK(calculate_address_distance("", "C/D", &size) == ERR_PARAM && !size);
    CHECK(calculate_address_distance("A & B", NULL, &size) == ERR_PARAM && !calls);
    CHECK(calculate_address_distance("A & B", "C/D", NULL) == ERR_PARAM && !calls);
    reply = "Missing or invalid start and end address.";
    CHECK(calculate_address_distance("A & B", "C/D", &size) == 0 && size == strlen(reply));
    CHECK(!getJSONResponse() && !memcmp(getRawResponse(), reply, size));
    status = 503;
    reply = "Service unavailable";
    CHECK(calculate_address_distance("A & B", "C/D", &size) == ERR_CURL_RESP && size == strlen(reply));
    CHECK(!getJSONResponse() && !memcmp(getRawResponse(), reply, size));
    status = 204;
    reply = "";
    CHECK(calculate_address_distance("A & B", "C/D", &size) == 0 && !size && !getErrorCode());
    cleanUp();

    status = 200;
    reply = "12.5";
    CHECK(setenv("ROUTE4ME_API_KEY", key, 1) == 0);
    char *args[] = {"AddressLookup", "distance", "A & B", "C/D", NULL};
    FILE *capture = tmpfile();
    CHECK(capture && fflush(stdout) == 0);
    int saved = dup(STDOUT_FILENO);
    CHECK(saved >= 0 && dup2(fileno(capture), STDOUT_FILENO) >= 0);
    CHECK(__real_main(4, args) == EXIT_SUCCESS && calls == 4);
    CHECK(fflush(stdout) == 0 && dup2(saved, STDOUT_FILENO) >= 0);
    close(saved);
    rewind(capture);
    char out[8];
    CHECK(fread(out, 1, sizeof(out), capture) == 4 && !memcmp(out, "12.5", 4));
    fclose(capture);
    return EXIT_SUCCESS;
}
