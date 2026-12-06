#define _POSIX_C_SOURCE 200809L
#include <curl/curl.h>
#include <route4me.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define API "https://oa.route4me.com/api/v1/user/"
#define KEY "?api_key=off%26line"
#define PARTICIPANT API "participants/p%2F1/telematics-connection"
#define RECORD PARTICIPANT "/c%20%26%2F" KEY
#define LIST API "telematics-connections" KEY
#define PLAIN API "participants/plain" KEY
#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "OA telematics check failed at line %d: %s\n", __LINE__, #expr); \
    result = 1; goto done; \
} } while (0)

static const char *expected_url, *verb, *payload, *reply, *url, *method, *body;
static const char *form_values[3];
static const char *field_names[] = {"start", "length", "draw"};
static struct curl_slist *headers;
static curl_mime *form;
static curl_mimepart *part;
static curl_write_callback writer;
static void *writer_data;
static long code;
static int mime, count, calls, mismatch;

static void expect(const char *endpoint, const char *v, const char *data, long status, const char *response)
{
    expected_url = endpoint;
    verb = v;
    payload = data;
    code = status;
    reply = response;
    url = body = NULL;
    method = "GET";
    writer = NULL;
    writer_data = NULL;
    mime = count = calls = mismatch = 0;
}

static void expect_draw(const char *endpoint, const char *s, const char *n, const char *d, long status, const char *response)
{
    expect(endpoint, "POST", NULL, status, response);
    mime = 1;
    form_values[0] = s;
    form_values[1] = n;
    form_values[2] = d;
}

CURLcode __wrap_curl_mime_name(curl_mimepart *p, const char *name)
{
    if (!mime || count >= 3 || part || strcmp(field_names[count], name))
        mismatch = 1;
    part = p;
    return CURLE_OK;
}

CURLcode __wrap_curl_mime_data(curl_mimepart *p, const char *value, size_t size)
{
    if (!mime || count >= 3 || p != part || size != CURL_ZERO_TERMINATED || strcmp(value, form_values[count]))
        mismatch = 1;
    part = NULL;
    ++count;
    return CURLE_OK;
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
        case CURLOPT_MIMEPOST: form = va_arg(args, curl_mime *); break;
        case CURLOPT_WRITEFUNCTION: writer = va_arg(args, curl_write_callback); break;
        case CURLOPT_WRITEDATA: writer_data = va_arg(args, void *); break;
        default: break;
    }
    va_end(args);
    return CURLE_OK;
}

CURLcode __wrap_curl_easy_getinfo(CURL *handle, CURLINFO info, ...)
{
    (void)handle;
    if (info != CURLINFO_RESPONSE_CODE)
        return CURLE_UNKNOWN_OPTION;
    va_list args;
    va_start(args, info);
    *va_arg(args, long *) = code;
    va_end(args);
    return CURLE_OK;
}

CURLcode __wrap_curl_easy_perform(CURL *handle)
{
    (void)handle;
    ++calls;
    if (!expected_url || !url || strcmp(expected_url, url) || !method || strcmp(verb, method) ||
        (payload ? !body || strcmp(payload, body) : body != NULL) || (form != NULL) != mime)
        mismatch = 1;
    int accept_json = 0, content = 0;
    for (struct curl_slist *h = headers; h; h = h->next) {
        if (!strcmp(h->data, "Accept: application/json")) ++accept_json;
        else if (!strcmp(h->data, "Content-Type: application/json")) ++content;
        else mismatch = 1;
    }
    if (accept_json != 1 || content != (payload || !strcmp(verb, "DELETE")) || count != (mime ? 3 : 0) || !writer)
        mismatch = 1;
    if (reply && *reply && writer && writer((char *)reply, 1, strlen(reply), writer_data) != strlen(reply))
        mismatch = 1;
    return CURLE_OK;
}

static int matched(void)
{
    return calls == 1 && !mismatch && !headers && !form;
}

int __real_main(int argc, char **argv);

/* Check both output streams. Connection replies can contain provider credentials even on success. */
static int run_cli(int argc, char **argv, int expected, const char *output)
{
    FILE *capture = tmpfile();
    if (!capture)
        return 0;
    fflush(stdout);
    fflush(stderr);
    int out = dup(STDOUT_FILENO), err = dup(STDERR_FILENO);
    int ok = out >= 0 && err >= 0 && dup2(fileno(capture), STDOUT_FILENO) >= 0 && dup2(fileno(capture), STDERR_FILENO) >= 0;
    if (ok)
        ok = __real_main(argc, argv) == expected;
    fflush(stdout);
    fflush(stderr);
    if (out >= 0) { dup2(out, STDOUT_FILENO); close(out); }
    if (err >= 0) { dup2(err, STDERR_FILENO); close(err); }
    char text[256];
    rewind(capture);
    size_t length = fread(text, 1, sizeof(text) - 1, capture);
    text[length] = '\0';
    ok = ok && feof(capture) && !strcmp(text, output);
    fclose(capture);
    return ok;
}

