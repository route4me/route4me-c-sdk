#define _POSIX_C_SOURCE 200809L
#include <curl/curl.h>
#include <route4me.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define BASE "https://wh.route4me.com/modules/api/v5.0"
#define KEY_PARAM "api_key=offline%2Bkey%2F"
#define KEY "?" KEY_PARAM
#define USERS_V4 "https://api.route4me.com/api.v4/user.php"
#define PROFILE BASE "/profile-api"
#define MEMBER_SETTINGS BASE "/member-configuration-settings" KEY
#define CAPABILITIES "https://api.route4me.com/api/member/capabilities.php"
#define TEAM BASE "/team/users"
#define BEARER "Authorization: Bearer offline+key/"

static const char *url, *expected_url, *reply;
static const char *method, *expected_method, *body, *expected_body;
static struct curl_slist *headers, *owned;
static curl_write_callback writer;
static void *writer_data;
static int bearer, mismatch, transfers, releases;
static int session_accept, session_content_type;
static int legacy_member;
static long config_status = 200;
static int session_expiry;
static size_t reply_length;
static CURLcode transfer_status;

static void expect(const char *endpoint, const char *verb, const char *payload, int require_bearer,
                   const char *response)
{
    expected_url = endpoint;
    expected_method = verb;
    expected_body = payload;
    method = "GET";
    body = NULL;
    bearer = require_bearer;
    reply = response;
    reply_length = response ? strlen(response) : 0;
    transfer_status = CURLE_OK;
    url = NULL;
    writer = NULL;
    writer_data = NULL;
    transfers = releases = mismatch = 0;
    session_accept = session_content_type = 0;
    legacy_member = 0;
    session_expiry = 0;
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
        case CURLOPT_POST: if (va_arg(args, long)) method = "POST"; break;
        case CURLOPT_CUSTOMREQUEST: method = va_arg(args, const char *); break;
        case CURLOPT_COPYPOSTFIELDS:
        case CURLOPT_POSTFIELDS: body = va_arg(args, const char *); break;
        case CURLOPT_MIMEPOST: mismatch = 1; break;
        case CURLOPT_COOKIE:
        case CURLOPT_COOKIEFILE:
        case CURLOPT_COOKIEJAR:
        case CURLOPT_COOKIELIST:
            if (va_arg(args, char *) && session_expiry) mismatch = 1;
            break;
        case CURLOPT_VERBOSE:
        case CURLOPT_COOKIESESSION:
        case CURLOPT_FOLLOWLOCATION:
        case CURLOPT_NOBODY:
        case CURLOPT_UPLOAD:
            if (va_arg(args, long) && session_expiry) mismatch = 1;
            break;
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
    if (!url || !expected_url || strcmp(url, expected_url) ||
        !method || !expected_method || strcmp(method, expected_method)) mismatch = 1;
    if (expected_body ? !body || strcmp(body, expected_body) : body != NULL) mismatch = 1;
    const char *header = bearer ? BEARER : (expected_body ? "Content-Type: application/json" : NULL);
    if (legacy_member) {
        if (headers) mismatch = 1;
    } else if (session_accept) {
        int accept = 0, type = 0;
        for (const struct curl_slist *field = headers; field; field = field->next) {
            if (!strcmp(field->data, "Accept: application/json")) ++accept;
            else if (!strcmp(field->data, "Content-Type: application/json")) ++type;
            else mismatch = 1;
        }
        if (accept != 1 || type != session_content_type) mismatch = 1;
    } else if (header) {
        if (!headers || headers->next || !headers->data || strcmp(headers->data, header))
            mismatch = 1;
    } else if (headers) {
        mismatch = 1;
    }
    if (!writer || !reply) {
        mismatch = 1;
        return CURLE_OK;
    }
    if (reply_length && writer((char *)reply, 1, reply_length, writer_data) != reply_length) mismatch = 1;
    return transfer_status;
}

