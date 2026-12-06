#define _POSIX_C_SOURCE 200809L
#include <curl/curl.h>
#include <route4me.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "Depot simulation check failed at line %d: %s\n", __LINE__, #expr); \
    exit(EXIT_FAILURE); \
} } while (0)

static const char csv1[] = "depot,lat\r\nX,1\r\n";
static const char csv2[] = {'A', ',', 0, 'B', '\n'};
static const char reply[] = "{\"result\":{\"job_id\":\"test-job\"}}";
static const char *expected_names[] = {"api_key", "name", "fuel", "depots", "locations"};
static const char *expected_values[] = {"offline", "Sample", "", csv1, csv2};
static size_t field, parts, filenames, types;
static const char *url;
static int calls, mime;
static curl_write_callback body_writer, header_writer;
static void *body_data, *header_data;
static long status = 201;

CURLcode __real_curl_mime_name(curl_mimepart *, const char *);
CURLcode __real_curl_mime_filename(curl_mimepart *, const char *);
CURLcode __real_curl_mime_type(curl_mimepart *, const char *);
CURLcode __real_curl_mime_data(curl_mimepart *, const char *, size_t);

CURLcode __wrap_curl_mime_name(curl_mimepart *p, const char *name)
{
    field = parts++;
    CHECK(field < 5 && !strcmp(name, expected_names[field]));
    return __real_curl_mime_name(p, name);
}

CURLcode __wrap_curl_mime_filename(curl_mimepart *p, const char *name)
{
    CHECK(field >= 3 && !strcmp(name, field == 3 ? "depots.csv" : "stops.csv"));
    ++filenames;
    return __real_curl_mime_filename(p, name);
}

CURLcode __wrap_curl_mime_type(curl_mimepart *p, const char *type)
{
    CHECK(field >= 3 && !strcmp(type, "application/octet-stream"));
    ++types;
    return __real_curl_mime_type(p, type);
}

CURLcode __wrap_curl_mime_data(curl_mimepart *p, const char *data, size_t n)
{
    size_t size = field == 4 ? sizeof(csv2) : strlen(expected_values[field]);
    CHECK((n == CURL_ZERO_TERMINATED ? strlen(data) : n) == size && !memcmp(data, expected_values[field], size));
    return __real_curl_mime_data(p, data, n);
}

CURLcode __wrap_curl_easy_setopt(CURL *handle, CURLoption option, ...)
{
    (void)handle;
    va_list args;
    va_start(args, option);
    switch (option) {
        case CURLOPT_URL: url = va_arg(args, const char *); break;
        case CURLOPT_MIMEPOST: mime = va_arg(args, curl_mime *) != NULL; break;
        case CURLOPT_WRITEFUNCTION: body_writer = va_arg(args, curl_write_callback); break;
        case CURLOPT_HEADERFUNCTION: header_writer = va_arg(args, curl_write_callback); break;
        case CURLOPT_WRITEDATA: body_data = va_arg(args, void *); break;
        case CURLOPT_HEADERDATA: header_data = va_arg(args, void *); break;
        case CURLOPT_POSTFIELDS: case CURLOPT_CUSTOMREQUEST: case CURLOPT_HTTPHEADER: CHECK(0); break;
        default: break;
    }
    va_end(args);
    return CURLE_OK;
}

CURLcode __wrap_curl_easy_perform(CURL *handle)
{
    (void)handle;
    CHECK(url && !strcmp(url, "https://apps.route4me.com/depots/api/v0.1/optimization/") && mime);
    CHECK(parts == 5 && filenames == 2 && types == 2 && body_writer && header_writer);
    ++calls;
    const char header[] = "Content-Type: application/json\r\n";
    CHECK(header_writer((char *)header, 1, sizeof(header) - 1, header_data) == sizeof(header) - 1);
    CHECK(body_writer((char *)reply, 1, sizeof(reply) - 1, body_data) == sizeof(reply) - 1);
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

static void write_input(const char *path, const char *bytes, size_t size)
{
    FILE *f = fopen(path, "wb");
    CHECK(f && fwrite(bytes, 1, size, f) == size && fclose(f) == 0);
}

int __real_main(int argc, char **argv);

int __wrap_main(void)
{
    char dir[] = "depot-simulation-XXXXXX";
    CHECK(mkdtemp(dir));
    char depots[96], locations[96], settings[96], output[96];
    snprintf(depots, sizeof(depots), "%s/depots.csv", dir);
    snprintf(locations, sizeof(locations), "%s/stops.csv", dir);
    snprintf(settings, sizeof(settings), "%s/settings.json", dir);
    snprintf(output, sizeof(output), "%s/response", dir);
    const char options[] = "{\"name\":\"Sample\",\"fuel\":\"\"}";
    write_input(depots, csv1, sizeof(csv1) - 1);
    write_input(locations, csv2, sizeof(csv2));
    write_input(settings, options, sizeof(options) - 1);
    CHECK(setenv("ROUTE4ME_API_KEY", "offline", 1) == 0);
    char *args[] = {"DepotFiles", "simulate", depots, locations, settings, output, NULL};
    CHECK(__real_main(6, args) == EXIT_SUCCESS && calls == 1);
    FILE *file = fopen(output, "rb");
    char bytes[sizeof(reply)];
    CHECK(file && fread(bytes, 1, sizeof(bytes), file) == sizeof(reply) - 1 && !memcmp(bytes, reply, sizeof(reply) - 1));
    CHECK(fclose(file) == 0);

    char key[] = "offline";
    init(key, 0);
    struct DepotHttpResponse response = {0};
    json_object *fields = json_tokener_parse(options);
    status = 422;
    parts = filenames = types = 0;
    CHECK(create_depot_simulation(depots, locations, fields, &response) == ERR_CURL_RESP && calls == 2);
    CHECK(response.status == 422 && response.body_size == sizeof(reply) - 1 && response.headers_size);
    CHECK(!memcmp(response.body, reply, response.body_size));
    parts = filenames = types = 0;
    CHECK(unlink(locations) == 0);
    CHECK(create_depot_simulation(depots, locations, fields, &response) == ERR_PARAM && calls == 2);
    CHECK(!response.body && !response.headers && !response.status);
    json_object_put(fields);
    fields = json_tokener_parse("{\"api_key\":\"override\"}");
    parts = filenames = types = 0;
    CHECK(create_depot_simulation(depots, locations, fields, &response) == ERR_PARAM && calls == 2);
    json_object_put(fields);
    free_depot_http_response(&response);
    cleanUp();
    CHECK(unlink(output) == 0 && unlink(settings) == 0 && unlink(depots) == 0 && rmdir(dir) == 0);
    return EXIT_SUCCESS;
}
