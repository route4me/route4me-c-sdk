#include <curl/curl.h>
#include <route4me.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#define CHECK(expr) do { if (!(expr)) { fprintf(stderr, "Registration check failed at line %d\n", __LINE__); return 1; } } while (0)
#define ENDPOINT "https://api.route4me.com/actions/register_action.php"

static const char *const input[][2] = {
    {"chkTerms", "0"}, {"strIndustry", "Field work"}, {"strFirstName", "A+B"},
    {"strLastName", "C&D"}, {"strEmail", "name@example.invalid"}, {"format", "json"},
    {"device_type", "web"}, {"strPassword_1", "test/= value"}, {"strPassword_2", "test/= value"}
};
static const char *expected_url, *expected_body, *reply, *url, *body;
static curl_write_callback writer;
static void *context;
static curl_mime *attached;
static size_t names, values;
static int post, transfers, detaches, mismatch;
static int expect_json;
static struct curl_slist *headers;
static long http_status = 200;

CURLcode __real_curl_mime_name(curl_mimepart *, const char *);
CURLcode __real_curl_mime_data(curl_mimepart *, const char *, size_t);

CURLcode __wrap_curl_mime_name(curl_mimepart *part, const char *name)
{
    if (names >= sizeof(input) / sizeof(input[0]) || strcmp(name, input[names][0]))
        mismatch = 1;
    ++names;
    return __real_curl_mime_name(part, name);
}

CURLcode __wrap_curl_mime_data(curl_mimepart *part, const char *data, size_t length)
{
    if (values >= sizeof(input) / sizeof(input[0]) || length != CURL_ZERO_TERMINATED ||
        strcmp(data, input[values][1]))
        mismatch = 1;
    ++values;
    return __real_curl_mime_data(part, data, length);
}

