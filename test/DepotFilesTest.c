#define _POSIX_C_SOURCE 200809L
#include <curl/curl.h>
#include <route4me.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define CHECK(test) do { if (!(test)) { \
    fprintf(stderr, "Depot file check failed at line %d: %s\n", __LINE__, #test); \
    exit(EXIT_FAILURE); \
} } while (0)
#define BASE "https://apps.route4me.com/depots"

static const char *url, *expected_url;
static curl_write_callback write_body, write_header;
static void *body_data, *header_data;
static int transfers;
static long http_status;
static CURLcode completion;
static const char first_header[] = "Content-Disposition: attachment; filename=example.dat\r\n";
static const char second_header[] = "X-Example: extra\r\n";
static const char bytes[] = {'a', 0, 'b', '\n'};
static size_t body_size;
static const char *const *field_names, *const *field_values;
static size_t field_count, fields_seen;
static int put, mime;
static int expect_multipart_post;
static const char territory_url[] = "https://route4me.com/depot.php/territory/api/v1.0/territory/?api_key=off%26line";

CURLcode __real_curl_mime_name(curl_mimepart *, const char *);
CURLcode __real_curl_mime_data(curl_mimepart *, const char *, size_t);

CURLcode __wrap_curl_mime_name(curl_mimepart *part, const char *name)
{
    CHECK(fields_seen < field_count && !strcmp(name, field_names[fields_seen]));
    return __real_curl_mime_name(part, name);
}

CURLcode __wrap_curl_mime_data(curl_mimepart *part, const char *value, size_t length)
{
    CHECK(fields_seen < field_count && length == CURL_ZERO_TERMINATED && !strcmp(value, field_values[fields_seen]));
    ++fields_seen;
    return __real_curl_mime_data(part, value, length);
}

static void expect(const char *target, long status, size_t size, CURLcode code)
{
    expected_url = target;
    http_status = status;
    body_size = size;
    completion = code;
    transfers = put = mime = expect_multipart_post = 0;
    fields_seen = field_count = 0;
    url = NULL;
    write_body = write_header = NULL;
    body_data = header_data = NULL;
}

static void expect_territory(const char *vendors, const char *stores, long status, size_t size, CURLcode code)
{
    static const char *const names[] = {"vendors", "stores"};
    static const char *values[2];
    expect(territory_url, status, size, code);
    expect_multipart_post = 1;
    values[0] = vendors;
    values[1] = stores;
    field_names = names;
    field_values = values;
    field_count = stores ? 2 : 1;
}

CURLcode __wrap_curl_easy_setopt(CURL *handle, CURLoption option, ...)
{
    (void)handle;
    va_list args;
    va_start(args, option);
    switch (option) {
        case CURLOPT_URL: url = va_arg(args, const char *); break;
        case CURLOPT_WRITEFUNCTION: write_body = va_arg(args, curl_write_callback); break;
        case CURLOPT_WRITEDATA: body_data = va_arg(args, void *); break;
        case CURLOPT_HEADERFUNCTION: write_header = va_arg(args, curl_write_callback); break;
        case CURLOPT_HEADERDATA: header_data = va_arg(args, void *); break;
        case CURLOPT_HTTPHEADER: CHECK(!va_arg(args, struct curl_slist *)); break;
        case CURLOPT_FOLLOWLOCATION: case CURLOPT_VERBOSE: CHECK(!va_arg(args, long)); break;
        case CURLOPT_CUSTOMREQUEST: CHECK(!strcmp(va_arg(args, const char *), "PUT")); put = 1; break;
        case CURLOPT_MIMEPOST: mime = va_arg(args, curl_mime *) != NULL; break;
        case CURLOPT_POST: case CURLOPT_POSTFIELDS: CHECK(0); break;
        default: break;
    }
    va_end(args);
    return CURLE_OK;
}

CURLcode __wrap_curl_easy_perform(CURL *handle)
{
    (void)handle;
    CHECK(++transfers == 1 && expected_url && url && !strcmp(url, expected_url));
    CHECK(write_header && write_body && header_data && body_data);
    CHECK(put == (field_count != 0 && !expect_multipart_post));
    CHECK(mime == (field_count != 0) && fields_seen == field_count);
    CHECK(write_header((char *)first_header, 1, sizeof(first_header) - 1, header_data) == sizeof(first_header) - 1);
    CHECK(write_header((char *)second_header, 1, sizeof(second_header) - 1, header_data) == sizeof(second_header) - 1);
    if (body_size) {
        CHECK(write_body((char *)bytes, 1, 1, body_data) == 1);
        CHECK(write_body((char *)bytes + 1, 1, body_size - 1, body_data) == body_size - 1);
    }
    return completion;
}

