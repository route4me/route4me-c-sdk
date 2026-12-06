#include <curl/curl.h>
#include <curl/mprintf.h>
#include <route4me.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ROUTES "https://wh.route4me.com/modules/api/v5.0/routes"
#define QUERY "?page=2&query=North%20%26%20West&notes=0&directions=1"

static const char *expected_url, *expected_body, *url, *body;
static curl_write_callback writer;
static void *writer_data;
static struct curl_slist *headers;
static int transfers, mismatch, post, query_key;
static const char *reply;
static long reply_status;
static int building_page;
static size_t full_formats, formatted_bytes, growths, escapes, fail_growth, fail_escape;

char *__wrap_curl_maprintf(const char *format, ...)
{
    va_list args;
    va_start(args, format);
    char *result = curl_mvaprintf(format, args);
    va_end(args);
    if (building_page && result && !strncmp(result, ROUTES "/", sizeof(ROUTES))) {
        ++full_formats;
        formatted_bytes += strlen(result);
    }
    return result;
}

void *__real_realloc(void *, size_t);
void *__wrap_realloc(void *ptr, size_t size)
{
    if (building_page && ++growths == fail_growth)
        return NULL;
    return __real_realloc(ptr, size);
}

char *__real_curl_easy_escape(CURL *, const char *, int);
char *__wrap_curl_easy_escape(CURL *handle, const char *value, int length)
{
    if (building_page && ++escapes == fail_escape)
        return NULL;
    return __real_curl_easy_escape(handle, value, length);
}

static void expect(const char *endpoint, const char *payload)
{
    expected_url = endpoint;
    expected_body = payload;
    url = body = NULL;
    writer = NULL;
    writer_data = NULL;
    transfers = mismatch = post = 0;
    query_key = 0;
    reply_status = 200;
    reply = "{\"data\":[{\"route_id\":\"a\"}]}";
}

static void expect_query_key(const char *payload, long status, const char *response)
{
    expect(ROUTES "/fallback/datatable?api_key=off%2B%26line", payload);
    query_key = 1;
    reply_status = status;
    reply = response;
}

CURLcode __wrap_curl_easy_setopt(CURL *handle, CURLoption option, ...)
{
    (void)handle;
    va_list args;
    va_start(args, option);
    switch (option) {
        case CURLOPT_URL:
            url = va_arg(args, const char *);
            building_page = 0;
            break;
        case CURLOPT_POST: post = va_arg(args, long) != 0; break;
        case CURLOPT_POSTFIELDS: body = va_arg(args, const char *); break;
        case CURLOPT_WRITEFUNCTION: writer = va_arg(args, curl_write_callback); break;
        case CURLOPT_WRITEDATA: writer_data = va_arg(args, void *); break;
        case CURLOPT_HTTPHEADER: headers = va_arg(args, struct curl_slist *); break;
        case CURLOPT_CUSTOMREQUEST:
        case CURLOPT_MIMEPOST: mismatch = 1; break;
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
    *va_arg(args, long *) = reply_status;
    va_end(args);
    return CURLE_OK;
}

CURLcode __wrap_curl_easy_perform(CURL *handle)
{
    (void)handle;
    ++transfers;
    if (!expected_url || !url || strcmp(url, expected_url) || post != (expected_body != NULL))
        mismatch = 1;
    if (query_key) {
        if (headers || !post || !body || !expected_body || strcmp(body, expected_body))
            mismatch = 1;
    } else if (!headers || !headers->data || strcmp(headers->data, "Authorization: Bearer offline")) {
        mismatch = 1;
    } else if (expected_body) {
        struct curl_slist *content_type = headers->next;
        if (!body || strcmp(body, expected_body) || !content_type || !content_type->data ||
            strcmp(content_type->data, "Content-Type: application/json") || content_type->next)
            mismatch = 1;
    } else if (headers->next || body) {
        mismatch = 1;
    }
    size_t size = strlen(reply);
    if (!writer || writer((char *)reply, 1, size, writer_data) != size)
        mismatch = 1;
    return CURLE_OK;
}

static int matched(void)
{
    json_object *data = NULL;
    return !mismatch && transfers == 1 && !headers &&
           getRawResponse() && !strcmp(getRawResponse(), reply) &&
           json_object_object_get_ex(getJSONResponse(), "data", &data) &&
           json_object_is_type(data, json_type_array) && json_object_array_length(data) == 1;
}

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr, "Route data table check failed at line %d: %s\n", __LINE__, #condition); \
    result = 1; goto done; \
} } while (0)

