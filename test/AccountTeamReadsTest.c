#include <curl/curl.h>
#include <route4me.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#define BASE "https://wh.route4me.com/modules/api/v5.0"
#define KEY "?api_key=offline%2Bkey%2F"
#define PROFILE BASE "/profile-api"
#define TEAM BASE "/team/users"
#define BEARER "Authorization: Bearer offline+key/"

static const char *url, *expected_url, *reply;
static struct curl_slist *headers, *owned;
static curl_write_callback writer;
static void *writer_data;
static int bearer, mismatch, transfers, releases;

static void expect(const char *endpoint, int require_bearer, const char *response)
{
    expected_url = endpoint;
    bearer = require_bearer;
    reply = response;
    url = NULL;
    writer = NULL;
    writer_data = NULL;
    transfers = releases = mismatch = 0;
}

CURLcode __wrap_curl_easy_setopt(CURL *handle, CURLoption option, ...)
{
    (void)handle;
    va_list args;
    va_start(args, option);
    switch (option) {
        case CURLOPT_URL: url = va_arg(args, const char *); break;
        case CURLOPT_WRITEFUNCTION: writer = va_arg(args, curl_write_callback); break;
        case CURLOPT_WRITEDATA: writer_data = va_arg(args, void *); break;
        case CURLOPT_HTTPHEADER:
            headers = va_arg(args, struct curl_slist *);
            if (headers) {
                if (owned) mismatch = 1;
                owned = headers;
            }
            break;
        case CURLOPT_POST: if (va_arg(args, long)) mismatch = 1; break;
        case CURLOPT_MIMEPOST:
        case CURLOPT_CUSTOMREQUEST:
        case CURLOPT_POSTFIELDS: mismatch = 1; break;
        default: break;
    }
    va_end(args);
    return CURLE_OK;
}

void __real_curl_slist_free_all(struct curl_slist *);
void __wrap_curl_slist_free_all(struct curl_slist *list)
{
    if (list) {
        if (list != owned || headers) mismatch = 1;
        owned = NULL;
        ++releases;
    }
    __real_curl_slist_free_all(list);
}

CURLcode __wrap_curl_easy_perform(CURL *handle)
{
    (void)handle;
    ++transfers;
    if (!url || !expected_url || strcmp(url, expected_url)) mismatch = 1;
    if (bearer) {
        if (!headers || headers->next || !headers->data || strcmp(headers->data, BEARER))
            mismatch = 1;
    } else if (headers) {
        mismatch = 1;
    }
    if (!writer || !reply) {
        mismatch = 1;
        return CURLE_OK;
    }
    size_t len = strlen(reply);
    if (writer((char *)reply, 1, len, writer_data) != len) mismatch = 1;
    return CURLE_OK;
}

static int matched(void)
{
    return transfers == 1 && !mismatch && !headers && !owned && releases == bearer &&
           getRawResponse() && !strcmp(getRawResponse(), reply);
}

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr, "Account/team check failed at line %d: %s\n", __LINE__, #condition); \
    result = 1; goto done; \
} } while (0)

int main(void)
{
    char key[] = "offline+key/";
    char bad_key[] = "demo\r\ninvalid";
    json_object *value = NULL;
    int result = 0;
    init(key, 0);

    expect(PROFILE, 1, "{\"root_member_id\":27,\"preferred_units\":\"mi\"}");
    CHECK(get_account_profile() == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "preferred_units", &value));
    CHECK(json_object_is_type(value, json_type_string) && !strcmp(json_object_get_string(value), "mi"));
    expect(TEAM KEY, 0, "[{\"member_id\":27}]");
    CHECK(list_team_users() == 0 && matched());
    CHECK(json_object_is_type(getJSONResponse(), json_type_array) && json_object_array_length(getJSONResponse()) == 1);
    expect(TEAM "/4294967321" KEY, 0, "{\"member_id\":4294967321}");
    CHECK(get_team_user(INT64_C(4294967321)) == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "member_id", &value));
    CHECK(json_object_is_type(value, json_type_int) && json_object_get_int64(value) == INT64_C(4294967321));
    expect(PROFILE, 1, "{} trailing");
    CHECK(get_account_profile() == ERR_JSON && matched() && !getJSONResponse());

    expect(NULL, 0, NULL);
    CHECK(get_team_user(0) == ERR_PARAM && get_team_user(-1) == ERR_PARAM);
    CHECK(!transfers && !mismatch && !owned);
    cleanUp();
    init(bad_key, 0);
    CHECK(get_account_profile() == ERR_PARAM && !transfers && !mismatch && !owned);
done:
    cleanUp();
    return result;
}