static int matched_request(void)
{
    return transfers == 1 && !mismatch && !headers && !owned && releases == (bearer || expected_body != NULL || session_accept);
}

static int matched(void)
{
    return matched_request() && getRawResponse() && !strcmp(getRawResponse(), reply);
}

CURLcode __wrap_curl_easy_getinfo(CURL *handle, CURLINFO info, ...)
{
    (void)handle;
    if (info != CURLINFO_RESPONSE_CODE && info != CURLINFO_REDIRECT_URL)
        return CURLE_UNKNOWN_OPTION;
    va_list args;
    va_start(args, info);
    if (info == CURLINFO_RESPONSE_CODE)
        *va_arg(args, long *) = config_status;
    else
        *va_arg(args, char **) = config_status == 302 ? "https://redirect.invalid/expiry" : NULL;
    va_end(args);
    return CURLE_OK;
}

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr, "Account/team check failed at line %d: %s\n", __LINE__, #condition); \
    result = 1; goto done; \
} } while (0)

static void expect_session(const char *endpoint, long status, int node_headers, const char *response)
{
    expect(endpoint, "GET", NULL, 0, response);
    session_accept = 1;
    session_content_type = node_headers;
    config_status = status;
}

static int check_session_validation(void)
{
    int result = 0;
    const int64_t member = INT64_C(4294967301);
    const char session[] = "offline /+&";
    const char node[] = "https://api.route4me.com/datafeed/session/validate_session.php?"
                        "session_guid=offline%20%2F%2B%26&member_id=4294967301&frmt=json&" KEY_PARAM;
    const char dotnet[] = "https://api.route4me.com/datafeed/session/validate_session.php?"
                          KEY_PARAM "&session_guid=offline+%2F%2B%26&member_id=4294967301&format=json";
    json_object *field = NULL;

    expect_session(node, 200, 1, "{\"authenticated\":true,\"member_id\":4294967301,\"unknown\":7}");
    CHECK(validate_session_json(SESSION_VALIDATION_AUTHENTICATED_MEMBER, session, member) == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "member_id", &field) && json_object_get_int64(field) == member);
    CHECK(json_object_object_get_ex(getJSONResponse(), "unknown", &field) && json_object_get_int(field) == 7);
    expect_session(node, 200, 1, "{\"authenticated\":true,\"member_id\":1.5}");
    CHECK(validate_session_json(SESSION_VALIDATION_AUTHENTICATED_MEMBER, session, member) == 0 && matched() &&
          json_object_object_get_ex(getJSONResponse(), "member_id", &field) && json_object_get_double(field) == 1.5);
    expect_session(node, 200, 1, "{\"authenticated\":false,\"member_id\":0}");
    CHECK(validate_session_json(SESSION_VALIDATION_AUTHENTICATED_MEMBER, session, member) == ERR_API && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "authenticated", &field) && !json_object_get_boolean(field));
    const char *invalid[] = {"true", "{}", "{\"authenticated\":true,\"member_id\":\"7\"}",
                             "{\"authenticated\":0,\"member_id\":7}", "{} trailing"};
    for (size_t i = 0; i < sizeof(invalid) / sizeof(invalid[0]); ++i) {
        expect_session(node, 200, 1, invalid[i]);
        CHECK(validate_session_json(SESSION_VALIDATION_AUTHENTICATED_MEMBER, session, member) == ERR_JSON &&
              matched() && !getJSONResponse());
    }
    expect_session(dotnet, 201, 0, "{\"status\":false,\"member_id\":42,\"extra\":[1]}");
    CHECK(validate_session_json(SESSION_VALIDATION_MEMBER_RESPONSE, session, member) == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "status", &field) && !json_object_get_boolean(field));
    CHECK(json_object_object_get_ex(getJSONResponse(), "extra", &field) && json_object_array_length(field) == 1);
    expect_session(dotnet, 200, 0, "{\"status\":null,\"member_id\":null}");
    CHECK(validate_session_json(SESSION_VALIDATION_MEMBER_RESPONSE, session, member) == 0 && matched());
    expect_session(dotnet, 200, 0, "null");
    CHECK(validate_session_json(SESSION_VALIDATION_MEMBER_RESPONSE, session, member) == 0 && matched() && !getJSONResponse());
    expect_session(dotnet, 200, 0, "[]");
    CHECK(validate_session_json(SESSION_VALIDATION_MEMBER_RESPONSE, session, member) == ERR_JSON && matched() && !getJSONResponse());
    expect_session(dotnet, 200, 0, "{\"status\":{},\"member_id\":42}");
    CHECK(validate_session_json(SESSION_VALIDATION_MEMBER_RESPONSE, session, member) == ERR_JSON && matched() && !getJSONResponse());
    expect_session(dotnet, 403, 0, "{}");
    CHECK(validate_session_json(SESSION_VALIDATION_MEMBER_RESPONSE, session, member) == ERR_CURL_RESP &&
          transfers == 1 && !mismatch && !headers && !owned && !getJSONResponse());
    expect_session(node, 200, 1, "{\"authenticated\":true,\"member_id\":7}");
    CHECK(validate_session_json(SESSION_VALIDATION_AUTHENTICATED_MEMBER, session, member) == 0 && matched() && !getErrorCode());
    expect(NULL, NULL, NULL, 0, NULL);
    CHECK(validate_session_json(SESSION_VALIDATION_MEMBER_RESPONSE, NULL, member) == ERR_PARAM &&
          validate_session_json(SESSION_VALIDATION_AUTHENTICATED_MEMBER, "", member) == ERR_PARAM &&
          validate_session_json(SESSION_VALIDATION_MEMBER_RESPONSE, session, 0) == ERR_PARAM &&
          validate_session_json((enum SessionValidationProfile)-1, session, member) == ERR_PARAM && !transfers);