static int measured_page(const char *expected, enum RouteDataTableSource source, json_object *query,
                         size_t reject_growth, size_t reject_escape)
{
    expect(expected, NULL);
    full_formats = formatted_bytes = growths = escapes = 0;
    fail_growth = reject_growth;
    fail_escape = reject_escape;
    building_page = 1;
    int result = get_route_data_table_page(source, query);
    building_page = 0;
    return result;
}

static int measure_pages(enum RouteDataTableSource source, json_object *query)
{
    const char *endpoint = source == ROUTE_DATA_TABLE_DEFAULT ? ROUTES "/paginate" : ROUTES "/fallback/paginate";
    const char *label = source == ROUTE_DATA_TABLE_DEFAULT ? "regular" : "fallback";
    const size_t sizes[] = {0, 1, 4, 16, 64, 257};
    const char *const raw[] = {"", "North & East/%", "42", "caf\xc3\xa9"};
    const char *const encoded[] = {"", "North%20%26%20East%2F%25", "42", "caf%C3%A9"};
    char expected[17000];
    size_t used = strlen(endpoint), count = 0;
    memcpy(expected, endpoint, used + 1);
    for (size_t s = 0; s < sizeof(sizes) / sizeof(sizes[0]); ++s) {
        while (count < sizes[s]) {
            char name[24];
            snprintf(name, sizeof(name), "field_%zu", count);
            size_t pattern = count % 4;
            json_object *value = json_object_new_string(raw[pattern]);
            if (!value || json_object_object_add(query, name, value) != 0) {
                json_object_put(value);
                return 0;
            }
            int len = snprintf(expected + used, sizeof(expected) - used, "%c%s=%s",
                               count ? '&' : '?', name, encoded[pattern]);
            if (len < 0 || (size_t)len >= sizeof(expected) - used)
                return 0;
            used += (size_t)len;
            ++count;
        }
        int result = measured_page(expected, source, query, 0, 0);
        if (result || !matched() || escapes != count)
            return 0;
        if (count >= 16 && full_formats + growths > 16) {
            fprintf(stderr, "Route page URL growth exceeded its bound for %zu fields\n", count);
            return 0;
        }
        printf("route_page source=%s fields=%zu url_bytes=%zu full_formats=%zu formatted_bytes=%zu "
               "growths=%zu escapes=%zu\n", label, count, used, full_formats, formatted_bytes, growths, escapes);
    }
    size_t successful_growths = growths;
    for (size_t i = 1; i <= successful_growths; ++i) {
        if (measured_page(NULL, source, query, i, 0) != ERR_CURL || transfers || growths != i)
            return 0;
    }
    if (measured_page(NULL, source, query, 0, count) != ERR_CURL || transfers || escapes != count)
        return 0;
    if (measured_page(expected, source, query, 0, 0) != 0 || !matched())
        return 0;
    json_object *invalid = json_object_new_int(1);
    if (!invalid || json_object_object_add(query, "api_key", invalid) != 0) {
        json_object_put(invalid);
        return 0;
    }
    return measured_page(NULL, source, query, 0, 0) == ERR_PARAM && !transfers;
}

