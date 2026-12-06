#define _POSIX_C_SOURCE 200809L
#include <curl/curl.h>
#include <route4me.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define URL "https://api.route4me.com/api.v4/address.php?route_id=north+%2F%2B%26%7E*" \
            "&route_destination_id=9223372036854775807&api_key=offline+%26"
#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "Removal check failed at line %d: %s\n", __LINE__, #expr); exit(EXIT_FAILURE); \
} } while (0)

static const char *url, *method, *reply;
static long code;
static int transfers;
static curl_write_callback writer;
static void *writer_data;

static void expect(long status, const char *body)
{
    code = status;
    reply = body;
    method = "GET";
    url = NULL;
    transfers = 0;
    writer = NULL;
    writer_data = NULL;
}

CURLcode __wrap_curl_easy_setopt(CURL *handle, CURLoption option, ...)
{
    (void)handle;
    va_list args;
    va_start(args, option);
    switch (option) {
        case CURLOPT_URL: url = va_arg(args, const char *); break;
        case CURLOPT_CUSTOMREQUEST: method = va_arg(args, const char *); break;
        case CURLOPT_WRITEFUNCTION: writer = va_arg(args, curl_write_callback); break;
        case CURLOPT_WRITEDATA: writer_data = va_arg(args, void *); break;
        case CURLOPT_HTTPHEADER:
        case CURLOPT_POSTFIELDS:
        case CURLOPT_MIMEPOST:
        case CURLOPT_POST: CHECK(0); break;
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
    *va_arg(args, long *) = code;
    va_end(args);
    return CURLE_OK;
}

CURLcode __wrap_curl_easy_perform(CURL *handle)
{
    (void)handle;
    CHECK(++transfers == 1 && reply && url && !strcmp(url, URL) && !strcmp(method, "DELETE"));
    CHECK(writer && writer_data);
    size_t length = strlen(reply);
    return writer((char *)reply, 1, length, writer_data) == length ? CURLE_OK : CURLE_WRITE_ERROR;
}

int __real_main(int argc, char **argv);

static void run_example(char **args, int expected_exit, const char *output)
{
    FILE *capture = tmpfile();
    CHECK(capture && fflush(stdout) == 0);
    int saved = dup(STDOUT_FILENO);
    CHECK(saved >= 0 && dup2(fileno(capture), STDOUT_FILENO) >= 0);
    int result = __real_main(3, args);
    CHECK(fflush(stdout) == 0 && dup2(saved, STDOUT_FILENO) >= 0);
    close(saved);
    rewind(capture);
    char actual[128];
    size_t length = fread(actual, 1, sizeof(actual), capture);
    CHECK(!ferror(capture) && length == strlen(output) && !memcmp(actual, output, length));
    fclose(capture);
    CHECK(result == expected_exit && transfers == (reply != NULL));
}

int __wrap_main(void)
{
    char *args[] = {"RemoveRouteDestination", "north /+&~*", "9223372036854775807", NULL};
    char key[] = "offline &";
    CHECK(setenv("ROUTE4ME_API_KEY", key, 1) == 0);
    const char record[] = "{\"deleted\":true,\"route_destination_id\":9223372036854775807,\"extra\":7}";
    expect(200, record);
    run_example(args, EXIT_SUCCESS, "Destination deletion acknowledged.\n");
    expect(200, "{\"deleted\":false}");
    run_example(args, EXIT_FAILURE, "");
    expect(204, "");
    run_example(args, EXIT_SUCCESS, "Removal request accepted without a deletion acknowledgement.\n");
    expect(303, "accepted");
    run_example(args, EXIT_SUCCESS, "Removal request accepted without a deletion acknowledgement.\n");
    expect(404, "{\"deleted\":true}");
    run_example(args, EXIT_FAILURE, "");
    expect(200, "{\"deleted\":\"true\"}");
    run_example(args, EXIT_FAILURE, "");
    args[2] = "3oops";
    expect(0, NULL);
    run_example(args, EXIT_FAILURE, "");

    init(key, 0);
    int deleted = 8;
    expect(200, record);
    CHECK(remove_route_destination_v4(args[1], INT64_MAX, &deleted) == 0 && deleted == 1 &&
          transfers == 1 && !strcmp(getRawResponse(), record));
    json_object *field = NULL;
    CHECK(json_object_object_get_ex(getJSONResponse(), "route_destination_id", &field) &&
          json_object_get_int64(field) == INT64_MAX && json_object_object_get_ex(getJSONResponse(), "extra", &field));
    const char *untyped[] = {"", "null", "{}", "{\"deleted\":null}", "plain acknowledgement"};
    for (size_t i = 0; i < sizeof(untyped) / sizeof(untyped[0]); ++i) {
        expect(200, untyped[i]);
        deleted = 8;
        CHECK(remove_route_destination_v4(args[1], INT64_MAX, &deleted) == 0 && transfers == 1 &&
              deleted == -1 && !strcmp(getRawResponse(), untyped[i]));
    }
    expect(200, "{\"deleted\":\"untyped\"}");
    CHECK(remove_route_destination_v4(args[1], INT64_MAX, NULL) == 0 && transfers == 1 && getJSONResponse());
    expect(304, record);
    CHECK(remove_route_destination_v4(args[1], INT64_MAX, &deleted) == ERR_CURL_RESP && deleted == -1 &&
          transfers == 1 && !getJSONResponse() && !strcmp(getRawResponse(), record));
    expect(200, "{\"deleted\":false}");
    CHECK(remove_route_destination_v4(args[1], INT64_MAX, &deleted) == 0 && !deleted && !getErrorCode());
    expect(0, NULL);
    CHECK(remove_route_destination_v4("", 1, &deleted) == ERR_PARAM && deleted == -1);
    CHECK(remove_route_destination_v4(args[1], 0, &deleted) == ERR_PARAM && !transfers);
    cleanUp();
    CHECK(unsetenv("ROUTE4ME_API_KEY") == 0);
    args[2] = "1";
    run_example(args, EXIT_FAILURE, "");
    return EXIT_SUCCESS;
}