done:
    config_status = 200;
    return result;
}

static void expect_expiry(long status, const char *response, size_t length)
{
    const char *endpoint = "https://api.route4me.com/datafeed/session/expire_session.php" KEY
                           "&session_guid=session-mark%2F%2B%26%3F&user_id=9223372036854775807&format=json";
    expect(endpoint, "GET", NULL, 0, response);
    session_expiry = 1;
    config_status = status;
    reply_length = length;
}

static int discarded_expiry_response(void)
{
    const char *message = getErrorMessage();
    return !getJSONResponse() && (!getRawResponse() || !*getRawResponse()) &&
           (!message || (!strstr(message, "offline") && !strstr(message, "session-mark") &&
                         !strstr(message, "payload-marker")));
}

static int check_session_expiry(void)
{
    int result = 0;
    const char session[] = "session-mark/+&?";
    const char binary[] = "{\0\xff}\r\n";
    const char json[] = "{\"status\":false}";
    const char failure[] = "payload-marker offline+key/ session-mark/+&?";
    size_t size = SIZE_MAX;

    expect_session("https://api.route4me.com/datafeed/session/validate_session.php" KEY
                   "&session_guid=fixture&member_id=42&format=json", 200, 0, "{\"status\":true,\"member_id\":42}");
    CHECK(!validate_session_json(SESSION_VALIDATION_MEMBER_RESPONSE, "fixture", 42) && matched() && getJSONResponse());
    expect_expiry(200, json, sizeof(json) - 1);
    CHECK(!expire_member_session(session, INT64_MAX, &size) && matched_request());
    CHECK(size == sizeof(json) - 1 && getRawResponse() && !memcmp(getRawResponse(), json, size) && !getJSONResponse());
    expect_expiry(200, binary, sizeof(binary) - 1);
    CHECK(!expire_member_session(session, INT64_MAX, &size) && matched_request());
    CHECK(size == sizeof(binary) - 1 && getRawResponse() && !memcmp(getRawResponse(), binary, size) && !getJSONResponse());

    const long rejected[] = {201, 204, 302, 401, 500};
    for (size_t i = 0; i < sizeof(rejected) / sizeof(rejected[0]); ++i) {
        size = SIZE_MAX;
        expect_expiry(rejected[i], failure, sizeof(failure) - 1);
        CHECK(expire_member_session(session, INT64_MAX, &size) == ERR_CURL_RESP && matched_request());
        CHECK(!size && discarded_expiry_response());
    }
    expect_expiry(200, binary, sizeof(binary) - 1);
    CHECK(!expire_member_session(session, INT64_MAX, &size) && matched_request() && size == sizeof(binary) - 1);
    expect_expiry(200, failure, sizeof(failure) - 1);
    transfer_status = CURLE_PARTIAL_FILE;
    CHECK(expire_member_session(session, INT64_MAX, &size) == ERR_CURL_RESP && matched_request());
    CHECK(!size && discarded_expiry_response());
    expect_expiry(200, "", 0);
    size = SIZE_MAX;
    CHECK(!expire_member_session(session, INT64_MAX, &size) && matched_request() && !getErrorCode());
    CHECK(!size && !getJSONResponse() && (!getRawResponse() || !*getRawResponse()));

    expect(NULL, NULL, NULL, 0, NULL);
    const char *bad_sessions[] = {NULL, "", " \t\r\n"};
    for (size_t i = 0; i < sizeof(bad_sessions) / sizeof(bad_sessions[0]); ++i) {
        size = SIZE_MAX;
        CHECK(expire_member_session(bad_sessions[i], 1, &size) == ERR_PARAM && !size);
    }
    size = SIZE_MAX;
    CHECK(expire_member_session(session, 0, &size) == ERR_PARAM && !size);
    size = SIZE_MAX;
    CHECK(expire_member_session(session, -1, &size) == ERR_PARAM && !size);
    CHECK(expire_member_session(session, 1, NULL) == ERR_PARAM && !transfers && !mismatch);
done:
    config_status = 200;
    return result;
}