static int check_fallback_query_key(void)
{
    int result = 0;
    const char request[] = "{ \"query\":\"north & west\", \"filters\":{\"route_ids\":[\"r/2\",\"r1\"]},"
                           "\"directions\":false,\"notes\":true,\"page\":2,\"per_page\":10,"
                           "\"order_by\":[[\"route_name\",\"asc\"]],\"timezone\":\"UTC\" }\n";
    const char response[] = "{\"data\":[{\"route_id\":\"r/2\",\"route_name\":\"North loop\"}],\"total\":9}";
    json_object *field = NULL, *value = NULL;

    expect_query_key(request, 200, response);
    CHECK(get_fallback_route_data_table_query_key_v5(request) == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "data", &field) &&
          json_object_object_get_ex(json_object_array_get_idx(field, 0), "route_id", &value) &&
          !strcmp(json_object_get_string(value), "r/2"));
    CHECK(json_object_object_get_ex(getJSONResponse(), "total", &field) && json_object_get_int(field) == 9);
    expect_query_key("[]", 201, response);
    CHECK(get_fallback_route_data_table_query_key_v5("[]") == 0 && matched());
    expect_query_key(request, 200, "{\"errors\":[\"Unknown column\"]}");
    CHECK(get_fallback_route_data_table_query_key_v5(request) == ERR_API &&
          transfers == 1 && !mismatch && !headers && getErrorCode() == ERR_API && getErrorMessage());
    CHECK(getRawResponse() && !strcmp(getRawResponse(), reply) &&
          json_object_object_get_ex(getJSONResponse(), "errors", &field) &&
          json_object_is_type(field, json_type_array) && json_object_array_length(field) == 1);
    value = json_object_array_get_idx(field, 0);
    CHECK(json_object_is_type(value, json_type_string) && !strcmp(json_object_get_string(value), "Unknown column"));
    expect_query_key(request, 200, "{\"errors\":null,\"data\":[]}");
    CHECK(get_fallback_route_data_table_query_key_v5(request) == 0 &&
          transfers == 1 && !mismatch && !headers && !getErrorCode());
    CHECK(getRawResponse() && !strcmp(getRawResponse(), reply) &&
          json_object_object_get_ex(getJSONResponse(), "errors", &field) && !field);
    expect_query_key(request, 206, response);
    CHECK(get_fallback_route_data_table_query_key_v5(request) == ERR_CURL_RESP &&
          transfers == 1 && !mismatch && !headers && !getJSONResponse());
    expect_query_key(request, 403, response);
    CHECK(get_fallback_route_data_table_query_key_v5(request) == ERR_CURL_RESP &&
          transfers == 1 && !mismatch && !headers && !getJSONResponse());
    expect_query_key(request, 200, "{} trailing");
    CHECK(get_fallback_route_data_table_query_key_v5(request) == ERR_JSON &&
          transfers == 1 && !mismatch && !headers && !getJSONResponse());
    CHECK(getRawResponse() && !strcmp(getRawResponse(), reply));
    expect_query_key(request, 200, "");
    CHECK(get_fallback_route_data_table_query_key_v5(request) == ERR_JSON &&
          transfers == 1 && !mismatch && !headers && !getJSONResponse());
    expect_query_key(request, 204, "");
    CHECK(get_fallback_route_data_table_query_key_v5(request) == 0 &&
          transfers == 1 && !mismatch && !headers && !getErrorCode());
    CHECK(getRawResponse() && getRawResponse()[0] == '\0' && !getJSONResponse());
    expect_query_key(request, 202, "[{\"label\":\"North\"}]");
    CHECK(get_fallback_route_data_table_query_key_v5(request) == 0 &&
          transfers == 1 && !mismatch && !headers && !getErrorCode());
    CHECK(getRawResponse() && !strcmp(getRawResponse(), reply) &&
          json_object_is_type(getJSONResponse(), json_type_array) &&
          json_object_array_length(getJSONResponse()) == 1 &&
          json_object_object_get_ex(json_object_array_get_idx(getJSONResponse(), 0), "label", &value) &&
          !strcmp(json_object_get_string(value), "North"));
    expect_query_key("{}", 200, "{\"data\":[]}");
    CHECK(get_fallback_route_data_table_query_key_v5("{}") == 0 &&
          transfers == 1 && !mismatch && !headers && !getErrorCode());
    CHECK(json_object_object_get_ex(getJSONResponse(), "data", &field) &&
          json_object_is_type(field, json_type_array) && !json_object_array_length(field));
    expect(NULL, NULL);
    const char *invalid[] = {NULL, "", "1", "[{}]", "{} trailing"};
    for (size_t i = 0; i < sizeof(invalid) / sizeof(invalid[0]); ++i)
        CHECK(get_fallback_route_data_table_query_key_v5(invalid[i]) == ERR_PARAM && !transfers);
done:
    return result;
}

