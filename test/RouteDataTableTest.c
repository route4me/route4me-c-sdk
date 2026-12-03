#include <curl/curl.h>
#include <route4me.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#define ROUTES "https://wh.route4me.com/modules/api/v5.0/routes"
#define QUERY "?page=2&query=North%20%26%20West&notes=0&directions=1"

static const char *expected_url, *expected_body, *url, *body;
static curl_write_callback writer;
static void *writer_data;
static struct curl_slist *headers;
static int transfers, mismatch, post;
static char reply[] = "{\"data\":[{\"route_id\":\"a\"}]}";

static void expect(const char *endpoint, const char *payload)
{
    expected_url = endpoint;
    expected_body = payload;
    url = body = NULL;
    writer = NULL;
    writer_data = NULL;
    transfers = mismatch = post = 0;
}

CURLcode __wrap_curl_easy_setopt(CURL *handle, CURLoption option, ...)
{
    (void)handle;
    va_list args;
    va_start(args, option);
    switch (option) {
        case CURLOPT_URL: url = va_arg(args, const char *); break;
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

CURLcode __wrap_curl_easy_perform(CURL *handle)
{
    (void)handle;
    ++transfers;
    if (!expected_url || !url || strcmp(url, expected_url) || post != (expected_body != NULL))
        mismatch = 1;
    if (!headers || !headers->data || strcmp(headers->data, "Authorization: Bearer offline")) {
        mismatch = 1;
    } else if (expected_body) {
        struct curl_slist *content_type = headers->next;
        if (!body || strcmp(body, expected_body) || !content_type || !content_type->data ||
            strcmp(content_type->data, "Content-Type: application/json") || content_type->next)
            mismatch = 1;
    } else if (headers->next || body) {
        mismatch = 1;
    }
    if (!writer || writer(reply, 1, sizeof(reply) - 1, writer_data) != sizeof(reply) - 1)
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

int main(void)
{
    char key[] = "offline";
    const char filters[] = "{ \"filters\" : [] }\n";
    const char query_text[] = "{\"page\":2,\"query\":\"North & West\",\"notes\":false,\"directions\":true}";
    json_object *query = json_tokener_parse(query_text);
    json_object *invalid = NULL;
    int result = 0;
    init(key, 0);
    CHECK(query);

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
    json_object_put(invalid);
    json_object_put(query);
    cleanUp();
    return result;
}