int __real_main(int argc, char **argv);

static int check_legacy_member_examples(void)
{
    const char endpoint[] = "https://www.route4me.com/api/member/view_users.php" KEY;
    const char payload[] = "{\"member_id\":4294967321,\"member_first_name\":\"Sample\"}";
    char path[] = "legacy-member-XXXXXX";
    int file = mkstemp(path);
    if (file < 0)
        return 1;
    int valid_file = write(file, payload, sizeof(payload) - 1) == (ssize_t)(sizeof(payload) - 1);
    int result = close(file) != 0 || !valid_file;
    char *args[] = {"TeamUserWrites", "legacy-edit", path, NULL};
    if (result || setenv("ROUTE4ME_API_KEY", "offline+key/", 1) != 0) {
        unlink(path);
        return 1;
    }
    expect(endpoint, "PUT", payload, 0, "{ \"member_id\": 4294967321 }");
    legacy_member = 1;
    result = __real_main(3, args) != EXIT_SUCCESS || transfers != 1 || mismatch || releases;
    args[1] = "legacy-remove";
    expect(endpoint, "DELETE", payload, 0, "{ \"status\": true }");
    legacy_member = 1;
    result |= __real_main(3, args) != EXIT_SUCCESS || transfers != 1 || mismatch || releases;
    expect(endpoint, "DELETE", payload, 0, "{\"status\":false}");
    legacy_member = 1;
    result |= __real_main(3, args) != EXIT_FAILURE || transfers != 1 || mismatch || releases;
    unlink(path);
    return result;
}

