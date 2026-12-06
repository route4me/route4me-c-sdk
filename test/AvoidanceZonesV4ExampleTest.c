#define _POSIX_C_SOURCE 200809L
#include <curl/curl.h>
#include <route4me.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define COLLECTION "https://www.route4me.com/api.v4/avoidance.php?api_key=offline%26key"
#define ITEM COLLECTION "&territory_id=north%20%26%20west"
#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr, "Avoidance zone example check failed at line %d: %s\n", __LINE__, #condition); \
    exit(EXIT_FAILURE); \
} } while (0)

static const char *expected_url, *expected_method, *reply;
static const char *url, *method, *body;
static struct curl_slist *headers;
static curl_write_callback writer;
static void *writer_data;
static json_object *fixture, *expected_body;
static int json_header, transfers;
static long http_code;

static void expect(const char *endpoint, const char *verb, json_object *zone, int content_type,
                   long code, const char *response)
{
    expected_url = endpoint;
    expected_method = verb;
    expected_body = zone;
    json_header = content_type;
    http_code = code;
    reply = response;
    transfers = 0;
    url = body = NULL;
    method = "GET";
    writer = NULL;
    writer_data = NULL;
    headers = NULL;
}

CURLcode __wrap_curl_easy_setopt(CURL *handle, CURLoption option, ...)
{
    (void)handle;
    va_list args;
    va_start(args, option);
    switch (option) {
        case CURLOPT_URL: url = va_arg(args, const char *); break;
        case CURLOPT_CUSTOMREQUEST: method = va_arg(args, const char *); break;
        case CURLOPT_POST: if (va_arg(args, long)) method = "POST"; break;
        case CURLOPT_POSTFIELDS: body = va_arg(args, const char *); break;
        case CURLOPT_HTTPHEADER: headers = va_arg(args, struct curl_slist *); break;
        case CURLOPT_WRITEFUNCTION: writer = va_arg(args, curl_write_callback); break;
        case CURLOPT_WRITEDATA: writer_data = va_arg(args, void *); break;
        case CURLOPT_MIMEPOST: CHECK(0); break;
        default: break;
    }
    va_end(args);
    return CURLE_OK;
}

CURLcode __wrap_curl_easy_getinfo(CURL *handle, CURLINFO info, ...)
{
    (void)handle;
    va_list args;
    va_start(args, info);
    if (info == CURLINFO_RESPONSE_CODE)
        *va_arg(args, long *) = http_code;
    else {
        CHECK(info == CURLINFO_REDIRECT_URL && !strcmp(method, "PUT"));
        *va_arg(args, char **) = NULL;
    }
    va_end(args);
    return CURLE_OK;
}

CURLcode __wrap_curl_easy_perform(CURL *handle)
{
    (void)handle;
    ++transfers;
    CHECK(transfers == 1 && expected_url && url && !strcmp(expected_url, url));
    CHECK(!strcmp(expected_method, method) && writer && writer_data);
    if (json_header)
        CHECK(headers && !strcmp(headers->data, "Content-Type: application/json") && !headers->next);
    else
        CHECK(!headers);
    if (expected_body) {
        json_object *sent = body ? json_tokener_parse(body) : NULL;
        CHECK(sent && json_object_equal(sent, expected_body));
        json_object_put(sent);
    } else {
        CHECK(!body);
    }
    size_t length = strlen(reply);
    return writer((char *)reply, 1, length, writer_data) == length ? CURLE_OK : CURLE_WRITE_ERROR;
}

int __real_main(int argc, char **argv);

static void run(char **args, int expected_exit, const char *expected_output)
{
    int argc = 0;
    while (args[argc])
        ++argc;
    FILE *capture = tmpfile();
    CHECK(capture && fflush(stdout) == 0);
    int saved = dup(STDOUT_FILENO);
    CHECK(saved >= 0 && dup2(fileno(capture), STDOUT_FILENO) >= 0);
    int result = __real_main(argc, args);
    CHECK(fflush(stdout) == 0 && dup2(saved, STDOUT_FILENO) >= 0);
    close(saved);
    rewind(capture);
    char output[256];
    size_t n = fread(output, 1, sizeof(output), capture);
    CHECK(!ferror(capture) && n == strlen(expected_output) && !memcmp(output, expected_output, n));
    fclose(capture);
    CHECK(result == expected_exit && transfers == (expected_url != NULL));
}

int __wrap_main(int argc, char **argv)
{
    CHECK(argc == 2 && (fixture = json_object_from_file(argv[1])) != NULL);
    char *create[] = {"AvoidanceZonesV4", "create", argv[1], NULL};
    char *list[] = {"AvoidanceZonesV4", "list", NULL};
    char *update[] = {"AvoidanceZonesV4", "update", "north & west", argv[1], NULL};
    char *remove[] = {"AvoidanceZonesV4", "delete", "north & west", NULL};
    const char record[] = "{ \"territory_id\": \"assigned\", \"extension\": true }";
    const char output[] = "{\"territory_id\":\"assigned\",\"extension\":true}\n";
    CHECK(setenv("ROUTE4ME_API_KEY", "offline&key", 1) == 0);
    expect(COLLECTION, "POST", fixture, 1, 201, record);
    run(create, EXIT_SUCCESS, output);
    expect(COLLECTION, "GET", NULL, 0, 200, "[ ]");
    run(list, EXIT_SUCCESS, "[]\n");
    expect(ITEM, "PUT", fixture, 0, 200, record);
    run(update, EXIT_SUCCESS, output);
    expect(ITEM, "DELETE", NULL, 0, 200, "{ \"status\": true }");
    run(remove, EXIT_SUCCESS, "Avoidance zone deletion acknowledged.\n");

    expect(ITEM, "DELETE", NULL, 0, 200, "{\"status\":false}");
    run(remove, EXIT_FAILURE, "");
    expect(COLLECTION, "GET", NULL, 0, 200, "{\"results\":[]}");
    run(list, EXIT_FAILURE, "");
    expect(ITEM, "PUT", fixture, 0, 403, "{\"errors\":[\"denied\"]}");
    run(update, EXIT_FAILURE, "");
    expect(COLLECTION, "POST", fixture, 1, 403, record);
    run(create, EXIT_FAILURE, "");
    expect(COLLECTION, "POST", fixture, 1, 200, "broken");
    run(create, EXIT_FAILURE, "");
    create[2] = "unavailable-zone-payload.json";
    expect(NULL, NULL, NULL, 0, 0, NULL);
    run(create, EXIT_FAILURE, "");
    CHECK(unsetenv("ROUTE4ME_API_KEY") == 0);
    run(list, EXIT_FAILURE, "");
    char key[] = "offline&key";
    init(key, 0);
    expect(ITEM, "POST", fixture, 0, 200, record);
    CHECK(add_avoidance_zone("north & west", fixture) == 0 && transfers == 1 && getJSONResponse());
    cleanUp();
    json_object_put(fixture);
    return EXIT_SUCCESS;
}
