#include <curl/curl.h>
#include <route4me.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#define REVIEWS "https://wh.route4me.com/modules/api/v5.0/driver-reviews"
#define KEY "api_key=sample%2B%2F"
#define COUNT(a) (sizeof(a) / sizeof((a)[0]))
#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "Driver review check failed at line %d: %s\n", __LINE__, #expr); \
    result = 1; goto done; \
} } while (0)

static const char *path, *method, *payload, *reply;
static const char *const *fields;
static size_t field_count;
static int bearer, transfers, mismatch;
static long status;
static char *redirect;
static const char *url, *actual_method, *actual_body;
static struct curl_slist *headers;
static curl_write_callback writer;
static void *context;

static void expect(const char *endpoint, const char *verb, const char *body,
                   const char *const *query, size_t count, int use_bearer, long code, const char *response)
{
    path = endpoint;
    method = verb;
    payload = body;
    fields = query;
    field_count = count;
    bearer = use_bearer;
    status = code;
    reply = response;
    transfers = mismatch = 0;
    url = actual_body = NULL;
    actual_method = "GET";
    writer = NULL;
    context = NULL;
    redirect = NULL;
}

/* Distinct fields may be reordered. Values for repeated names retain their order. */
static int matches_url(void)
{
    if (!url || !path)
        return 0;
    if (!field_count)
        return !strcmp(url, path);
    size_t prefix = strlen(path);
    unsigned char seen[24] = {0};
    if (field_count > COUNT(seen) || strncmp(url, path, prefix) || url[prefix] != '?')
        return 0;
    size_t matched = 0;
    for (const char *field = url + prefix + 1; *field;) {
        size_t length = strcspn(field, "&"), name_length = strcspn(field, "=&");
        size_t i = 0;
        for (; i < field_count; ++i) {
            if (!seen[i] && !strncmp(field, fields[i], name_length) && fields[i][name_length] == '=')
                break;
        }
        if (i == field_count || strlen(fields[i]) != length || memcmp(field, fields[i], length))
            return 0;
        seen[i] = 1;
        ++matched;
        field += length;
        if (*field) {
            ++field;
            if (!*field)
                return 0;
        }
    }
    return matched == field_count;
}

CURLcode __wrap_curl_easy_setopt(CURL *handle, CURLoption option, ...)
{
    (void)handle;
    va_list args;
    va_start(args, option);
    switch (option) {
        case CURLOPT_URL: url = va_arg(args, const char *); break;
        case CURLOPT_POST: if (va_arg(args, long)) actual_method = "POST"; break;
        case CURLOPT_CUSTOMREQUEST: actual_method = va_arg(args, const char *); break;
        case CURLOPT_POSTFIELDS: actual_body = va_arg(args, const char *); break;
        case CURLOPT_HTTPHEADER: headers = va_arg(args, struct curl_slist *); break;
        case CURLOPT_WRITEFUNCTION: writer = va_arg(args, curl_write_callback); break;
        case CURLOPT_WRITEDATA: context = va_arg(args, void *); break;
        case CURLOPT_MIMEPOST: mismatch = 1; break;
        case CURLOPT_FOLLOWLOCATION: if (va_arg(args, long)) mismatch = 1; break;
        default: break;
    }
    va_end(args);
    return CURLE_OK;
}

CURLcode __wrap_curl_easy_getinfo(CURL *handle, CURLINFO info, ...)
{
    (void)handle;
    va_list args;
    va_start(args, info);
    switch (info) {
        case CURLINFO_RESPONSE_CODE: *va_arg(args, long *) = status; break;
        case CURLINFO_REDIRECT_URL: *va_arg(args, char **) = redirect; break;
        default: va_end(args); return CURLE_UNKNOWN_OPTION;
    }
    va_end(args);
    return CURLE_OK;
}

