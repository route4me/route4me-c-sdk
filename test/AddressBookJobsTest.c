#include <curl/curl.h>
#include <route4me.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#define BASE "https://wh.route4me.com/modules/api/v5.0/address-book/addresses/"
#define KEY "?api_key=off%20%2F%26"
#define CHECK(expression) do { if (!(expression)) { \
    fprintf(stderr, "Job check failed at line %d: %s\n", __LINE__, #expression); \
    cleanUp(); return 1; \
} } while (0)

static const char *expected_url, *expected_method, *expected_body, *reply, *header_location;
static const char *url, *method, *body;
static curl_write_callback write_reply;
static void *write_data;
static struct curl_slist *headers;
static long status;
static int transfers, mismatch, bearer;

static void expect(const char *endpoint, const char *verb, const char *payload,
                   long code, const char *response, const char *location)
{
    expected_url = endpoint;
    expected_method = verb;
    expected_body = payload;
    status = code;
    reply = response;
    header_location = location;
    url = body = NULL;
    method = "GET";
    write_reply = NULL;
    write_data = NULL;
    transfers = mismatch = 0;
    bearer = 0;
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
        case CURLOPT_WRITEFUNCTION: write_reply = va_arg(args, curl_write_callback); break;
        case CURLOPT_WRITEDATA: write_data = va_arg(args, void *); break;
        case CURLOPT_FOLLOWLOCATION: if (va_arg(args, long)) mismatch = 1; break;
        default: break;
    }
    va_end(args);
    return CURLE_OK;
}

CURLcode __wrap_curl_easy_perform(CURL *handle)
{
    (void)handle;
    ++transfers;
    int content_type = 0, accept = 0, authorization = 0;
    for (struct curl_slist *header = headers; header; header = header->next) {
        if (!strcmp(header->data, "Content-Type: application/json")) ++content_type;
        else if (!strcmp(header->data, "Accept: application/json")) ++accept;
        else if (!strcmp(header->data, "Authorization: Bearer off /&")) ++authorization;
        else mismatch = 1;
    }
    if (!url || !expected_url || strcmp(url, expected_url) ||
        !method || strcmp(method, expected_method) || !body || strcmp(body, expected_body) ||
        content_type != 1 || accept != 1 || authorization != bearer || !write_reply || !write_data) {
        mismatch = 1;
        return CURLE_OK;
    }
    size_t length = strlen(reply);
    if (length && write_reply((char *)reply, 1, length, write_data) != length)
        mismatch = 1;
    return CURLE_OK;
}

CURLcode __wrap_curl_easy_getinfo(CURL *handle, CURLINFO info, ...)
{
    (void)handle;
    va_list args;
    va_start(args, info);
    if (info == CURLINFO_RESPONSE_CODE) {
        *va_arg(args, long *) = status;
    } else if (info == CURLINFO_REDIRECT_URL) {
        /* A generic PUT would follow this URL on a redirect. */
        *va_arg(args, char **) = status == 303 ? "https://unused.invalid/job" : NULL;
    } else {
        mismatch = 1;
    }
    va_end(args);
    return CURLE_OK;
}

CURLHcode __wrap_curl_easy_header(CURL *handle, const char *name, size_t index, unsigned int origin,
                                  int request, struct curl_header **out)
{
    (void)handle;
    static struct curl_header value;
    if (strcmp(name, "Location") || index || origin != CURLH_HEADER || request != -1)
        mismatch = 1;
    *out = NULL;
    if (!header_location)
        return CURLHE_MISSING;
    value.name = "Location";
    value.value = (char *)header_location;
    *out = &value;
    return CURLHE_OK;
}

static int matched(void)
{
    return !mismatch && transfers == 1 && !headers;
}