CURLcode __wrap_curl_easy_setopt(CURL *handle, CURLoption option, ...)
{
    (void)handle;
    va_list args;
    va_start(args, option);
    switch (option) {
    case CURLOPT_URL: url = va_arg(args, const char *); break;
    case CURLOPT_POST: post = va_arg(args, long) == 1L; break;
    case CURLOPT_POSTFIELDS: body = va_arg(args, const char *); break;
    case CURLOPT_MIMEPOST:
        attached = va_arg(args, curl_mime *);
        if (!attached) ++detaches;
        break;
    case CURLOPT_WRITEFUNCTION: writer = va_arg(args, curl_write_callback); break;
    case CURLOPT_WRITEDATA: context = va_arg(args, void *); break;
    case CURLOPT_HTTPHEADER:
        headers = va_arg(args, struct curl_slist *);
        if (!expect_json)
            mismatch = 1;
        break;
    case CURLOPT_CUSTOMREQUEST: mismatch = 1; break;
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
    *va_arg(args, long *) = http_status;
    va_end(args);
    return CURLE_OK;
}

CURLcode __wrap_curl_easy_perform(CURL *handle)
{
    (void)handle;
    ++transfers;
    if (!post || !url || strcmp(url, expected_url))
        mismatch = 1;
    if (expect_json) {
        json_object *actual = body ? json_tokener_parse(body) : NULL;
        json_object *expected = json_tokener_parse(expected_body);
        if (attached || !actual || !expected || !json_object_equal(actual, expected) ||
            !headers || strcmp(headers->data, "Content-Type: application/json") || headers->next)
            mismatch = 1;
        json_object_put(actual);
        json_object_put(expected);
    } else if (headers || (expected_body ? (attached || !body || strcmp(body, expected_body)) :
                                          (!attached || body || names != 9 || values != 9))) {
        mismatch = 1;
    }
    post = 0;
    url = body = NULL;
    return writer && writer((char *)reply, 1, strlen(reply), context) == strlen(reply) ?
           CURLE_OK : CURLE_WRITE_ERROR;
}

static int check_webinar_registration(void)
{
    struct WebinarRegistration registration = {
        .email_address = "name+tag@example.invalid", .first_name = "A B",
        .last_name = "Q\"T", .phone_number = "+1/5", .company_name = "A&B",
        .member_id = "007", .webinar_date = ""
    };
    int previous = transfers;
    expected_url = "https://www.route4me.com/actions/webinar_register.php?format=json&api_key=test%20%2F%2B";
    expected_body = "{\"email_address\":\"name+tag@example.invalid\",\"first_name\":\"A B\","
                    "\"last_name\":\"Q\\\"T\",\"phone_number\":\"+1/5\",\"company_name\":\"A&B\","
                    "\"member_id\":\"007\",\"webiinar_date\":\"\"}";
    reply = "{\"status\":true}";
    expect_json = 1;
    CHECK(register_for_webinar(WEBINAR_REGISTRATION_JSON, &registration) == 0);
    json_object *status = NULL;
    CHECK(!mismatch && transfers == previous + 1 && !headers && !strcmp(getRawResponse(), reply));
    CHECK(json_object_object_get_ex(getJSONResponse(), "status", &status) && json_object_get_boolean(status));
    http_status = 201;
    CHECK(register_for_webinar(WEBINAR_REGISTRATION_JSON, &registration) == ERR_CURL_RESP);
    CHECK(!mismatch && !headers && !getRawResponse() && !getJSONResponse());
    CHECK(getErrorMessage() && strstr(getErrorMessage(), "Webinar registration"));
    http_status = 200;

    reply = "{} trailing";
    CHECK(register_for_webinar(WEBINAR_REGISTRATION_JSON, &registration) == ERR_JSON);
    CHECK(!mismatch && !headers && !getJSONResponse());

    expect_json = 0;
    expected_url = "https://api.route4me.com/actions/webinar_register.php?api_key=test%20%2F%2B";
    expected_body = "email_address=name%2Btag%40example.invalid&first_name=A+B&last_name=Q%22T"
                    "&phone_number=%2B1%2F5&company_name=A%26B&member_id=007&webiinar_date=";
    reply = "Webinar registration received";
    http_status = 201;
    CHECK(register_for_webinar(WEBINAR_REGISTRATION_FORM, &registration) == 0);
    CHECK(!mismatch && transfers == previous + 4 && !headers && !strcmp(getRawResponse(), reply) && !getJSONResponse());

    http_status = 403;
    CHECK(register_for_webinar(WEBINAR_REGISTRATION_FORM, &registration) == ERR_CURL_RESP);
    CHECK(!mismatch && !getJSONResponse() && !getRawResponse());
    CHECK(getErrorMessage() && strstr(getErrorMessage(), "Webinar registration"));
    http_status = 200;

    registration.first_name = NULL;
    CHECK(register_for_webinar(WEBINAR_REGISTRATION_FORM, &registration) == ERR_PARAM);
    CHECK(register_for_webinar(WEBINAR_REGISTRATION_JSON, &registration) == ERR_PARAM);
    CHECK(register_for_webinar(WEBINAR_REGISTRATION_JSON, NULL) == ERR_PARAM);
    CHECK(register_for_webinar((enum WebinarRegistrationEncoding)99, &registration) == ERR_PARAM);
    CHECK(transfers == previous + 5);
    return 0;
}

int main(void)
{
    char key[] = "test /+";
    init(key, 0);
    json_object *fields = json_object_new_object();
    for (size_t i = 1; i < sizeof(input) / sizeof(input[0]); ++i)
        json_object_object_add(fields, input[i][0], json_object_new_string(input[i][1]));

    expected_url = ENDPOINT "?plan=a%2Fb%20%2B";
    reply = "{ \"status\": true, \"member_id\": 51, \"max_routes\": 8 }";
    CHECK(register_account(REGISTRATION_MULTIPART, "a/b +", NULL, 0, fields) == 0);
    CHECK(!mismatch && !attached && detaches == 1 && !strcmp(getRawResponse(), reply));
    json_object *retained = json_object_get(getJSONResponse());
    json_object *id = NULL;
    CHECK(json_object_object_get_ex(retained, "member_id", &id) && json_object_get_int(id) == 51);

    int selector = 0;
    expected_url = ENDPOINT "?plan=fleet&member_type=0&api_key=test%20%2F%2B";
    expected_body = "chkTerms=1&strIndustry=Field+work&strFirstName=A%2BB&strLastName=C%26D"
                    "&strEmail=name%40example.invalid&format=json&device_type=web"
                    "&strPassword_1=test%2F%3D+value&strPassword_2=test%2F%3D+value";
    reply = "{\"status\":false}";
    CHECK(register_account(REGISTRATION_URLENCODED, "fleet", &selector, 1, fields) == 0);
    CHECK(!mismatch && transfers == 2 && !strcmp(getRawResponse(), reply) && getJSONResponse());
    CHECK(json_object_object_length(fields) == 8);
    http_status = 403;
    CHECK(register_account(REGISTRATION_URLENCODED, "fleet", &selector, 1, fields) == ERR_CURL_RESP);
    CHECK(!mismatch && !getRawResponse() && !getJSONResponse());
    CHECK(getErrorMessage() && strstr(getErrorMessage(), "Account registration"));
    http_status = 200;

    CHECK(register_account(REGISTRATION_MULTIPART, "x", &selector, 0, fields) == ERR_PARAM);
    CHECK(register_account(REGISTRATION_URLENCODED, "", NULL, 1, fields) == ERR_PARAM);
    CHECK(register_account(REGISTRATION_URLENCODED, "x", NULL, 2, fields) == ERR_PARAM);
    CHECK(register_account(REGISTRATION_URLENCODED, "x", NULL, 1, NULL) == ERR_PARAM);
    json_object_object_add(fields, "chkTerms", json_object_new_string("1"));
    CHECK(register_account(REGISTRATION_URLENCODED, "x", NULL, 0, fields) == ERR_PARAM);
    json_object_object_del(fields, "chkTerms");
    json_object_object_add(fields, "strCompany", json_object_new_int(3));
    CHECK(register_account(REGISTRATION_URLENCODED, "x", NULL, 0, fields) == ERR_PARAM);
    json_object_object_add(fields, "strCompany", json_object_new_string_len("a\0b", 3));
    CHECK(register_account(REGISTRATION_URLENCODED, "x", NULL, 0, fields) == ERR_PARAM);
    CHECK(transfers == 3);
    json_object_put(fields);
    cleanUp();

    char empty_key[] = "";
    init(empty_key, 0);
    fields = json_tokener_parse("{\"plan\":\"fleet\",\"strPhone\":\"+1\",\"strCompany\":\"A B\","
                                "\"industry\":\"field\",\"business_member_type\":\"driver\"}");
    expected_url = ENDPOINT "?plan=fleet";
    expected_body = "chkTerms=0&plan=fleet&strPhone=%2B1&strCompany=A+B&industry=field&business_member_type=driver";
    reply = "registration declined";
    CHECK(register_account(REGISTRATION_URLENCODED, "fleet", NULL, 0, fields) == 0);
    CHECK(!mismatch && transfers == 4 && !strcmp(getRawResponse(), reply) && !getJSONResponse());
    CHECK(json_object_object_get_ex(retained, "member_id", &id) && json_object_get_int(id) == 51);
    json_object_put(retained);
    json_object_put(fields);
    cleanUp();
    init(key, 0);
    int result = check_webinar_registration();
    cleanUp();
    return result;
}