CURLcode __wrap_curl_easy_perform(CURL *handle)
{
    (void)handle;
    ++transfers;
    if (!matches_url() || !actual_method || strcmp(method, actual_method) ||
        (payload ? !actual_body || strcmp(payload, actual_body) : actual_body != NULL))
        mismatch = 1;
    int auth = 0, accept = 0, content = 0;
    for (const struct curl_slist *h = headers; h; h = h->next) {
        if (!strcmp(h->data, "Authorization: Bearer sample+/")) ++auth;
        else if (!strcmp(h->data, "Accept: application/json")) ++accept;
        else if (!strcmp(h->data, "Content-Type: application/json")) ++content;
        else mismatch = 1;
    }
    if (auth != bearer || accept != (bearer || payload) || content != (payload != NULL))
        mismatch = 1;
    size_t length = strlen(reply);
    return writer && writer((char *)reply, 1, length, context) == length ? CURLE_OK : CURLE_WRITE_ERROR;
}

static int matched(void)
{
    return !mismatch && transfers == 1 && !headers;
}

static int check_settings_upload(void)
{
    int result = 0;
    const char endpoint[] = REVIEWS "/settings/upload";
    const char *const query[] = {KEY};
    const char settings[] = "{ \"question\":\"How was delivery?\", \"logo_background_color\":\"\" }\n";
    const char rejected[] = "{\"status\":false,\"code\":406,\"exit_code\":1,\"messages\":{\"question\":[\"Already configured\"]}}";
    const char invalid_logo[] = "{\"status\":false,\"code\":406,\"exit_code\":1,\"messages\":{\"logo_picture\":[\"Invalid image\"]}}";
    const char ack[] = "{\"status\":true,\"code\":9007199254740993,\"exit_code\":0,\"messages\":{},\"extra\":1}";
    long http = -1;
    json_object *field = NULL;
    expect(endpoint, "POST", settings, query, COUNT(query), 0, 201, ack);
    CHECK(upload_driver_review_settings_v5(settings, &http) == 0 && matched() && http == 201 &&
          !strcmp(getRawResponse(), ack) && json_object_object_get_ex(getJSONResponse(), "code", &field) &&
          json_object_get_int64(field) == INT64_C(9007199254740993) &&
          json_object_object_get_ex(getJSONResponse(), "extra", &field));
    expect(endpoint, "POST", settings, query, COUNT(query), 0, 200, rejected);
    CHECK(upload_driver_review_settings_v5(settings, &http) == ERR_API && matched() && http == 200 &&
          getErrorCode() == ERR_API && !strcmp(getRawResponse(), rejected) &&
          json_object_object_get_ex(getJSONResponse(), "messages", &field) && json_object_object_get_ex(field, "question", &field));
    expect(endpoint, "POST", "{}", query, COUNT(query), 0, 406, invalid_logo);
    CHECK(upload_driver_review_settings_v5("{}", &http) == ERR_CURL_RESP && matched() && http == 406 &&
          !getJSONResponse() && getRawResponse() && !strcmp(getRawResponse(), invalid_logo));
    expect(endpoint, "POST", "{}", query, COUNT(query), 0, 303, "{}");
    redirect = "https://example.invalid/unused";
    CHECK(upload_driver_review_settings_v5("{}", &http) == ERR_CURL_RESP && matched() && http == 303);
    const char *bad_ack[] = {"[]", "", "{} tail", "{\"status\":1}", "{\"code\":[]}",
                             "{\"messages\":[]}", "{\"messages\":{\"question\":[false]}}"};
    for (size_t i = 0; i < COUNT(bad_ack); ++i) {
        expect(endpoint, "POST", "{}", query, COUNT(query), 0, 200, bad_ack[i]);
        CHECK(upload_driver_review_settings_v5("{}", &http) == ERR_JSON && matched() && http == 200 && !getJSONResponse());
    }
    expect(endpoint, "POST", "{}", query, COUNT(query), 0, 200, "{\"status\":null,\"code\":null,\"messages\":null}");
    CHECK(upload_driver_review_settings_v5("{}", NULL) == 0 && matched() && !getErrorCode() && getJSONResponse());
    expect(endpoint, "POST", "{}", query, COUNT(query), 0, 200, "{}");
    CHECK(upload_driver_review_settings_v5("{}", &http) == 0 && matched() && http == 200);
    expect(NULL, "POST", NULL, NULL, 0, 0, 200, "{}");
    const char *bad_inputs[] = {NULL, "", "[]", "{} trailing", "{\"question\":1}", "{\"logo_background_color\":false}"};
    for (size_t i = 0; i < COUNT(bad_inputs); ++i)
        CHECK(upload_driver_review_settings_v5(bad_inputs[i], &http) == ERR_PARAM && !transfers && !http);
done:
    return result;
}

