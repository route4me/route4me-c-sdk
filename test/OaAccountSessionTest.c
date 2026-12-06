#include <curl/curl.h>
#include <route4me.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#define OA "https://oa.route4me.com/api/v1/user/"

enum operation { REGISTER, LOGIN, LOGOUT };
static enum operation operation;
static const char *url, *payload, *reply, *registration_json, *login_email, *login_password;
static struct curl_slist *headers;
static curl_write_callback writer;
static void *writer_data;
static long status;
static int transfers, mismatch, post, memory_cookies, expect_cookie;

CURLcode __real_curl_easy_setopt(CURL *easy, CURLoption option, ...);
CURLcode __real_curl_easy_getinfo(CURL *easy, CURLINFO info, ...);

static void expect(enum operation op, long code, const char *response, int cookie)
{
    operation = op;
    status = code;
    reply = response;
    expect_cookie = cookie;
    url = payload = NULL;
    headers = NULL;
    writer = NULL;
    writer_data = NULL;
    transfers = mismatch = post = memory_cookies = 0;
}

CURLcode __wrap_curl_easy_setopt(CURL *easy, CURLoption option, ...)
{
    va_list args;
    va_start(args, option);
    CURLcode result = CURLE_OK;
    switch (option) {
        case CURLOPT_URL: url = va_arg(args, const char *); break;
        case CURLOPT_POST: post = va_arg(args, long) != 0; break;
        case CURLOPT_POSTFIELDS: payload = va_arg(args, const char *); break;
        case CURLOPT_HTTPHEADER: headers = va_arg(args, struct curl_slist *); break;
        case CURLOPT_WRITEFUNCTION: writer = va_arg(args, curl_write_callback); break;
        case CURLOPT_WRITEDATA: writer_data = va_arg(args, void *); break;
        case CURLOPT_COOKIEFILE: {
            const char *file = va_arg(args, const char *);
            if (!file || *file)
                mismatch = 1;
            else {
                memory_cookies = 1;
                result = __real_curl_easy_setopt(easy, option, file);
            }
            break;
        }
        case CURLOPT_VERBOSE:
        case CURLOPT_FOLLOWLOCATION: if (va_arg(args, long)) mismatch = 1; break;
        case CURLOPT_COOKIEJAR:
        case CURLOPT_CUSTOMREQUEST: mismatch = 1; break;
        default: break;
    }
    va_end(args);
    return result;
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
    ++transfers;
    const char *endpoint = operation == REGISTER ? OA "participants/register?api_key=test%26only" :
                           operation == LOGIN ? OA "login" : OA "logout";
    if (!url || strcmp(url, endpoint) || post != (operation != LOGOUT) || memory_cookies != (operation != REGISTER))
        mismatch = 1;
    int accept = 0, content = 0;
    for (const struct curl_slist *h = headers; h; h = h->next) {
        if (!strcmp(h->data, "Accept: application/json"))
            ++accept;
        else if (!strcmp(h->data, "Content-Type: application/json"))
            ++content;
        else
            mismatch = 1;
    }
    if (accept != 1 || content != (operation != LOGOUT))
        mismatch = 1;
    if (operation == REGISTER && (!payload || strcmp(payload, registration_json)))
        mismatch = 1;
    if (operation == LOGOUT && payload)
        mismatch = 1;
    if (operation == LOGIN) {
        json_object *fields = payload ? json_tokener_parse(payload) : NULL, *value = NULL;
        if (!fields || json_object_object_length(fields) != 2 ||
            !json_object_object_get_ex(fields, "email", &value) || strcmp(json_object_get_string(value), login_email) ||
            !json_object_object_get_ex(fields, "password", &value) || strcmp(json_object_get_string(value), login_password))
            mismatch = 1;
        json_object_put(fields);
    }
    struct curl_slist *cookies = NULL;
    if (__real_curl_easy_getinfo(easy, CURLINFO_COOKIELIST, &cookies) != CURLE_OK || (cookies != NULL) != expect_cookie)
        mismatch = 1;
    curl_slist_free_all(cookies);
    if (operation == LOGIN && status == 200 &&
        __real_curl_easy_setopt(easy, CURLOPT_COOKIELIST, "oa.route4me.com\tFALSE\t/\tTRUE\t0\ttest-marker\t1") != CURLE_OK)
        mismatch = 1;
    if (!writer || writer((char *)reply, 1, strlen(reply), writer_data) != strlen(reply))
        mismatch = 1;
    return CURLE_OK;
}

