#include <curl/curl.h>
#include <route4me.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#define JOBS "https://wh.route4me.com/modules/api/v5.0/automatic-territories"
#define LIST "https://wh.route4me.com/modules/api/v5.0/territories"
#define AVOIDANCE "https://wh.route4me.com/modules/api/v5.0/avoidance"
#define UPDATE "https://api.route4me.com/api.v4/territory.php"
#define AUTH "api_key=offline%20%26%20key"

static const char *expected_url, *alternate_url, *expected_method, *expected_body, *reply;
static const char *url, *custom_method, *body;
static int post, transfers, releases, mismatch;
static long http_status;
static struct curl_slist *headers, *owned_headers;
static curl_write_callback write_response;
static void *response_data;

static void expect(const char *first, const char *alternate, const char *method,
                   const char *payload, const char *response)
{
    expected_url = first;
    alternate_url = alternate;
    expected_method = method;
    expected_body = payload;
    reply = response;
    http_status = 200;
    url = custom_method = body = NULL;
    write_response = NULL;
    response_data = NULL;
    post = transfers = releases = mismatch = 0;
}

CURLcode __wrap_curl_easy_setopt(CURL *handle, CURLoption option, ...)
{
    (void)handle;
    va_list args;
    va_start(args, option);
    switch (option) {
        case CURLOPT_URL: url = va_arg(args, const char *); break;
        case CURLOPT_CUSTOMREQUEST: custom_method = va_arg(args, const char *); break;
        case CURLOPT_POST: post = va_arg(args, long) != 0; break;
        case CURLOPT_POSTFIELDS: body = va_arg(args, const char *); break;
        case CURLOPT_WRITEFUNCTION: write_response = va_arg(args, curl_write_callback); break;
        case CURLOPT_WRITEDATA: response_data = va_arg(args, void *); break;
        case CURLOPT_HTTPHEADER:
            headers = va_arg(args, struct curl_slist *);
            if (headers) {
                if (owned_headers)
                    mismatch = 1;
                owned_headers = headers;
            }
            break;
        case CURLOPT_MIMEPOST: mismatch = 1; break;
        default: break;
    }
    va_end(args);
    return CURLE_OK;
}

void __real_curl_slist_free_all(struct curl_slist *);

CURLcode __wrap_curl_easy_getinfo(CURL *handle, CURLINFO info, ...)
{
    (void)handle;
    va_list args;
    va_start(args, info);
    switch (info) {
        case CURLINFO_RESPONSE_CODE: *va_arg(args, long *) = http_status; break;
        case CURLINFO_REDIRECT_URL: *va_arg(args, char **) = NULL; break;
        default: va_end(args); return CURLE_UNKNOWN_OPTION;
    }
    va_end(args);
    return CURLE_OK;
}

void __wrap_curl_slist_free_all(struct curl_slist *list)
{
    if (list) {
        if (list != owned_headers || headers != NULL)
            mismatch = 1;
        owned_headers = NULL;
        ++releases;
    }
    __real_curl_slist_free_all(list);
}

CURLcode __wrap_curl_easy_perform(CURL *handle)
{
    (void)handle;
    ++transfers;
    if (!expected_method || !reply) {
        mismatch = 1;
        return CURLE_OK;
    }
    const char *method = custom_method ? custom_method : (post ? "POST" : "GET");
    if (!url || (strcmp(url, expected_url) && (!alternate_url || strcmp(url, alternate_url))) ||
        strcmp(method, expected_method))
        mismatch = 1;
    if (expected_body) {
        if (!body || strcmp(body, expected_body) || !headers || !headers->data ||
            strcmp(headers->data, "Content-Type: application/json") || headers->next)
            mismatch = 1;
    } else if (body || headers) {
        mismatch = 1;
    }
    size_t len = strlen(reply);
    if (!write_response || write_response((char *)reply, 1, len, response_data) != len)
        mismatch = 1;
    return CURLE_OK;
}

static int request_matched(void)
{
    return !mismatch && transfers == 1 && !headers && !owned_headers &&
           releases == (expected_body != NULL);
}

static int matched(void)
{
    return request_matched() && getRawResponse() && strcmp(getRawResponse(), reply) == 0;
}

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "Territory check failed at line %d: %s\n", __LINE__, #condition); \
        result = 1; \
        goto done; \
    } \
} while (0)