CURLcode __wrap_curl_easy_getinfo(CURL *handle, CURLINFO info, ...)
{
    (void)handle;
    CHECK(info == CURLINFO_RESPONSE_CODE);
    va_list args;
    va_start(args, info);
    *va_arg(args, long *) = http_status;
    va_end(args);
    return CURLE_OK;
}

int __real_main(int argc, char **argv);

static void test_territory(struct DepotHttpResponse *response)
{
    const char *vendors = "  007,\xe9\x9b\xaa & +%  ";
    const char *stores = "@literal\r\n  second,\xe9\x9b\xaa  ";
    expect_territory(vendors, stores, 201, sizeof(bytes), CURLE_OK);
    CHECK(create_legacy_depot_territory(vendors, stores, response) == 0 && transfers == 1);
    CHECK(response->status == 201 && response->body_size == sizeof(bytes));
    CHECK(!memcmp(response->body, bytes, sizeof(bytes)) && response->headers_size == sizeof(first_header) + sizeof(second_header) - 2);
    CHECK(!memcmp(response->headers, first_header, sizeof(first_header) - 1));
    /* The previous response supplies the next input and starts with "a\0". */
    expect_territory("a", NULL, 204, 0, CURLE_OK);
    CHECK(create_legacy_depot_territory(response->body, NULL, response) == 0 && transfers == 1);
    CHECK(response->status == 204 && !response->body_size);
    expect_territory(vendors, "", 202, 0, CURLE_OK);
    CHECK(create_legacy_depot_territory(vendors, "", response) == 0 && transfers == 1);
    const long failures[] = {307, 422, 503};
    for (size_t i = 0; i < sizeof(failures) / sizeof(failures[0]); ++i) {
        expect_territory(vendors, stores, failures[i], sizeof(bytes), CURLE_OK);
        CHECK(create_legacy_depot_territory(vendors, stores, response) == ERR_CURL_RESP && transfers == 1);
        CHECK(response->status == failures[i] && response->body_size == sizeof(bytes) && !memcmp(response->body, bytes, sizeof(bytes)));
    }
    expect_territory(vendors, NULL, 200, 2, CURLE_PARTIAL_FILE);
    CHECK(create_legacy_depot_territory(vendors, NULL, response) == ERR_CURL_RESP && transfers == 1 && response->body_size == 2);
    expect(NULL, 0, 0, CURLE_OK);
    CHECK(create_legacy_depot_territory(NULL, stores, response) == ERR_PARAM);
    CHECK(create_legacy_depot_territory(" \t\r\n", NULL, response) == ERR_PARAM);
    CHECK(create_legacy_depot_territory(vendors, stores, NULL) == ERR_PARAM && !transfers);
    CHECK(!response->body && !response->headers && !response->status);
}