static int matched(void)
{
    return transfers == 1 && !mismatch && !headers;
}

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr, "OA account check failed at line %d\n", __LINE__); \
    result = 1; goto done; \
} } while (0)

int main(void)
{
    int result = 0;
    char key[] = "test&only";
    char password[32];
    snprintf(password, sizeof(password), "offline-%u-\"\\", 42U);
    login_email = "example@example.invalid";
    login_password = password;
    registration_json = "{ \"first_name\" : \"Example\", \"origin_r4m_member_id\":0, \"extra\":false }\n";
    const char profile[] = "{\"data\":{\"user_id\":\"example\",\"api_key\":{\"is_active\":true}},\"future\":null}";
    const char session[] = "{\"user\":{\"locale\":null},\"token\":\"fixture-only\",\"metadata\":{}}";
    const char logout[] = "{\"status\":\"logout\"}";
    json_object *field = NULL;
    init(key, 1);
    expect(REGISTER, 201, profile, 0);
    CHECK(register_oa_participant(registration_json) == 0 && matched() && !strcmp(getRawResponse(), profile));
    CHECK(json_object_object_get_ex(getJSONResponse(), "future", &field) && !field);
    expect(LOGIN, 200, session, 0);
    CHECK(login_oa_user(login_email, password) == 0 && matched() && !strcmp(getRawResponse(), session));
    CHECK(json_object_object_get_ex(getJSONResponse(), "user", &field));
    expect(REGISTER, 200, profile, 0);
    CHECK(register_oa_participant(registration_json) == 0 && matched());
    expect(LOGIN, 401, "{\"error\":\"test failure\"}", 0);
    CHECK(login_oa_user(login_email, password) == ERR_CURL_RESP && matched() && !getRawResponse() && !getJSONResponse());
    expect(LOGOUT, 200, "{\"error\":\"test error\"}", 1);
    CHECK(logout_oa_user() == ERR_CURL_RESP && matched() && !getRawResponse());
    expect(LOGOUT, 200, logout, 1);
    CHECK(logout_oa_user() == 0 && matched() && !strcmp(getRawResponse(), logout));
    expect(LOGOUT, 200, logout, 0);
    CHECK(logout_oa_user() == 0 && matched());
    expect(REGISTER, 302, profile, 0);
    CHECK(register_oa_participant(registration_json) == ERR_CURL_RESP && matched() && !getRawResponse());
    expect(LOGIN, 200, "{}", 0);
    CHECK(login_oa_user(login_email, password) == ERR_JSON && matched() && !getJSONResponse());
    expect(REGISTER, 200, "[]", 0);
    CHECK(register_oa_participant(registration_json) == ERR_JSON && matched() && !getRawResponse());
    expect(LOGOUT, 200, "{\"status\":\"other\"}", 0);
    CHECK(logout_oa_user() == ERR_JSON && matched());
    expect(REGISTER, 200, profile, 0);
    CHECK(register_oa_participant("[]") == ERR_PARAM && login_oa_user(login_email, NULL) == ERR_PARAM && !transfers);
    cleanUp();
    char empty[] = "";
    init(empty, 1);
    CHECK(register_oa_participant(registration_json) == ERR_PARAM && !transfers);
    expect(LOGIN, 200, session, 0);
    CHECK(login_oa_user(login_email, password) == 0 && matched());
done:
    cleanUp();
    return result;
}
