#include <curl/curl.h>
#include <route4me.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

enum upload_mode { BATCH, UPLOADED_ID, UPLOADED_FILE, PREVIEW };
static enum upload_mode mode;
static const char *expected_url, *alternate_url, *expected_body, *expected_file;
static const char *url, *body, *custom_method;
static curl_mime *mime;
static struct curl_slist *headers;
static curl_write_callback write_response;
static void *response_data;
static int post, names, files, transfers, mismatched;
static long post_field_size;

static void expect(enum upload_mode next, const char *endpoint, const char *payload)
{
    mode = next;
    expected_url = endpoint;
    alternate_url = NULL;
    post_field_size = -1;
    expected_body = payload;
    url = body = custom_method = NULL;
    write_response = NULL;
    response_data = NULL;
    post = names = files = transfers = mismatched = 0;
}

CURLcode __real_curl_mime_name(curl_mimepart *, const char *);
CURLcode __wrap_curl_mime_name(curl_mimepart *part, const char *name)
{
    ++names;
    if (!name || strcmp(name, "strFilename"))
        mismatched = 1;
    return __real_curl_mime_name(part, name);
}

CURLcode __real_curl_mime_filedata(curl_mimepart *, const char *);
CURLcode __wrap_curl_mime_filedata(curl_mimepart *part, const char *file)
{
    ++files;
    if (!file || !expected_file || strcmp(file, expected_file))
        mismatched = 1;
    return __real_curl_mime_filedata(part, file);
}

CURLcode __wrap_curl_easy_setopt(CURL *handle, CURLoption option, ...)
{
    (void)handle;
    va_list args;
    va_start(args, option);
    switch (option) {
        case CURLOPT_URL: url = va_arg(args, const char *); break;
        case CURLOPT_CUSTOMREQUEST: custom_method = va_arg(args, const char *); break;
        case CURLOPT_POST: post = va_arg(args, long) == 1; break;
        case CURLOPT_POSTFIELDS: body = va_arg(args, const char *); break;
        case CURLOPT_POSTFIELDSIZE: post_field_size = va_arg(args, long); break;
        case CURLOPT_HTTPHEADER: headers = va_arg(args, struct curl_slist *); break;
        case CURLOPT_MIMEPOST: mime = va_arg(args, curl_mime *); break;
        case CURLOPT_WRITEFUNCTION: write_response = va_arg(args, curl_write_callback); break;
        case CURLOPT_WRITEDATA: response_data = va_arg(args, void *); break;
        default: break;
    }
    va_end(args);
    return CURLE_OK;
}

CURLcode __wrap_curl_easy_perform(CURL *handle)
{
    (void)handle;
    ++transfers;
    if (!url || !expected_url || (strcmp(url, expected_url) && (!alternate_url || strcmp(url, alternate_url))) ||
        custom_method || post != (mode != PREVIEW))
        mismatched = 1;
    if (mode == UPLOADED_ID && post_field_size != 0)
        mismatched = 1;
    if (expected_body ? (!body || strcmp(body, expected_body)) : body != NULL)
        mismatched = 1;
    if (mode == UPLOADED_FILE) {
        if (!mime || names != 1 || files != 1)
            mismatched = 1;
    } else if (mime || names || files) {
        mismatched = 1;
    }
    if (mode == BATCH) {
        if (!headers || !headers->data || strcmp(headers->data, "Content-Type: application/json"))
            mismatched = 1;
    } else if (headers) {
        mismatched = 1;
    }
    char response[] = "{\"status\":true}\n";
    if (!write_response || write_response(response, 1, sizeof(response) - 1, response_data) != sizeof(response) - 1)
        mismatched = 1;
    return CURLE_OK;
}

static int captured(void)
{
    return transfers == 1 && !mismatched && headers == NULL && mime == NULL &&
           getJSONResponse() != NULL;
}

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "Geocoding upload check failed at line %d: %s\n", __LINE__, #condition); \
        result = 1; \
        goto done; \
    } \
} while (0)

int main(int argc, char **argv)
{
    if (argc != 2)
        return 1;
    expected_file = argv[1];
    const char rows[] = "{ \"rows\": [{\"address\":\"Main Street\"}] }";
    const char *geocode = "https://api.route4me.com/actions/upload/csv-xls-geocode.php?api_key=offline&strUploadID=a%2Fb%20%26%20c";
    const char *geocode_alternate = "https://api.route4me.com/actions/upload/csv-xls-geocode.php?strUploadID=a%2Fb%20%26%20c&api_key=offline";
    char key[] = "offline";
    int result = 0;
    init(key, 0);

    expect(BATCH, "https://api.route4me.com/actions/upload/json-geocode.php?api_key=offline", rows);
    CHECK(upload_addresses_for_geocoding(rows) == 0 && captured());

    expect(UPLOADED_ID, geocode, NULL);
    alternate_url = geocode_alternate;
    CHECK(geocode_uploaded_file("a/b & c", NULL) == 0 && captured());

    expect(UPLOADED_FILE, geocode, NULL);
    alternate_url = geocode_alternate;
    CHECK(geocode_uploaded_file("a/b & c", expected_file) == 0 && captured());

    expect(PREVIEW, "https://www.route4me.com/actions/upload/csv-xls-preview.php?"
           "api_key=offline&strUploadID=demo&format=json", NULL);
    CHECK(preview_file("demo", "json") == 0 && captured());

    expect(BATCH, NULL, NULL);
    CHECK(upload_addresses_for_geocoding(NULL) == ERR_PARAM && upload_addresses_for_geocoding("") == ERR_PARAM);
    CHECK(geocode_uploaded_file(NULL, NULL) == ERR_PARAM && geocode_uploaded_file("", NULL) == ERR_PARAM);
    CHECK(geocode_uploaded_file("demo", "") == ERR_PARAM);
    CHECK(transfers == 0 && names == 0 && files == 0);
done:
    cleanUp();
    return result;
}