int __wrap_main(void)
{
    if (check_legacy_member_examples())
        return 1;
    char key[] = "offline+key/";
    char bad_key[] = "demo\r\ninvalid";
    json_object *value = NULL;
    int result = 0;
    char empty_key[] = "";
    char blank_key[] = " \t";
    size_t size = SIZE_MAX;
    init(empty_key, 0);
    expect(NULL, NULL, NULL, 0, NULL);
    CHECK(validate_session_json(SESSION_VALIDATION_MEMBER_RESPONSE, "offline", 7) == ERR_PARAM && !transfers);
    CHECK(expire_member_session("fixture", 1, &size) == ERR_PARAM && !size && !transfers);
    cleanUp();
    init(blank_key, 0);
    size = SIZE_MAX;
    CHECK(expire_member_session("fixture", 1, &size) == ERR_PARAM && !size && !transfers);
    cleanUp();
    char validation_key[] = "offline-validation";
    init(validation_key, 0);
    expect("https://www.route4me.com/datafeed/session/validate_session.php?"
           "api_key=offline-validation&session_guid=fixture&member_id=42&format=json", "GET", NULL, 0,
           "{\"status\":true,\"member_id\":42}");
    CHECK(!validate_session("fixture", "42", "json") && matched() && getJSONResponse());
    cleanUp();
    init(key, 1);
    CHECK(check_session_expiry() == 0);
    cleanUp();
    init(key, 0);
    CHECK(check_session_validation() == 0);

    const char settings[] = "{ \"result\":\"OK\", \"data\":[{"
                            "\"member_id\":27,\"config_key\":\"fixture_setting\",\"config_value\":\"\","
                            "\"is_hidden_value\":true,\"can_unhide_value\":false}] }";
    expect(MEMBER_SETTINGS, "GET", NULL, 0, settings);
    CHECK(get_member_configuration_settings_v5() == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "result", &value) && json_object_is_type(value, json_type_string));
    CHECK(json_object_object_get_ex(getJSONResponse(), "data", &value) && json_object_is_type(value, json_type_array) &&
          json_object_array_length(value) == 1);
    json_object *setting = json_object_array_get_idx(value, 0);
    CHECK(json_object_object_get_ex(setting, "is_hidden_value", &value) && json_object_get_boolean(value));
    CHECK(json_object_object_get_ex(setting, "can_unhide_value", &value) && !json_object_get_boolean(value));

    expect(MEMBER_SETTINGS, "GET", NULL, 0, "{\"data\":[]}");
    config_status = 403;
    CHECK(get_member_configuration_settings_v5() == ERR_CURL_RESP && transfers == 1 && !mismatch &&
          !headers && !getJSONResponse());
    config_status = 200;
    expect(MEMBER_SETTINGS, "GET", NULL, 0, "{} trailing");
    CHECK(get_member_configuration_settings_v5() == ERR_JSON && matched() && !getJSONResponse());
    expect(MEMBER_SETTINGS, "GET", NULL, 0, "{\"result\":\"OK\",\"data\":[]}");
    CHECK(get_member_configuration_settings_v5() == 0 && matched() && !getErrorCode());
    CHECK(json_object_object_get_ex(getJSONResponse(), "data", &value) &&
          json_object_is_type(value, json_type_array) && json_object_array_length(value) == 0);

    expect(PROFILE, "GET", NULL, 1, "{\"root_member_id\":27,\"preferred_units\":\"mi\"}");
    CHECK(get_account_profile() == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "preferred_units", &value));
    CHECK(json_object_is_type(value, json_type_string) && !strcmp(json_object_get_string(value), "mi"));
    CHECK(json_object_object_get_ex(getJSONResponse(), "root_member_id", &value));
    CHECK(json_object_is_type(value, json_type_int));
    int64_t owner = json_object_get_int64(value);
    expect(USERS_V4 "?member_id=27&" KEY_PARAM, "GET", NULL, 0, "{\"member_id\":27,\"preferred_units\":\"km\"}");
    CHECK(get_user_v4(owner) == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "preferred_units", &value));
    CHECK(json_object_is_type(value, json_type_string) && !strcmp(json_object_get_string(value), "km"));
    expect(CAPABILITIES KEY, "GET", NULL, 0, "{\"features\":{},\"travelModes\":{},\"LicensedModules\":[]}");
    CHECK(get_member_capabilities() == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "features", &value) && json_object_is_type(value, json_type_object));
    CHECK(json_object_object_get_ex(getJSONResponse(), "LicensedModules", &value) && json_object_is_type(value, json_type_array));
    expect(CAPABILITIES KEY, "GET", NULL, 0, "{} trailing");
    CHECK(get_member_capabilities() == ERR_JSON && matched() && !getJSONResponse());
    const char *config_url = BASE "/auth-history/apiconf" KEY;
    expect(config_url, "GET", NULL, 0, "{\"api_capabilities\":{\"sample\":true},\"api_preferences\":{}}");
    CHECK(get_auth_history_config_v5() == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "api_capabilities", &value) && json_object_object_length(value) == 1);
    CHECK(json_object_object_get_ex(getJSONResponse(), "api_preferences", &value) && json_object_object_length(value) == 0);
    expect(config_url, "GET", NULL, 0, "{} trailing");
    CHECK(get_auth_history_config_v5() == ERR_JSON && matched() && !getJSONResponse());
    config_status = 403;
    expect(config_url, "GET", NULL, 0, "{\"error\":\"denied\"}");
    CHECK(get_auth_history_config_v5() == ERR_CURL_RESP && !mismatch && transfers == 1 && !getJSONResponse());
    config_status = 200;
    const char drivers_url[] = "https://api.route4me.com/api/drivers/view_drivers.php" KEY;
    const char drivers[] = "[{\"driver_id\":17,\"driver_alias\":\"Depot A\",\"driver_email\":\"driver@example.invalid\"}]";
    expect(drivers_url, "GET", NULL, 0, drivers);
    CHECK(list_drivers() == 0 && matched());
    CHECK(json_object_is_type(getJSONResponse(), json_type_array) && json_object_array_length(getJSONResponse()) == 1);
    json_object *driver = json_object_array_get_idx(getJSONResponse(), 0);
    CHECK(json_object_object_get_ex(driver, "driver_id", &value) && json_object_get_int(value) == 17);
    CHECK(json_object_object_get_ex(driver, "driver_alias", &value) && !strcmp(json_object_get_string(value), "Depot A"));
    CHECK(json_object_object_get_ex(driver, "driver_email", &value) && !strcmp(json_object_get_string(value), "driver@example.invalid"));
    expect(drivers_url, "GET", NULL, 0, "[] trailing");
    CHECK(list_drivers() == ERR_JSON && matched() && !getJSONResponse());
    config_status = 403;
    expect(drivers_url, "GET", NULL, 0, "{\"error\":\"denied\"}");
    CHECK(list_drivers() == ERR_CURL_RESP && transfers == 1 && !mismatch && !headers && !getJSONResponse());
    config_status = 200;
    expect(drivers_url, "GET", NULL, 0, "[]");
    CHECK(list_drivers() == 0 && matched());
    CHECK(json_object_is_type(getJSONResponse(), json_type_array) && json_object_array_length(getJSONResponse()) == 0);
    expect(TEAM KEY, "GET", NULL, 0, "[{\"member_id\":27}]");
    CHECK(list_team_users() == 0 && matched());
    CHECK(json_object_is_type(getJSONResponse(), json_type_array) && json_object_array_length(getJSONResponse()) == 1);
    expect(TEAM "/4294967321" KEY, "GET", NULL, 0, "{\"member_id\":4294967321}");
    CHECK(get_team_user(INT64_C(4294967321)) == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "member_id", &value));
    CHECK(json_object_is_type(value, json_type_int) && json_object_get_int64(value) == INT64_C(4294967321));
    expect(PROFILE, "GET", NULL, 1, "{} trailing");
    CHECK(get_account_profile() == ERR_JSON && matched() && !getJSONResponse());

    expect(USERS_V4 KEY, "GET", NULL, 0, "{\"results\":[{\"member_id\":27}],\"total\":1}");
    CHECK(list_users_v4() == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "results", &value));
    CHECK(json_object_is_type(value, json_type_array) && json_object_array_length(value) == 1);
    CHECK(json_object_object_get_ex(getJSONResponse(), "total", &value) && json_object_get_int(value) == 1);
    expect(USERS_V4 "?member_id=4294967321&" KEY_PARAM, "GET", NULL, 0, "{\"member_id\":4294967321}");
    CHECK(get_user_v4(INT64_C(4294967321)) == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "member_id", &value));
    CHECK(json_object_get_int64(value) == INT64_C(4294967321));
    expect(USERS_V4 "?member_id=27&" KEY_PARAM, "GET", NULL, 0, "{} trailing");
    CHECK(get_user_v4(27) == ERR_JSON && matched() && !getJSONResponse());
    expect(USERS_V4 KEY, "GET", NULL, 0, "{\"results\":[],\"total\":0}");
    CHECK(list_users_v4() == 0 && matched());
    const char *last_raw = getRawResponse();
    json_object *last_json = getJSONResponse();
    expect(NULL, NULL, NULL, 0, NULL);
    CHECK(get_user_v4(0) == ERR_PARAM && get_user_v4(-1) == ERR_PARAM);
    CHECK(!transfers && !mismatch && getRawResponse() == last_raw && getJSONResponse() == last_json);

    const char create[] = "{ \"member_first_name\" : \"Example\", \"member_type\" : \"SUB_ACCOUNT_DRIVER\" }\n";
    const char change[] = "{ \"driving_rate\" : 5 }";
    const char bulk[] = "{ \"users\" : [{\"member_first_name\":\"One\"},{\"member_first_name\":\"Two\"}] }\n";
    const char user[] = "{\"member_id\":4294967321}";
    const char update_v4[] = "{ \"member_id\":4294967321, \"member_first_name\":\"A & B\" }\n";
    const char deleted[] = "{\"status\":true}";
    expect(USERS_V4 KEY, "POST", create, 0, user);
    CHECK(create_user_v4(create) == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "member_id", &value));
    CHECK(json_object_get_int64(value) == INT64_C(4294967321));
    expect(USERS_V4 KEY, "PUT", update_v4, 0, "{\"member_id\":4294967321,\"member_first_name\":\"A & B\"}");
    CHECK(update_user_v4(update_v4) == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "member_first_name", &value));
    CHECK(!strcmp(json_object_get_string(value), "A & B"));
    expect(USERS_V4 KEY, "DELETE", user, 0, deleted);
    CHECK(remove_user_v4(INT64_C(4294967321)) == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "status", &value) && json_object_get_boolean(value));
    expect(USERS_V4 KEY, "PUT", update_v4, 0, "{} trailing");
    CHECK(update_user_v4(update_v4) == ERR_JSON && matched() && !getJSONResponse());
    expect(USERS_V4 KEY, "GET", NULL, 0, "{\"results\":[],\"total\":0}");
    CHECK(list_users_v4() == 0 && matched());
    expect(TEAM KEY, "POST", create, 0, user);
    CHECK(create_team_user(create) == 0 && matched());
    expect(TEAM "/4294967321" KEY, "PATCH", change, 0, user);
    CHECK(update_team_user(INT64_C(4294967321), change) == 0 && matched());
    const char *skills[] = {"Class A CDL", "Lift \"X\"", "North,West", "A\\B"};
    const char skills_body[] = "{\"custom_data\":{\"driver_skills\":\"Class A CDL,Lift \\\"X\\\",North,West,A\\\\B\"}}";
    expect(TEAM "/4294967321" KEY, "PATCH", skills_body, 0, user);
    CHECK(add_driver_skills(INT64_C(4294967321), skills, 4) == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "member_id", &value));
    CHECK(json_object_get_int64(value) == INT64_C(4294967321));
    const char *empty_skill[] = {NULL};
    expect(TEAM "/27" KEY, "PATCH", "{\"custom_data\":{\"driver_skills\":\"\"}}", 0, user);
    CHECK(add_driver_skills(27, empty_skill, 1) == 0 && matched());
    const char *mixed_skills[] = {"Forklift", NULL, ""};
    expect(TEAM "/27" KEY, "PATCH", "{\"custom_data\":{\"driver_skills\":\"Forklift,,\"}}", 0, "{} trailing");
    CHECK(add_driver_skills(27, mixed_skills, 3) == ERR_JSON && matched() && !getJSONResponse());
    expect(TEAM "/4294967321" KEY, "DELETE", NULL, 0, user);
    CHECK(remove_team_user(INT64_C(4294967321)) == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "member_id", &value));
    CHECK(json_object_get_int64(value) == INT64_C(4294967321));

    expect(BASE "/team/bulk-insert" KEY, "POST", bulk, 0, "[]");
    CHECK(bulk_create_team_users(bulk, NULL) == 0 && matched());
    CHECK(json_object_is_type(getJSONResponse(), json_type_array));
    const char *modes[] = {"fail", "overwrite", "skip"};
    for (size_t i = 0; i < sizeof(modes) / sizeof(modes[0]); ++i) {
        char destination[160];
        snprintf(destination, sizeof(destination), BASE "/team/bulk-insert?conflicts=%s&api_key=offline%%2Bkey%%2F", modes[i]);
        expect(destination, "POST", bulk, 0, "[]");
        CHECK(bulk_create_team_users(bulk, modes[i]) == 0 && matched());
    }
    expect(NULL, NULL, NULL, 0, NULL);
    CHECK(create_team_user(NULL) == ERR_PARAM && create_team_user("") == ERR_PARAM);
    last_raw = getRawResponse();
    last_json = getJSONResponse();
    CHECK(create_user_v4(NULL) == ERR_PARAM && create_user_v4("") == ERR_PARAM);
    CHECK(update_user_v4(NULL) == ERR_PARAM && update_user_v4("") == ERR_PARAM);
    CHECK(remove_user_v4(0) == ERR_PARAM && remove_user_v4(-1) == ERR_PARAM);
    CHECK(add_driver_skills(0, skills, 4) == ERR_PARAM && add_driver_skills(-1, skills, 4) == ERR_PARAM);
    CHECK(add_driver_skills(27, NULL, 4) == ERR_PARAM && add_driver_skills(27, skills, 0) == ERR_PARAM);
    CHECK(getRawResponse() == last_raw && getJSONResponse() == last_json);
    CHECK(update_team_user(0, change) == ERR_PARAM && update_team_user(-1, change) == ERR_PARAM);
    CHECK(update_team_user(7, NULL) == ERR_PARAM && update_team_user(7, "") == ERR_PARAM);
    CHECK(remove_team_user(0) == ERR_PARAM && remove_team_user(-1) == ERR_PARAM);
    CHECK(bulk_create_team_users(NULL, NULL) == ERR_PARAM && bulk_create_team_users("", "fail") == ERR_PARAM);
    CHECK(bulk_create_team_users(bulk, "other") == ERR_PARAM && bulk_create_team_users(bulk, "") == ERR_PARAM);
    CHECK(get_team_user(0) == ERR_PARAM && get_team_user(-1) == ERR_PARAM);
    CHECK(!transfers && !mismatch && !owned);
    cleanUp();
    init(bad_key, 0);
    CHECK(get_account_profile() == ERR_PARAM && !transfers && !mismatch && !owned);
done:
    cleanUp();
    return result;
}
