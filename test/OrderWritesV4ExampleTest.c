#define _POSIX_C_SOURCE 200809L
#include <curl/curl.h>
#include <route4me.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define CHECK(test) do { if (!(test)) { \
    fprintf(stderr, "Order write check failed at line %d: %s\n", __LINE__, #test); \
    exit(EXIT_FAILURE); \
} } while (0)

static const char endpoint[] = "https://www.route4me.com/api.v4/order.php?api_key=off%26line";
static const char *expected_method, *expected_body, *reply;
static const char *url, *method, *body;
static curl_write_callback writer;
static void *destination;
static int transfers;

CURLcode __wrap_curl_easy_setopt(CURL *handle, CURLoption option, ...)
{
    (void)handle;
    va_list args;
    va_start(args, option);
    switch (option) {
        case CURLOPT_URL: url = va_arg(args, const char *); break;
        case CURLOPT_POST: if (va_arg(args, long)) method = "POST"; break;
        case CURLOPT_CUSTOMREQUEST: method = va_arg(args, const char *); break;
        case CURLOPT_POSTFIELDS: body = va_arg(args, const char *); break;
        case CURLOPT_WRITEFUNCTION: writer = va_arg(args, curl_write_callback); break;
        case CURLOPT_WRITEDATA: destination = va_arg(args, void *); break;
        case CURLOPT_HTTPHEADER: CHECK(va_arg(args, struct curl_slist *) == NULL); break;
        case CURLOPT_MIMEPOST: CHECK(0); break;
        default: break;
    }
    va_end(args);
    return CURLE_OK;
}

CURLcode __wrap_curl_easy_getinfo(CURL *handle, CURLINFO info, ...)
{
    (void)handle;
    CHECK(info == CURLINFO_REDIRECT_URL && !strcmp(method, "PUT"));
    va_list args;
    va_start(args, info);
    *va_arg(args, char **) = NULL;
    va_end(args);
    return CURLE_OK;
}

CURLcode __wrap_curl_easy_perform(CURL *handle)
{
    (void)handle;
    CHECK(++transfers == 1 && expected_method && method && !strcmp(method, expected_method));
    CHECK(url && !strncmp(url, endpoint, strlen(endpoint)));
    CHECK(!strcmp(url + strlen(endpoint), !strcmp(method, "POST") ? "" : "&redirect=0"));
    json_object *sent = body ? json_tokener_parse(body) : NULL;
    json_object *want = json_tokener_parse(expected_body);
    CHECK(want && sent && json_object_equal(sent, want));
    json_object_put(sent);
    json_object_put(want);
    size_t length = strlen(reply);
    CHECK(writer && destination && writer((char *)reply, 1, length, destination) == length);
    return CURLE_OK;
}

int __real_main(int argc, char **argv);

static void check_cli(char *path, char *operation, const char *payload, const char *verb,
                      const char *response, const char *expected_output)
{
    FILE *file = fopen(path, "wb");
    CHECK(file && fputs(payload, file) >= 0 && fclose(file) == 0);
    expected_method = verb;
    expected_body = payload;
    reply = response;
    transfers = 0;
    url = method = body = NULL;
    writer = NULL;
    destination = NULL;
    char *argv[] = {"OrderWritesV4", operation, path, NULL};
    FILE *capture = tmpfile();
    CHECK(capture && fflush(stdout) == 0);
    int saved = dup(STDOUT_FILENO);
    CHECK(saved >= 0 && dup2(fileno(capture), STDOUT_FILENO) >= 0);
    int result = __real_main(3, argv);
    CHECK(fflush(stdout) == 0 && dup2(saved, STDOUT_FILENO) >= 0);
    close(saved);
    rewind(capture);
    char buffer[128];
    size_t count = fread(buffer, 1, sizeof(buffer), capture);
    CHECK(!ferror(capture) && count == (expected_output ? strlen(expected_output) : 0));
    CHECK(!count || !memcmp(buffer, expected_output, count));
    fclose(capture);
    CHECK(transfers == (verb != NULL) && result == (expected_output ? EXIT_SUCCESS : EXIT_FAILURE));
}

int __wrap_main(void)
{
    char path[] = "v4-order-XXXXXX";
    int fd = mkstemp(path);
    CHECK(fd >= 0 && close(fd) == 0);
    CHECK(setenv("ROUTE4ME_API_KEY", "off&line", 1) == 0);
    const char create[] = "{\"address_1\":\"10 Example Street\",\"EXT_FIELD_custom_data\":{\"dock\":2}}";
    const char update[] = "{\"order_id\":4294967297,\"address_alias\":\"Receiving\"}";
    const char remove[] = "{\"order_ids\":[4294967297,8]}";
    const char order[] = "{ \"order_id\": 4294967297, \"extra\": true }";
    check_cli(path, "create", create, "POST", order, "4294967297\n");
    check_cli(path, "update", update, "PUT", "{\"order_id\":4294967297}", "4294967297\n");
    check_cli(path, "delete", remove, "DELETE", "{ \"status\": true }", "Order deletion acknowledged.\n");
    check_cli(path, "delete", remove, "DELETE", "{\"status\":false}", NULL);
    check_cli(path, "create", create, "POST", "{\"errors\":[\"invalid\"]}", NULL);
    check_cli(path, "update", update, "PUT", "malformed", NULL);
    check_cli(path, "create", "[]", NULL, NULL, NULL);
    check_cli(path, "update", "{\"order_id\":0}", NULL, NULL, NULL);
    check_cli(path, "delete", "{\"order_ids\":[]}", NULL, NULL, NULL);
    check_cli(path, "delete", "{\"order_ids\":[1,-1]}", NULL, NULL, NULL);
    CHECK(unsetenv("ROUTE4ME_API_KEY") == 0);
    check_cli(path, "create", create, NULL, NULL, NULL);
    CHECK(unlink(path) == 0);
    return EXIT_SUCCESS;
}
