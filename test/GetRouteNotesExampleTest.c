#define _POSIX_C_SOURCE 200809L
#include <curl/curl.h>
#include <route4me.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define PREFIX "https://api.route4me.com/api.v4/address.php?route_id=north+%2F%2B%26&route_destination_id=stop%3F+7&notes="
#define ONE PREFIX "1&api_key=offline+%26"
#define TRUE_FLAG PREFIX "True&api_key=offline+%26"
#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "GetRouteNotes example check failed at line %d: %s\n", __LINE__, #expr); exit(EXIT_FAILURE); \
} } while (0)

static const char *expected_url, *url, *response;
static long status;
static curl_write_callback writer;
static void *writer_data;
static int transfers;

static void expect(const char *endpoint, long code, const char *reply)
{
    expected_url = endpoint;
    status = code;
    response = reply;
    url = NULL;
    writer = NULL;
    writer_data = NULL;
    transfers = 0;
}

CURLcode __wrap_curl_easy_setopt(CURL *handle, CURLoption option, ...)
{
    (void)handle;
    va_list args;
    va_start(args, option);
    switch (option) {
        case CURLOPT_URL: url = va_arg(args, const char *); break;
        case CURLOPT_WRITEFUNCTION: writer = va_arg(args, curl_write_callback); break;
        case CURLOPT_WRITEDATA: writer_data = va_arg(args, void *); break;
        case CURLOPT_POST:
        case CURLOPT_UPLOAD:
        case CURLOPT_NOBODY: CHECK(!va_arg(args, long)); break;
        case CURLOPT_CUSTOMREQUEST:
        case CURLOPT_POSTFIELDS: CHECK(!va_arg(args, const char *)); break;
        case CURLOPT_MIMEPOST: CHECK(!va_arg(args, curl_mime *)); break;
        case CURLOPT_HTTPHEADER: CHECK(!va_arg(args, struct curl_slist *)); break;
        default: break;
    }
    va_end(args);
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

CURLcode __wrap_curl_easy_perform(CURL *handle)
{
    (void)handle;
    ++transfers;
    CHECK(transfers == 1 && expected_url && url && !strcmp(url, expected_url));
    CHECK(writer && writer_data);
    size_t length = strlen(response);
    return writer((char *)response, 1, length, writer_data) == length ? CURLE_OK : CURLE_WRITE_ERROR;
}

int __real_main(int argc, char **argv);

static void run_example(int argc, char **argv, int expected_result, const char *expected_output)
{
    FILE *capture = tmpfile();
    CHECK(capture && fflush(stdout) == 0);
    int saved = dup(STDOUT_FILENO);
    CHECK(saved >= 0 && dup2(fileno(capture), STDOUT_FILENO) >= 0);
    int result = __real_main(argc, argv);
    CHECK(fflush(stdout) == 0 && dup2(saved, STDOUT_FILENO) >= 0);
    close(saved);
    rewind(capture);
    char output[256];
    size_t length = fread(output, 1, sizeof(output), capture);
    CHECK(!ferror(capture) && length == strlen(expected_output) && !memcmp(output, expected_output, length));
    fclose(capture);
    CHECK(result == expected_result && transfers == (expected_url != NULL));
}

int __wrap_main(void)
{
    char *args[] = {"GetRouteNotes", "north /+&", "stop? 7", NULL, NULL};
    CHECK(setenv("ROUTE4ME_API_KEY", "offline &", 1) == 0);
    expect(ONE, 200, "{ \"address\": \"depot\", \"notes\": [{\"contents\":\"Left at desk\",\"activity_type\":\"delivery\"}] }\n");
    run_example(3, args, EXIT_SUCCESS, "[{\"contents\":\"Left at desk\",\"activity_type\":\"delivery\"}]\n");
    args[3] = "True";
    expect(TRUE_FLAG, 200, "{\"notes\":[]}");
    run_example(4, args, EXIT_SUCCESS, "[]\n");
    args[3] = "1";
    expect(ONE, 200, "{\"notes\":null}");
    run_example(4, args, EXIT_SUCCESS, "No notes were returned.\n");
    expect(ONE, 200, "{\"address\":\"depot\"}");
    run_example(4, args, EXIT_SUCCESS, "No notes were returned.\n");
    expect(ONE, 200, "{\"errors\":[\"denied\"]}");
    run_example(4, args, EXIT_FAILURE, "");
    expect(ONE, 403, "{\"errors\":[\"denied\"]}");
    run_example(4, args, EXIT_FAILURE, "");
    expect(ONE, 200, "{\"notes\":true}");
    run_example(4, args, EXIT_FAILURE, "");
    expect(ONE, 200, "{} trailing");
    run_example(4, args, EXIT_FAILURE, "");
    expect(NULL, 0, NULL);
    run_example(1, args, EXIT_FAILURE, "");
    args[3] = "false";
    run_example(4, args, EXIT_FAILURE, "");
    args[3] = NULL;
    args[2] = "";
    run_example(3, args, EXIT_FAILURE, "");
    args[2] = "stop? 7";
    CHECK(unsetenv("ROUTE4ME_API_KEY") == 0);
    run_example(3, args, EXIT_FAILURE, "");

    char key[] = "offline &";
    init(key, 0);
    CHECK(get_route_address_notes_v4(NULL, "7", ROUTE_ADDRESS_NOTES_ONE) == ERR_PARAM);
    CHECK(get_route_address_notes_v4("r", NULL, ROUTE_ADDRESS_NOTES_TRUE) == ERR_PARAM);
    CHECK(get_route_address_notes_v4("r", "7", (enum RouteAddressNotesFlag)-1) == ERR_PARAM && !transfers);
    expect(ONE, 200, "{\"errors\":[\"declined\"]}");
    CHECK(get_route_address_notes_v4(args[1], args[2], ROUTE_ADDRESS_NOTES_ONE) == ERR_API && transfers == 1);
    CHECK(getJSONResponse() && getRawResponse() && !strcmp(getRawResponse(), response));
    expect(TRUE_FLAG, 200, "{\"address\":\"depot\",\"notes\":[],\"extra\":7}");
    CHECK(get_route_address_notes_v4(args[1], args[2], ROUTE_ADDRESS_NOTES_TRUE) == 0 && transfers == 1);
    json_object *extra = NULL;
    CHECK(getErrorCode() == 0 && !strcmp(getRawResponse(), response) &&
          json_object_object_get_ex(getJSONResponse(), "extra", &extra) && json_object_get_int(extra) == 7);
    cleanUp();
    return EXIT_SUCCESS;
}
