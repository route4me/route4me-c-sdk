#define _POSIX_C_SOURCE 200809L
#include <curl/curl.h>
#include <route4me.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define KEY "?api_key=off+%26line"
#define UPLOAD "https://wh.route4me.com/modules/api/v5.0/team/files" KEY
#define GEOFENCE "https://api.route4me.com/actions/myAccount_settings_action.php" KEY
#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "Account form check failed at line %d: %s\n", __LINE__, #expr); \
    result = 1; goto done; \
} } while (0)

static const char upload_bytes[] = {'\0','b',(char)0xff,'\n'};
static const char header_bytes[] = "HTTP/1.1 200 OK\r\nContent-Disposition: attachment; filename=result.txt\r\n\r\n";
static const char *endpoint, *reply, *expected_path, *expected_filename, *url;
static const char *names[3], *values[3];
static int parts, index_seen, calls, mismatch;
static size_t reply_size;
static long status;
static CURLcode transfer_code;
static void *body_target, *header_target;
static curl_write_callback write_body, write_headers;
static struct curl_slist *headers;
static curl_mime *form;

static void expect(const char *target, long code, const char *response)
{
    endpoint = target;
    status = code;
    reply = response;
    reply_size = strlen(response);
    transfer_code = CURLE_OK;
    expected_path = expected_filename = NULL;
    parts = index_seen = calls = mismatch = 0;
}

static void upload(const char *path, const char *filename, const char *tags, long code, const char *response)
{
    expect(UPLOAD, code, response);
    expected_path = path;
    expected_filename = filename;
    names[0] = "upload_file";
    names[1] = "tags";
    values[0] = NULL;
    values[1] = tags;
    parts = tags ? 2 : 1;
}

static void geofence(const char *type, const char *size, const char *time_on_site, long code, const char *response)
{
    expect(GEOFENCE, code, response);
    names[0] = "geofence_type"; names[1] = "geofence_size"; names[2] = "geofence_time_on_site";
    values[0] = type; values[1] = size; values[2] = time_on_site;
    parts = 3;
}

CURLcode __wrap_curl_mime_name(curl_mimepart *part, const char *name)
{
    if (!part || index_seen >= parts || strcmp(name, names[index_seen]))
        mismatch = 1;
    ++index_seen;
    return CURLE_OK;
}

CURLcode __wrap_curl_mime_data(curl_mimepart *part, const char *value, size_t size)
{
    int i = index_seen - 1;
    if (!part || i < 0 || i >= parts || !values[i] || size != CURL_ZERO_TERMINATED || strcmp(value, values[i]))
        mismatch = 1;
    return CURLE_OK;
}

static int file_seen, name_seen, type_seen;
CURLcode __wrap_curl_mime_filedata(curl_mimepart *part, const char *path)
{
    ++file_seen;
    if (!part || index_seen != 1 || !expected_path || strcmp(expected_path, path))
        mismatch = 1;
    if (expected_path && expected_path[0] == '/') {
        FILE *file = fopen(path, "rb");
        char actual[sizeof(upload_bytes) + 1];
        if (!file || fread(actual, 1, sizeof(actual), file) != sizeof(upload_bytes) ||
            memcmp(actual, upload_bytes, sizeof(upload_bytes)))
            mismatch = 1;
        if (file) fclose(file);
    }
    return CURLE_OK;
}

CURLcode __wrap_curl_mime_filename(curl_mimepart *part, const char *filename)
{
    ++name_seen;
    if (!part || !expected_filename || strcmp(expected_filename, filename))
        mismatch = 1;
    return CURLE_OK;
}

CURLcode __wrap_curl_mime_type(curl_mimepart *part, const char *type)
{
    ++type_seen;
    if (!part || !expected_path || strcmp(type, "application/octet-stream"))
        mismatch = 1;
    return CURLE_OK;
}

void __real_curl_easy_reset(CURL *handle);
void __wrap_curl_easy_reset(CURL *handle)
{
    __real_curl_easy_reset(handle);
    url = NULL;
    headers = NULL;
    form = NULL;
    write_body = write_headers = NULL;
    body_target = header_target = NULL;
}

CURLcode __wrap_curl_easy_setopt(CURL *handle, CURLoption option, ...)
{
    (void)handle;
    va_list args;
    va_start(args, option);
    switch (option) {
        case CURLOPT_URL: url = va_arg(args, const char *); break;
        case CURLOPT_WRITEFUNCTION: write_body = va_arg(args, curl_write_callback); break;
        case CURLOPT_WRITEDATA: body_target = va_arg(args, void *); break;
        case CURLOPT_HEADERFUNCTION: write_headers = va_arg(args, curl_write_callback); break;
        case CURLOPT_HEADERDATA: header_target = va_arg(args, void *); break;
        case CURLOPT_HTTPHEADER: headers = va_arg(args, struct curl_slist *); break;
        case CURLOPT_MIMEPOST: form = va_arg(args, curl_mime *); break;
        case CURLOPT_FOLLOWLOCATION: if (va_arg(args, long)) mismatch = 1; break;
        case CURLOPT_CUSTOMREQUEST:
        case CURLOPT_POSTFIELDS: mismatch = 1; break;
        default: break;
    }
    va_end(args);
    return CURLE_OK;
}

