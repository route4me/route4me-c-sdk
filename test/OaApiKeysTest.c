#define _POSIX_C_SOURCE 200809L
#include <curl/curl.h>
#include <route4me.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define KEYS "https://oa.route4me.com/api/v1/api_keys"
#define QUERY "?api_key=offline%26query"

static const char *endpoint, *expected_token, *expected_body, *reply, *url, *body;
static long status;
static int transfers, mismatch, post;
static struct curl_slist *headers;
static curl_write_callback writer;
static void *writer_data;

static void expect(const char *path, const char *token, const char *json, const char *response, long code)
{
    endpoint = path;
    expected_token = token;
    expected_body = json;
    reply = response;
    status = code;
    url = body = NULL;
    headers = NULL;
    writer = NULL;
    writer_data = NULL;
    post = transfers = mismatch = 0;
}

CURLcode __wrap_curl_easy_setopt(CURL *easy, CURLoption option, ...)
{
    (void)easy;
    va_list args;
    va_start(args, option);
    switch (option) {
        case CURLOPT_URL: url = va_arg(args, const char *); break;
        case CURLOPT_POST: post = va_arg(args, long) != 0; break;
        case CURLOPT_POSTFIELDS: body = va_arg(args, const char *); break;
        case CURLOPT_HTTPHEADER: headers = va_arg(args, struct curl_slist *); break;
        case CURLOPT_WRITEFUNCTION: writer = va_arg(args, curl_write_callback); break;
        case CURLOPT_WRITEDATA: writer_data = va_arg(args, void *); break;
        case CURLOPT_VERBOSE:
        case CURLOPT_FOLLOWLOCATION: if (va_arg(args, long)) mismatch = 1; break;
        case CURLOPT_COOKIEFILE:
        case CURLOPT_COOKIEJAR:
        case CURLOPT_CUSTOMREQUEST: mismatch = 1; break;
        default: break;
    }
    va_end(args);
    return CURLE_OK;
}

CURLcode __wrap_curl_easy_getinfo(CURL *easy, CURLINFO info, ...)
{
    (void)easy;
    if (info != CURLINFO_RESPONSE_CODE)
        return CURLE_UNKNOWN_OPTION;
    va_list args;
    va_start(args, info);
    *va_arg(args, long *) = status;
    va_end(args);
    return CURLE_OK;
}

CURLcode __wrap_curl_easy_perform(CURL *easy)
{
    (void)easy;
    ++transfers;
    if (!url || !endpoint || strcmp(url, endpoint) || post != (expected_body != NULL) ||
        (expected_body ? (!body || strcmp(body, expected_body)) : body != NULL))
        mismatch = 1;
    int accept = 0, content = 0, token = 0;
    for (const struct curl_slist *h = headers; h; h = h->next) {
        if (!strcmp(h->data, "Accept: application/json"))
            ++accept;
        else if (!strcmp(h->data, "Content-Type: application/json"))
            ++content;
        else if (expected_token && !strncmp(h->data, "x-auth-token: ", 14) && !strcmp(h->data + 14, expected_token))
            ++token;
        else
            mismatch = 1;
    }
    if (accept != 1 || content != (expected_body != NULL) || token != (expected_token != NULL) ||
        !writer || writer((char *)reply, 1, strlen(reply), writer_data) != strlen(reply))
        mismatch = 1;
    return CURLE_OK;
}

static int matched(void)
{
    return transfers == 1 && !mismatch && !headers;
}

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr, "OA API key check failed at line %d\n", __LINE__); \
    result = 1; goto done; \
} } while (0)

int __real_main(int argc, char **argv);