int main(void)
{
    char key[] = "offline & key";
    const char updated[] = "{ \"territory_name\" : \"Team A\" }";
    const char job[] = "{\"addresses\":[{\"id\":1,\"lat\":40,\"lng\":-74}],\"mode\":0,\"params\":[]}";
    json_object *job_id = NULL;
    int result = 0;
    init(key, 0);

    expect(UPDATE "?" AUTH "&territory_id=a%20%26%2Fb",
           UPDATE "?territory_id=a%20%26%2Fb&" AUTH, "PUT", updated, "{\"status\":true}");
    CHECK(update_territory("a &/b", updated) == 0 && matched());

    expect(JOBS "?" AUTH, NULL, "POST", job, "{\"job_id\":\"17\"}");
    CHECK(create_automatic_territories_job(job) == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "job_id", &job_id));
    CHECK(json_object_is_type(job_id, json_type_string) && !strcmp(json_object_get_string(job_id), "17"));

    expect(JOBS "/job-tracker/status/job%2F17%20%26%20a?" AUTH,
           NULL, "GET", NULL, "1");
    CHECK(get_automatic_territories_job_status("job/17 & a") == 0 && matched());
    CHECK(json_object_is_type(getJSONResponse(), json_type_int) && json_object_get_int(getJSONResponse()) == 1);

    expect(JOBS "/job-tracker/result/job%2F17%20%26%20a?" AUTH,
           NULL, "GET", NULL, "[{\"territory_id\":17}]");
    CHECK(get_automatic_territories_job_result("job/17 & a") == 0 && matched());
    CHECK(json_object_is_type(getJSONResponse(), json_type_array) && json_object_array_length(getJSONResponse()) == 1);

    expect(LIST "?" AUTH "&addresses=1", LIST "?addresses=1&" AUTH, "GET", NULL, "[]");
    CHECK(get_territories_with_addresses() == 0 && matched());
    CHECK(json_object_is_type(getJSONResponse(), json_type_array) && json_object_array_length(getJSONResponse()) == 0);

    const char all_territories[] = "https://www.route4me.com/api.v4/territory.php?" AUTH;
    expect(all_territories, NULL, "GET", NULL, "bad json");
    CHECK(get_all_territories() == ERR_JSON && matched());
    expect(all_territories, NULL, "GET", NULL, "[ ]");
    CHECK(get_all_territories() == 0 && matched() && !getErrorCode());
    CHECK(json_object_is_type(getJSONResponse(), json_type_array) && json_object_array_length(getJSONResponse()) == 0);
    expect(all_territories, NULL, "GET", NULL, "[ { \"territory_id\": \"t1\" }, { \"territory_id\": \"t2\" } ]");
    CHECK(get_all_territories() == 0 && matched() && json_object_array_length(getJSONResponse()) == 2);

    expect(LIST "?" AUTH "&addresses=1", LIST "?addresses=1&" AUTH, "GET", NULL, "[broken");
    CHECK(get_territories_with_addresses() == ERR_JSON && matched());

    expect(AVOIDANCE "?" AUTH, NULL, "GET", NULL,
           "{\"results\":[{\"territory_id\":\"z-1\",\"territory_name\":\"School\"}]}");
    CHECK(list_avoidance_zones_v5() == 0 && matched());
    json_object *zones = NULL, *id = NULL;
    CHECK(json_object_object_get_ex(getJSONResponse(), "results", &zones));
    CHECK(json_object_is_type(zones, json_type_array) && json_object_array_length(zones) == 1);
    CHECK(json_object_object_get_ex(json_object_array_get_idx(zones, 0), "territory_id", &id));
    CHECK(json_object_is_type(id, json_type_string) && !strcmp(json_object_get_string(id), "z-1"));

    expect(AVOIDANCE "?" AUTH, NULL, "GET", NULL, "{\"results\":[]}trailing");
    CHECK(list_avoidance_zones_v5() == ERR_JSON && matched() && !getJSONResponse());

    expect(AVOIDANCE "?" AUTH, NULL, "GET", NULL, "{\"error\":\"denied\"}");
    http_status = 403;
    CHECK(list_avoidance_zones_v5() == ERR_CURL_RESP && request_matched() && !getJSONResponse());

    expect(AVOIDANCE "?" AUTH, NULL, "GET", NULL, "");
    CHECK(list_avoidance_zones_v5() == ERR_CURL_EMPTY && request_matched() && !getJSONResponse());

    expect(AVOIDANCE "?" AUTH, NULL, "GET", NULL, "{\"results\":[]}");
    CHECK(list_avoidance_zones_v5() == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "results", &zones));
    CHECK(json_object_is_type(zones, json_type_array) && json_object_array_length(zones) == 0);

    expect(NULL, NULL, NULL, NULL, NULL);
    CHECK(update_territory(NULL, updated) == ERR_PARAM && update_territory("", updated) == ERR_PARAM);
    CHECK(update_territory("1", NULL) == ERR_PARAM && update_territory("1", "") == ERR_PARAM);
    CHECK(create_automatic_territories_job(NULL) == ERR_PARAM && create_automatic_territories_job("") == ERR_PARAM);
    const char *invalid[] = {NULL, "", ".", ".."};
    for (size_t i = 0; i < sizeof(invalid) / sizeof(invalid[0]); ++i) {
        CHECK(get_automatic_territories_job_status(invalid[i]) == ERR_PARAM);
        CHECK(get_automatic_territories_job_result(invalid[i]) == ERR_PARAM);
    }
    CHECK(transfers == 0 && !mismatch && !owned_headers);
done:
    cleanUp();
    return result;
}