int __wrap_main(void)
{
    char key[] = "off&line";
    const char *view = BASE "/api/v0.1/job/view/job%2F1%20%26";
    const char *download = BASE "/api/v0.1/job/download/job%2F1%20%26";
    const char *channel = BASE "/api/v0.1/channel/";
    struct DepotHttpResponse response = {0};
    init(key, 0);
    expect(view, 200, sizeof(bytes), CURLE_OK);
    CHECK(view_depot_job("job/1 &", &response) == 0 && transfers == 1);
    CHECK(response.status == 200 && response.body_size == sizeof(bytes) && !memcmp(response.body, bytes, sizeof(bytes)));
    CHECK(response.headers_size == sizeof(first_header) + sizeof(second_header) - 2);
    CHECK(!memcmp(response.headers, first_header, sizeof(first_header) - 1));
    CHECK(!memcmp(response.headers + sizeof(first_header) - 1, second_header, sizeof(second_header) - 1));
    expect(download, 302, sizeof(bytes), CURLE_OK);
    CHECK(download_depot_job("job/1 &", &response) == ERR_CURL_RESP && transfers == 1);
    CHECK(response.status == 302 && response.body_size == sizeof(bytes) && !memcmp(response.body, bytes, sizeof(bytes)));
    expect(channel, 200, 2, CURLE_PARTIAL_FILE);
    CHECK(get_depot_channel(&response) == ERR_CURL_RESP && transfers == 1 && response.body_size == 2);
    CHECK(!memcmp(response.body, bytes, 2) && response.headers_size && response.status == 200);
    expect(BASE "/territory/api/v1.0/territory/?api_key=off%26line&page=18446744073709551615", 204, 0, CURLE_OK);
    CHECK(list_depot_territories(UINT64_MAX, &response) == 0 && transfers == 1 && response.status == 204 && !response.body_size);
    const char *job_names[] = {"api_key", "fuel_cost_per_gallon", "miles_per_gallon"};
    const char *job_values[] = {"off&line", "2.50", ""};
    struct DepotJobUpdate job_settings = {"2.50", NULL, ""};
    expect(BASE "/api/v0.1/job/j%2F7", 202, sizeof(bytes), CURLE_OK);
    field_names = job_names;
    field_values = job_values;
    field_count = 3;
    CHECK(update_depot_job("j/7", &job_settings, &response) == 0 && transfers == 1 && response.body_size == sizeof(bytes));
    const char *depot_names[] = {"api_key", "name", "cost_per_driver_per_hour", "onetime_fee", "recurring_fee"};
    const char *depot_values[] = {"off&line", "West & North", "17.25", "", "4"};
    struct DepotUpdate settings = {"West & North", "17.25", NULL, "", "4"};
    expect(BASE "/api/v0.1/depot/d%2B7", 422, sizeof(bytes), CURLE_OK);
    field_names = depot_names;
    field_values = depot_values;
    field_count = 5;
    CHECK(update_depot("d+7", &settings, &response) == ERR_CURL_RESP && transfers == 1 && response.status == 422);
    CHECK(response.body_size == sizeof(bytes) && !memcmp(response.body, bytes, sizeof(bytes)));
    expect(NULL, 0, 0, CURLE_OK);
    CHECK(update_depot("d", NULL, &response) == ERR_PARAM && !transfers);
    CHECK(view_depot_job("..", &response) == ERR_PARAM && !response.body && !response.headers && !response.status);
    CHECK(download_depot_job("", &response) == ERR_PARAM && get_depot_channel(NULL) == ERR_PARAM && !transfers);
    test_territory(&response);
    free_depot_http_response(&response);
    free_depot_http_response(&response);
    cleanUp();

    char output[] = "depot-output-XXXXXX";
    int fd = mkstemp(output);
    CHECK(fd >= 0 && close(fd) == 0);
    char *args[] = {"DepotFiles", "download", "job/1 &", output, NULL};
    CHECK(unsetenv("ROUTE4ME_API_KEY") == 0);
    expect(download, 200, sizeof(bytes), CURLE_OK);
    CHECK(__real_main(4, args) == EXIT_SUCCESS && transfers == 1);
    FILE *file = fopen(output, "rb");
    char copy[sizeof(bytes) + 1];
    CHECK(file && fread(copy, 1, sizeof(copy), file) == sizeof(bytes) && !memcmp(copy, bytes, sizeof(bytes)));
    CHECK(fclose(file) == 0 && unlink(output) == 0);
    args[1] = "territories";
    args[2] = "0";
    expect(NULL, 0, 0, CURLE_OK);
    CHECK(__real_main(4, args) == EXIT_FAILURE && !transfers);
    char *create[] = {"DepotFiles", "create-territory", "vendor text", "stores text", output, NULL};
    CHECK(__real_main(5, create) == EXIT_FAILURE && !transfers);
    CHECK(setenv("ROUTE4ME_API_KEY", "off&line", 1) == 0);
    expect_territory(create[2], create[3], 201, sizeof(bytes), CURLE_OK);
    CHECK(__real_main(5, create) == EXIT_SUCCESS && transfers == 1);
    file = fopen(output, "rb");
    CHECK(file && fread(copy, 1, sizeof(copy), file) == sizeof(bytes) && !memcmp(copy, bytes, sizeof(bytes)));
    CHECK(fclose(file) == 0 && unlink(output) == 0);
    return EXIT_SUCCESS;
}