CURLcode __wrap_curl_easy_perform(CURL *handle)
{
    (void)handle;
    ++calls;
    int file = expected_path != NULL;
    if (!url || !endpoint || strcmp(url, endpoint) || !form || parts != index_seen ||
        file_seen != file || name_seen != file || type_seen != file ||
        (file ? !headers || strcmp(headers->data, "Accept: application/json") || headers->next : headers != NULL))
        mismatch = 1;
    file_seen = name_seen = type_seen = 0;
    if (!write_headers || write_headers((char *)header_bytes, 1, sizeof(header_bytes) - 1, header_target) != sizeof(header_bytes) - 1 ||
        (reply_size && (!write_body || write_body((char *)reply, 1, reply_size, body_target) != reply_size)))
        mismatch = 1;
    return transfer_code;
}

CURLcode __wrap_curl_easy_getinfo(CURL *handle, CURLINFO info, ...)
{
    (void)handle;
    if (info != CURLINFO_RESPONSE_CODE)
        return CURLE_UNKNOWN_OPTION;
    va_list args;
    va_start(args, info);
    *va_arg(args, long *) = status;
    va_end(args);
    return CURLE_OK;
}

static int matched(const struct AccountHttpResponse *response)
{
    return calls == 1 && !mismatch && response->status == status && response->headers_size == sizeof(header_bytes) - 1 &&
           !memcmp(response->headers, header_bytes, response->headers_size) && response->body_size == reply_size &&
           (!reply_size || !memcmp(response->body, reply, reply_size));
}

int __real_main(int argc, char **argv);

int __wrap_main(void)
{
    int result = 0, initialized = 1;
    struct AccountHttpResponse response = {0};
    const char binary[] = {'o','k',0,(char)0xfe,0};
    char key[] = "off &line", no_key[] = "";
    char path[] = "/tmp/r4m-team-upload-XXXXXX";
    const char *filename = strrchr(path, '/') + 1;
    int fd = mkstemp(path);
    init(key, 0);
    CHECK(fd >= 0 && write(fd, upload_bytes, sizeof(upload_bytes)) == sizeof(upload_bytes));
    close(fd); fd = -1;
    upload(path, filename, NULL, 200, "\"Accepted\"");
    CHECK(upload_team_file_v5(path, NULL, &response) == 0 && matched(&response));
    upload(path, filename, "\"Accepted\"", 200, "another");
    CHECK(upload_team_file_v5(path, response.body, &response) == 0 && matched(&response));
    upload(path, filename, "", 200, "{\"id\":17,\"is_finished\":false,\"future\":null}");
    CHECK(upload_team_file_v5(path, "", &response) == 0 && matched(&response));
    upload("folder\\nested\\sample.bin", "sample.bin", "xlsx & csv", 200, binary);
    reply_size = sizeof(binary) - 1;
    CHECK(upload_team_file_v5(expected_path, "xlsx & csv", &response) == 0 && matched(&response));
    upload(path, filename, NULL, 302, "moved");
    CHECK(upload_team_file_v5(path, NULL, &response) == ERR_CURL_RESP && matched(&response));
    upload(path, filename, NULL, 201, "created");
    CHECK(upload_team_file_v5(path, NULL, &response) == ERR_CURL_RESP && matched(&response));
    upload(path, filename, NULL, 200, "partial");
    transfer_code = CURLE_PARTIAL_FILE;
    CHECK(upload_team_file_v5(path, NULL, &response) == ERR_CURL_RESP && matched(&response));
    geofence("circle", "0030", "21", 200, binary);
    reply_size = sizeof(binary) - 1;
    CHECK(update_account_geofence_settings("circle", "0030", "21", &response) == 0 && matched(&response));
    geofence("", "", "0", 200, "");
    CHECK(update_account_geofence_settings("", "", "0", &response) == 0 && matched(&response));
    geofence("custom & type", "0", "0", 422, "validation");
    CHECK(update_account_geofence_settings("custom & type", "0", "0", &response) == ERR_CURL_RESP && matched(&response));
    geofence("circle", "30", "21", 200, "partial");
    transfer_code = CURLE_PARTIAL_FILE;
    CHECK(update_account_geofence_settings("circle", "30", "21", &response) == ERR_CURL_RESP && matched(&response));
    geofence("circle", "30", "21", 200, "ok");
    CHECK(update_account_geofence_settings("circle", "30", "21", &response) == 0 && matched(&response));
    expect(NULL, 0, "");
    CHECK(upload_team_file_v5("", NULL, &response) == ERR_PARAM && !response.status && !response.body && !response.headers);
    CHECK(upload_team_file_v5("folder/..", NULL, &response) == ERR_PARAM);
    CHECK(upload_team_file_v5("folder/", NULL, &response) == ERR_PARAM);
    CHECK(upload_team_file_v5("bad\nname", NULL, &response) == ERR_PARAM);
    CHECK(update_account_geofence_settings(NULL, "30", "21", &response) == ERR_PARAM && !calls);
    cleanUp();
    init(no_key, 0);
    CHECK(upload_team_file_v5(path, NULL, &response) == ERR_PARAM);
    CHECK(update_account_geofence_settings("", "", "", &response) == ERR_PARAM && !calls);
    cleanUp();
    initialized = 0;
    CHECK(!setenv("ROUTE4ME_API_KEY", key, 1));
    char *upload_args[] = {"AccountForms", "upload", path, "file tags", NULL};
    upload(path, filename, "file tags", 200, "{\"id\":4}");
    CHECK(__real_main(4, upload_args) == EXIT_SUCCESS && calls == 1 && !mismatch);
    char *settings_args[] = {"AccountForms", "geofence", "circle", "0030", "21", NULL};
    geofence("circle", "0030", "21", 200, "configured");
    CHECK(__real_main(5, settings_args) == EXIT_SUCCESS && calls == 1 && !mismatch);
done:
    if (fd >= 0) close(fd);
    unlink(path);
    free_account_http_response(&response);
    if (initialized) cleanUp();
    return result;
}