int main(void)
{
    char key[] = "off /&";
    init(key, 0);
    const struct {
        enum AddressBookJobOperation op;
        const char *url, *method, *payload;
    } jobs[] = {
        {ADDRESS_BOOK_EXPORT_IDS, BASE "export" KEY, "POST",
         "{ \"ids\":[4,4,9], \"filename\":\"contacts.csv\" }"},
        {ADDRESS_BOOK_EXPORT_AREA_IDS, BASE "export-by-area-ids" KEY, "POST",
         "{\"territory_ids\":[11],\"filename\":\"area.csv\"}"},
        {ADDRESS_BOOK_EXPORT_AREAS, BASE "export-by-areas" KEY, "POST",
         "{\"filter\":{\"selected_areas\":[],\"filename\":\"selected.csv\"}}"},
        {ADDRESS_BOOK_UPDATE_AREAS, BASE "update-by-areas" KEY, "PUT",
         "{\"filter\":{\"selected_areas\":[]},\"data\":{\"address_alias\":\"new\"}}"}
    };
    struct AddressBookJobResult result = {0};
    for (size_t i = 0; i < sizeof(jobs) / sizeof(jobs[0]); ++i) {
        const char *location = i == 1 ? NULL : "/jobs/17?view=status";
        const char *response = i % 2 ? "" : "{\"status\":true}";
        expect(jobs[i].url, jobs[i].method, jobs[i].payload, i == 0 ? 200 : 202, response, location);
        CHECK(submit_address_book_job_v5(jobs[i].op, ADDRESS_JOB_QUERY_KEY, jobs[i].payload, &result) == 0 && matched());
        CHECK(result.http_status == status);
        CHECK(location ? result.location && !strcmp(location, result.location) : !result.location);
        CHECK(getRawResponse() && !strcmp(getRawResponse(), response));
        if (*response) {
            json_object *body_status = NULL;
            CHECK(json_object_object_get_ex(getJSONResponse(), "status", &body_status));
            CHECK(json_object_is_type(body_status, json_type_boolean) && json_object_get_boolean(body_status));
        } else {
            CHECK(!getJSONResponse());
        }
    }

    expect(BASE "export-by-areas", "POST", jobs[2].payload, 202, "", "/jobs/bearer");
    bearer = 1;
    CHECK(submit_address_book_job_v5(jobs[2].op, ADDRESS_JOB_BEARER, jobs[2].payload, &result) == 0 && matched());
    CHECK(result.http_status == 202 && result.location && !strcmp(result.location, "/jobs/bearer"));
    expect(jobs[3].url, "PUT", jobs[3].payload, 303, "{\"redirect\":true}", "/job/redirect");
    CHECK(submit_address_book_job_v5(jobs[3].op, ADDRESS_JOB_QUERY_KEY, jobs[3].payload, &result) == ERR_CURL_RESP && matched());
    CHECK(result.http_status == 303 && getRawResponse() && !strcmp(getRawResponse(), reply));
    expect(jobs[0].url, "POST", jobs[0].payload, 406, "{\"error\":\"rejected\"}", NULL);
    CHECK(submit_address_book_job_v5(jobs[0].op, ADDRESS_JOB_QUERY_KEY, jobs[0].payload, &result) == ERR_CURL_RESP && matched());
    CHECK(result.http_status == 406 && !result.location && getRawResponse() && !strcmp(getRawResponse(), reply));
    expect(jobs[0].url, "POST", jobs[0].payload, 200, "{} trailing", NULL);
    CHECK(submit_address_book_job_v5(jobs[0].op, ADDRESS_JOB_QUERY_KEY, jobs[0].payload, &result) == ERR_JSON && matched());
    CHECK(result.http_status == 200 && !getJSONResponse() && getRawResponse() && !strcmp(getRawResponse(), reply));
    expect(jobs[2].url, "POST", jobs[2].payload, 200, "", NULL);
    CHECK(submit_address_book_job_v5(jobs[2].op, ADDRESS_JOB_QUERY_KEY, jobs[2].payload, &result) == ERR_CURL_EMPTY && matched());
    expect(jobs[2].url, "POST", jobs[2].payload, 204, "", NULL);
    CHECK(submit_address_book_job_v5(jobs[2].op, ADDRESS_JOB_QUERY_KEY, jobs[2].payload, &result) == ERR_CURL_EMPTY && matched());
    CHECK(result.http_status == 204 && !result.location);
    expect(jobs[2].url, "POST", jobs[2].payload, 202, "{}", "/jobs/fresh");
    CHECK(submit_address_book_job_v5(jobs[2].op, ADDRESS_JOB_QUERY_KEY, jobs[2].payload, &result) == 0 && matched());
    CHECK(result.location && !strcmp(result.location, "/jobs/fresh") && getJSONResponse());
    expect(NULL, NULL, NULL, 0, NULL, NULL);
    CHECK(submit_address_book_job_v5(jobs[0].op, (enum AddressJobAuth)-1, "{}", &result) == ERR_PARAM);
    CHECK(!result.http_status && !result.location && !transfers);
    CHECK(submit_address_book_job_v5((enum AddressBookJobOperation)-1, ADDRESS_JOB_QUERY_KEY, "{}", &result) == ERR_PARAM);
    CHECK(!result.http_status && !result.location);
    result = (struct AddressBookJobResult){200, "previous"};
    CHECK(submit_address_book_job_v5(jobs[0].op, ADDRESS_JOB_QUERY_KEY, NULL, &result) == ERR_PARAM && !result.http_status && !result.location);
    CHECK(submit_address_book_job_v5(jobs[0].op, ADDRESS_JOB_QUERY_KEY, "", &result) == ERR_PARAM);
    CHECK(submit_address_book_job_v5(jobs[0].op, ADDRESS_JOB_QUERY_KEY, "{}", NULL) == ERR_PARAM && !transfers);
    /* The pre-existing request retains its strict nonempty-response contract. */
    expect(jobs[2].url, "POST", jobs[2].payload, 202, "", "/jobs/legacy");
    CHECK(export_address_book_by_areas_v5(jobs[2].payload) == ERR_CURL_EMPTY && matched());
    cleanUp();
    return 0;
}