int __wrap_main(void)
{
    int result = 0;
    char key[] = "offline&query", session_token[32];
    snprintf(session_token, sizeof(session_token), "offline-header-%u", 7U);
    const char rows[] = "{\"data\":[{\"api_key_id\":\"first\",\"private\":\"fixture-only\"},{\"api_key_id\":\"second\"}],"
                        "\"metadata\":{\"limit\":2,\"offset\":0},\"extra\":null}";
    const char created[] = "{\"data\":{\"api_key_id\":\"new\",\"is_active\":false,\"extra\":null}}";
    const char fields[] = "{ \"user_id\" : \"owner / 7\", \"extra\":false }\n";
    const int64_t zero = 0, maximum = INT64_MAX, minimum = INT64_MIN;
    json_object *data = NULL, *value = NULL;
    if (setenv("ROUTE4ME_OA_SESSION_TOKEN", session_token, 1) || setenv("ROUTE4ME_API_KEY", key, 1))
        return 1;
    char *list[] = {"OaApiKeys", "list", "token", "0", "2", NULL};
    expect(KEYS "?offset=0&limit=2", session_token, NULL, rows, 200);
    if (__real_main(5, list) != EXIT_SUCCESS || !matched())
        return 1;
    char *create[] = {"OaApiKeys", "create", "key", "owner", NULL};
    expect(KEYS QUERY, NULL, "{\"user_id\":\"owner\"}", created, 201);
    if (__real_main(4, create) != EXIT_SUCCESS || !matched())
        return 1;

    init(key, 1);
    expect(KEYS, session_token, NULL, rows, 200);
    CHECK(list_oa_api_keys(OA_API_KEY_SESSION_TOKEN, session_token, NULL, NULL) == 0 && matched() &&
          !strcmp(getRawResponse(), rows) && json_object_object_get_ex(getJSONResponse(), "data", &data) &&
          json_object_array_length(data) == 2 && json_object_object_get_ex(json_object_array_get_idx(data, 1), "api_key_id", &value) &&
          !strcmp(json_object_get_string(value), "second"));
    expect(KEYS QUERY "&offset=0&limit=9223372036854775807", NULL, NULL, "{\"data\":[]}", 200);
    CHECK(list_oa_api_keys(OA_API_KEY_QUERY, NULL, &zero, &maximum) == 0 && matched());
    expect(KEYS "?limit=-9223372036854775808", session_token, NULL, rows, 200);
    CHECK(list_oa_api_keys(OA_API_KEY_SESSION_TOKEN, session_token, NULL, &minimum) == 0 && matched());
    expect(KEYS QUERY "&offset=0", NULL, NULL, rows, 200);
    CHECK(list_oa_api_keys(OA_API_KEY_QUERY, NULL, &zero, NULL) == 0 && matched());
    expect(KEYS, session_token, fields, created, 201);
    CHECK(create_oa_api_key(OA_API_KEY_SESSION_TOKEN, session_token, fields) == 0 && matched() &&
          !strcmp(getRawResponse(), created) && json_object_object_get_ex(getJSONResponse(), "data", &data));
    expect(KEYS QUERY, NULL, "{}", created, 200);
    CHECK(create_oa_api_key(OA_API_KEY_QUERY, NULL, "{}") == 0 && matched());
    expect(KEYS, session_token, NULL, "{\"error\":\"test failure\"}", 200);
    CHECK(list_oa_api_keys(OA_API_KEY_SESSION_TOKEN, session_token, NULL, NULL) == ERR_CURL_RESP && matched() && !getRawResponse());
    expect(KEYS QUERY, NULL, fields, rows, 302);
    CHECK(create_oa_api_key(OA_API_KEY_QUERY, NULL, fields) == ERR_CURL_RESP && matched() && !getJSONResponse());
    expect(KEYS, session_token, NULL, rows, 401);
    CHECK(list_oa_api_keys(OA_API_KEY_SESSION_TOKEN, session_token, NULL, NULL) == ERR_CURL_RESP && matched() && !getRawResponse());
    expect(KEYS QUERY, NULL, fields, rows, 200);
    CHECK(create_oa_api_key(OA_API_KEY_QUERY, NULL, fields) == ERR_JSON && matched());
    expect(KEYS QUERY, NULL, NULL, "{\"data\":[null]}", 200);
    CHECK(list_oa_api_keys(OA_API_KEY_QUERY, NULL, NULL, NULL) == ERR_JSON && matched() && !getRawResponse());
    expect(NULL, NULL, NULL, "", 200);
    CHECK(list_oa_api_keys(OA_API_KEY_QUERY, session_token, NULL, NULL) == ERR_PARAM &&
          list_oa_api_keys(OA_API_KEY_SESSION_TOKEN, NULL, NULL, NULL) == ERR_PARAM &&
          list_oa_api_keys(OA_API_KEY_SESSION_TOKEN, "offline\r\nextra", NULL, NULL) == ERR_PARAM &&
          create_oa_api_key((enum OaApiKeyAuth)99, NULL, fields) == ERR_PARAM &&
          create_oa_api_key(OA_API_KEY_QUERY, NULL, "{\"user_id\":42}") == ERR_PARAM &&
          create_oa_api_key(OA_API_KEY_QUERY, NULL, "[]") == ERR_PARAM && !transfers);
    cleanUp();
    char empty[] = "";
    init(empty, 1);
    CHECK(list_oa_api_keys(OA_API_KEY_QUERY, NULL, NULL, NULL) == ERR_PARAM && !transfers);
    expect(KEYS, session_token, NULL, rows, 200);
    CHECK(list_oa_api_keys(OA_API_KEY_SESSION_TOKEN, session_token, NULL, NULL) == 0 && matched());
done:
    cleanUp();
    return result;
}