int main(void)
{
    char key[] = "offline";
    const char filters[] = "{ \"filters\" : [] }\n";
    const char query_text[] = "{\"page\":2,\"query\":\"North & West\",\"notes\":false,\"directions\":true}";
    json_object *query = json_tokener_parse(query_text);
    json_object *invalid = NULL;
    json_object *many = NULL;
    int result = 0;
    char empty_key[] = "", query_key_value[] = "off+&line";
    init(empty_key, 0);
    expect(NULL, NULL);
    CHECK(get_fallback_route_data_table_query_key_v5("{}") == ERR_PARAM && !transfers);
    cleanUp();
    init(query_key_value, 0);
    CHECK(check_fallback_query_key() == 0);
    cleanUp();
    init(key, 0);
    CHECK(query);
    many = json_object_new_object();
    CHECK(many && measure_pages(ROUTE_DATA_TABLE_DEFAULT, many));
    json_object_put(many);
    many = json_object_new_object();
    CHECK(many && measure_pages(ROUTE_DATA_TABLE_FALLBACK, many));

    expect(ROUTES "/datatable/config", NULL);
    CHECK(get_route_data_table_config(ROUTE_DATA_TABLE_DEFAULT) == 0 && matched());
    expect(ROUTES "/fallback/datatable/config", NULL);
    CHECK(get_route_data_table_config(ROUTE_DATA_TABLE_FALLBACK) == 0 && matched());
    expect(ROUTES "/paginate" QUERY, NULL);
    CHECK(get_route_data_table_page(ROUTE_DATA_TABLE_DEFAULT, query) == 0 && matched());
    expect(ROUTES "/fallback/paginate" QUERY, NULL);
    CHECK(get_route_data_table_page(ROUTE_DATA_TABLE_FALLBACK, query) == 0 && matched());
    CHECK(!strcmp(json_object_to_json_string_ext(query, JSON_C_TO_STRING_PLAIN), query_text));
    expect(ROUTES "/fallback/paginate", NULL);
    CHECK(get_route_data_table_page(ROUTE_DATA_TABLE_FALLBACK, NULL) == 0 && matched());
    expect(ROUTES "/datatable", filters);
    CHECK(get_route_data_table(ROUTE_DATA_TABLE_DEFAULT, filters) == 0 && matched());
    expect(ROUTES "/fallback/datatable", filters);
    CHECK(get_route_data_table(ROUTE_DATA_TABLE_FALLBACK, filters) == 0 && matched());

    expect(NULL, NULL);
    enum RouteDataTableSource bad = (enum RouteDataTableSource)99;
    CHECK(get_route_data_table_config(bad) == ERR_PARAM);
    CHECK(get_route_data_table_page(bad, query) == ERR_PARAM);
    CHECK(get_route_data_table(bad, filters) == ERR_PARAM);
    CHECK(get_route_data_table(ROUTE_DATA_TABLE_DEFAULT, NULL) == ERR_PARAM);
    CHECK(get_route_data_table(ROUTE_DATA_TABLE_FALLBACK, "") == ERR_PARAM);
    const char *bad_queries[] = {
        "[]", "{\"\":1}", "{\"api_key\":\"other\"}", "{\"q&x\":1}", "{\"q\":[]}",
        "{\"q\":{}}", "{\"q\":1.5}", "{\"q\":null}", "{\"q\":\"a\\u0000b\"}"
    };
    for (size_t i = 0; i < sizeof(bad_queries) / sizeof(bad_queries[0]); ++i) {
        invalid = json_tokener_parse(bad_queries[i]);
        CHECK(invalid && get_route_data_table_page(ROUTE_DATA_TABLE_DEFAULT, invalid) == ERR_PARAM);
        json_object_put(invalid);
        invalid = NULL;
    }
    cleanUp();
    char invalid_key[] = "line\r\nbreak";
    init(invalid_key, 0);
    CHECK(get_route_data_table_config(ROUTE_DATA_TABLE_DEFAULT) == ERR_PARAM);
    CHECK(transfers == 0 && !mismatch);
done:
    json_object_put(many);
    json_object_put(invalid);
    json_object_put(query);
    cleanUp();
    return result;
}