int main(void)
{
    int result = 0;
    char key[] = "sample+/";
    init(key, 0);
    CHECK(check_settings_upload() == 0);
    const char *const key_only[] = {KEY};
    const char *const filters[] = {KEY, "comments=presence", "start=2022-01-01", "end=2022-02-01",
        "text=A%20%26%20B", "tracking_number=ref%20%2F%2B", "rating=5", "rating=2",
        "member_ids=4294967301", "member_ids=17", "page=2", "per_page=20"};
    int ratings[] = {5, 2};
    int64_t member_ids[] = {INT64_C(4294967301), 17};
    struct DriverReviewQuery query = {.comments = "presence", .start = "2022-01-01", .end = "2022-02-01",
        .text = "A & B", .tracking_number = "ref /+", .ratings = ratings, .rating_count = COUNT(ratings),
        .member_ids = member_ids, .member_id_count = COUNT(member_ids), .page = 2, .per_page = 20};
    const char item[] = REVIEWS "/r%20%2F%3F%26";
    const char record[] = "{\"rating_id\":\"r /?&\",\"review\":\"Good\",\"rating\":5}";
    const char body[] = "{ \"rating\" : 5, \"review\":\"Good\" }\n";
    const char paged[] = "{\"data\":[{\"rating\":5}],\"simple_pagination\":{\"current_page\":2},"
                         "\"total\":[{\"type\":5,\"quantity\":1}]}";
    json_object *field = NULL;

    expect(REVIEWS, "GET", NULL, filters, COUNT(filters), 0, 200, paged);
    CHECK(list_driver_reviews_v5(DRIVER_REVIEW_QUERY_KEY, &query) == 0 && matched());
    CHECK(getRawResponse() && !strcmp(getRawResponse(), paged));
    CHECK(json_object_object_get_ex(getJSONResponse(), "data", &field) && json_object_array_length(field) == 1);
    CHECK(json_object_object_get_ex(getJSONResponse(), "total", &field) && json_object_array_length(field) == 1);
    CHECK(json_object_object_get_ex(getJSONResponse(), "simple_pagination", &field));
    json_object *page = NULL;
    CHECK(json_object_object_get_ex(field, "current_page", &page) && json_object_get_int(page) == 2);
    expect(REVIEWS, "GET", NULL, NULL, 0, 1, 200, paged);
    CHECK(list_driver_reviews_v5(DRIVER_REVIEW_BEARER, NULL) == 0 && matched());
    expect(item, "GET", NULL, key_only, COUNT(key_only), 0, 200, record);
    CHECK(get_driver_review_v5(DRIVER_REVIEW_QUERY_KEY, "r /?&") == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "rating_id", &field) && !strcmp(json_object_get_string(field), "r /?&"));
    expect(item, "GET", NULL, NULL, 0, 1, 200, record);
    CHECK(get_driver_review_v5(DRIVER_REVIEW_BEARER, "r /?&") == 0 && matched());
    expect(REVIEWS, "POST", body, key_only, COUNT(key_only), 0, 201, record);
    CHECK(create_driver_review_v5(DRIVER_REVIEW_QUERY_KEY, body) == 0 && matched());
    expect(REVIEWS, "POST", body, NULL, 0, 1, 201, record);
    CHECK(create_driver_review_v5(DRIVER_REVIEW_BEARER, body) == 0 && matched());
    expect(item, "PUT", body, NULL, 0, 1, 200, record);
    CHECK(update_driver_review_v5(DRIVER_REVIEW_BEARER, "r /?&", REQ_PUT, body) == 0 && matched());
    expect(item, "PATCH", body, key_only, COUNT(key_only), 0, 200, record);
    CHECK(update_driver_review_v5(DRIVER_REVIEW_QUERY_KEY, "r /?&", REQ_PATCH, body) == 0 && matched());

    const char *const tracking[] = {KEY, "tracking_number=ref%20%2F%2B"};
    expect(REVIEWS "/settings/get", "GET", NULL, tracking, COUNT(tracking), 0, 200, "{\"data\":{}}");
    CHECK(get_driver_review_settings_v5("ref /+") == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "data", &field));
    expect(REVIEWS "/settings/get-by-member", "GET", NULL, key_only, COUNT(key_only), 0, 200, "{\"question\":\"How was delivery?\"}");
    CHECK(get_member_driver_review_settings_v5() == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "question", &field));
    expect(item, "PUT", body, NULL, 0, 1, 303, "{}");
    redirect = "https://example.invalid/unused";
    CHECK(update_driver_review_v5(DRIVER_REVIEW_BEARER, "r /?&", REQ_PUT, body) == ERR_CURL_RESP && matched());
    CHECK(!getJSONResponse());
    expect(REVIEWS, "POST", body, key_only, COUNT(key_only), 0, 400, "{\"error\":\"invalid\"}");
    CHECK(create_driver_review_v5(DRIVER_REVIEW_QUERY_KEY, body) == ERR_CURL_RESP && matched());
    expect(REVIEWS, "GET", NULL, NULL, 0, 1, 200, "{} trailing");
    CHECK(list_driver_reviews_v5(DRIVER_REVIEW_BEARER, NULL) == ERR_JSON && matched() && !getJSONResponse());
    CHECK(getRawResponse() && !strcmp(getRawResponse(), reply));
    expect(REVIEWS, "GET", NULL, NULL, 0, 1, 200, paged);
    CHECK(list_driver_reviews_v5(DRIVER_REVIEW_BEARER, NULL) == 0 && matched());

    expect(NULL, "GET", NULL, NULL, 0, 0, 200, "{}");
    CHECK(list_driver_reviews_v5((enum DriverReviewAuth)99, NULL) == ERR_PARAM);
    struct DriverReviewQuery bad = {.rating_count = 1};
    CHECK(list_driver_reviews_v5(DRIVER_REVIEW_QUERY_KEY, &bad) == ERR_PARAM);
    bad = (struct DriverReviewQuery){.member_id_count = 1};
    CHECK(list_driver_reviews_v5(DRIVER_REVIEW_QUERY_KEY, &bad) == ERR_PARAM);
    bad = (struct DriverReviewQuery){.page = -1};
    CHECK(list_driver_reviews_v5(DRIVER_REVIEW_QUERY_KEY, &bad) == ERR_PARAM);
    bad = (struct DriverReviewQuery){.comments = "other"};
    CHECK(list_driver_reviews_v5(DRIVER_REVIEW_QUERY_KEY, &bad) == ERR_PARAM);
    CHECK(get_driver_review_v5(DRIVER_REVIEW_BEARER, "..") == ERR_PARAM);
    CHECK(create_driver_review_v5(DRIVER_REVIEW_BEARER, NULL) == ERR_PARAM);
    CHECK(update_driver_review_v5(DRIVER_REVIEW_QUERY_KEY, "r", REQ_DELETE, body) == ERR_PARAM);
    CHECK(update_driver_review_v5(DRIVER_REVIEW_QUERY_KEY, NULL, REQ_PATCH, body) == ERR_PARAM);
    CHECK(update_driver_review_v5(DRIVER_REVIEW_QUERY_KEY, "r", REQ_PUT, "") == ERR_PARAM);
    CHECK(get_driver_review_settings_v5("") == ERR_PARAM && !transfers);
    cleanUp();
    char empty_key[] = "";
    init(empty_key, 0);
    long http = -1;
    expect(NULL, "POST", NULL, NULL, 0, 0, 200, "{}");
    CHECK(upload_driver_review_settings_v5("{}", &http) == ERR_PARAM && !http && !transfers);
done:
    cleanUp();
    return result;
}