int __wrap_main(void)
{
    char key[] = "off&line", empty_key[] = "";
    const char create[] = "{ \"participant_user_id\":\"p/1\",\"name\":\"fleet\",\"vendor_id\":0,\"validate_remote_credentials\":false,\"future\":1 }\n";
    const char update[] = "{ \"name\":\"renamed\",\"unknown\":null }\n";
    const char record[] = "{\"data\":{\"name\":\"fleet\",\"api_key\":\"fixture-only\",\"new\":0},\"metadata\":{\"participant\":{}}}";
    const char removed[] = "{\"data\":null,\"metadata\":{\"user_id\":\"p/1\"}}";
    const char page[] = "{\"data\":[{\"password\":\"fixture-only\",\"credentials\":{\"new\":true}}],\"metadata\":{\"offset\":0,\"total\":1}}";
    const char drawn[] = "{\"data\":[{\"api_key\":\"fixture-only\"}],\"recordsTotal\":2,\"recordsFiltered\":1,\"draw\":7}";
    const char validation[] = "{\"error\":\"invalid\",\"message\":\"fixture-only\",\"details\":{\"name\":[\"required\"]}}";
    const char *pid = "p/1", *cid = "c &/";
    uint32_t offset = 0, limit = UINT32_MAX;
    FILE *request_file = NULL;
    int result = 0, initialized = 1;
    init(key, 0);

    expect(PARTICIPANT KEY, "POST", create, 201, record);
    CHECK(create_oa_participant_connection(pid, create) == 0 && matched() && !strcmp(getRawResponse(), record));
    expect(RECORD, "GET", NULL, 200, record);
    CHECK(get_oa_participant_connection(pid, cid) == 0 && matched() && json_object_object_get_ex(getJSONResponse(), "metadata", NULL));
    expect(RECORD, "PUT", update, 200, record);
    CHECK(update_oa_participant_connection(pid, cid, update) == 0 && matched());
    expect(RECORD, "DELETE", NULL, 200, removed);
    CHECK(delete_oa_participant_connection(pid, cid) == 0 && matched() && !strcmp(getRawResponse(), removed));
    expect(RECORD, "DELETE", NULL, 404, validation);
    CHECK(delete_oa_participant_connection(pid, cid) == ERR_CURL_RESP && matched() && !strcmp(getRawResponse(), validation));
    CHECK(json_object_object_get_ex(getJSONResponse(), "details", NULL));
    expect(PARTICIPANT KEY, "POST", "{}", 422, validation);
    CHECK(create_oa_participant_connection(pid, "{}") == ERR_CURL_RESP && matched() && json_object_object_get_ex(getJSONResponse(), "message", NULL));
    expect(RECORD, "PUT", "{}", 200, validation);
    CHECK(update_oa_participant_connection(pid, cid, "{}") == ERR_API && matched() && !strcmp(getRawResponse(), validation));
    expect(RECORD, "GET", NULL, 200, "{\"data\":false}");
    CHECK(get_oa_participant_connection(pid, cid) == ERR_JSON && matched() && !getJSONResponse());
    expect(RECORD, "GET", NULL, 200, record);
    CHECK(get_oa_participant_connection(pid, cid) == 0 && matched() && !getErrorCode());

    expect(LIST "&offset=0&limit=4294967295", "GET", NULL, 200, page);
    CHECK(list_oa_telematics_connections(&offset, &limit) == 0 && matched() && !strcmp(getRawResponse(), page));
    expect(LIST "&limit=4294967295", "GET", NULL, 200, page);
    CHECK(list_oa_telematics_connections(NULL, &limit) == 0 && matched());
    expect(LIST, "GET", NULL, 200, "{\"data\":[]}");
    CHECK(list_oa_telematics_connections(NULL, NULL) == 0 && matched());
    expect_draw(PLAIN, "0", "30", "7", 200, drawn);
    CHECK(draw_oa_user_directory(OA_DRAW_PLAIN_PARTICIPANTS, 0, 30, 7) == 0 && matched() && !strcmp(getRawResponse(), drawn));
    expect_draw(LIST, "4294967317", "-1", "7", 200, drawn);
    CHECK(draw_oa_user_directory(OA_DRAW_TELEMATICS_CONNECTIONS, INT64_C(4294967317), -1, 7) == 0 && matched());
    expect_draw(LIST, "1", "30", "7", 200, "{\"data\":[]}");
    CHECK(draw_oa_user_directory(OA_DRAW_TELEMATICS_CONNECTIONS, 1, 30, 7) == ERR_JSON && matched() && !getJSONResponse());
    expect_draw(LIST, "1", "30", "7", 422, validation);
    CHECK(draw_oa_user_directory(OA_DRAW_TELEMATICS_CONNECTIONS, 1, 30, 7) == ERR_CURL_RESP && matched() &&
          json_object_object_get_ex(getJSONResponse(), "details", NULL));
    expect(LIST, "GET", NULL, 200, "not JSON");
    CHECK(list_oa_telematics_connections(NULL, NULL) == ERR_JSON && matched());
    expect(NULL, "", NULL, 0, NULL);
    CHECK(get_oa_participant_connection("..", cid) == ERR_PARAM && get_oa_participant_connection(pid, " ") == ERR_PARAM);
    CHECK(create_oa_participant_connection("", "{}") == ERR_PARAM && create_oa_participant_connection(pid, "[]") == ERR_PARAM);
    CHECK(update_oa_participant_connection(pid, cid, "oops") == ERR_PARAM && delete_oa_participant_connection(pid, NULL) == ERR_PARAM);
    CHECK(draw_oa_user_directory((enum OaDirectoryDrawResource)70, 0, 1, 0) == ERR_PARAM && !calls);
    cleanUp();
    init(empty_key, 0);
    CHECK(get_oa_participant_connection(pid, cid) == ERR_PARAM && list_oa_telematics_connections(NULL, NULL) == ERR_PARAM);
    CHECK(draw_oa_user_directory(OA_DRAW_PLAIN_PARTICIPANTS, 0, 1, 0) == ERR_PARAM && !calls);
    cleanUp();
    initialized = 0;
    CHECK(!setenv("ROUTE4ME_API_KEY", key, 1));
    request_file = tmpfile();
    CHECK(request_file && fputs(update, request_file) >= 0 && !fflush(request_file));
    char file[64];
    snprintf(file, sizeof(file), "/proc/self/fd/%d", fileno(request_file));
    char *create_args[] = {"OaTelematicsConnections","create","p/1",file,NULL};
    expect(PARTICIPANT KEY, "POST", update, 201, record);
    CHECK(run_cli(4, create_args, EXIT_SUCCESS, "Connection received.\n") && matched());
    char *update_args[] = {"OaTelematicsConnections","update","p/1","c &/",file,NULL};
    expect(RECORD, "PUT", update, 200, record);
    CHECK(run_cli(5, update_args, EXIT_SUCCESS, "Connection received.\n") && matched());
    char *get_args[] = {"OaTelematicsConnections","get","p/1","c &/",NULL};
    expect(RECORD, "GET", NULL, 200, record);
    CHECK(run_cli(4, get_args, EXIT_SUCCESS, "Connection received.\n") && matched());
    get_args[1] = "delete";
    expect(RECORD, "DELETE", NULL, 200, removed);
    CHECK(run_cli(4, get_args, EXIT_SUCCESS, "Connection removed.\n") && matched());
    expect(RECORD, "DELETE", NULL, 404, validation);
    char error_output[80];
    snprintf(error_output, sizeof(error_output), "Directory request failed (SDK error %d).\n", ERR_CURL_RESP);
    CHECK(run_cli(4, get_args, EXIT_FAILURE, error_output) && matched());
    char *list_args[] = {"OaTelematicsConnections","list","0","100",NULL};
    expect(LIST "&offset=0&limit=100", "GET", NULL, 200, page);
    CHECK(run_cli(4, list_args, EXIT_SUCCESS, "1 record returned.\n") && matched());
    char *draw_args[] = {"OaTelematicsConnections","draw-participants","0","30","7",NULL};
    expect_draw(PLAIN, "0", "30", "7", 200, drawn);
    CHECK(run_cli(5, draw_args, EXIT_SUCCESS, "1 record returned.\n") && matched());
    draw_args[1] = "draw-connections";
    expect_draw(LIST, "0", "30", "7", 200, drawn);
    CHECK(run_cli(5, draw_args, EXIT_SUCCESS, "1 record returned.\n") && matched());
done:
    if (request_file)
        fclose(request_file);
    if (initialized)
        cleanUp();
    return result;
}
