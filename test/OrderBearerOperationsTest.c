#include <curl/curl.h>
#include <route4me.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#define BASE "https://wh.route4me.com/modules/api/v5.0"
#define ARCHIVE BASE "/orders/archive"
#define HISTORY BASE "/orders/history"
#define FIELD BASE "/orders-platform/order-custom-user-fields/"
#define GROUPS BASE "/orders/aggregation/combined"
#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr, "Order bearer check failed at line %d: %s\n", __LINE__, #condition); \
    result = 1; goto done; \
} } while (0)

static const char *url, *method, *body, *expected_url, *expected_method, *expected_body, *response;
static struct curl_slist *headers;
static curl_write_callback writer;
static void *writer_data;
static size_t response_size;
static long status;
static int transfers, mismatch;

static void expect(const char *endpoint, const char *verb, const char *payload, long code, const char *reply)
{
    expected_url = endpoint;
    expected_method = verb;
    expected_body = payload;
    status = code;
    response = reply;
    response_size = strlen(reply);
    url = body = NULL;
    method = "GET";
    writer = NULL;
    writer_data = NULL;
    transfers = mismatch = 0;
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
        case CURLOPT_WRITEFUNCTION: writer = va_arg(args, curl_write_callback); break;
        case CURLOPT_WRITEDATA: writer_data = va_arg(args, void *); break;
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
    *va_arg(args, long *) = status;
    va_end(args);
    return CURLE_OK;
}

CURLcode __wrap_curl_easy_perform(CURL *handle)
{
    (void)handle;
    ++transfers;
    if (!url || strcmp(expected_url, url) || !method || strcmp(expected_method, method) ||
        (expected_body ? !body || strcmp(expected_body, body) : body != NULL))
        mismatch = 1;
    int accept = 0, content = 0, bearer = 0;
    const char *accept_header = !strcmp(expected_url, GROUPS) ?
                                "Accept: application/json, */*;q=0.8" : "Accept: application/json";
    for (const struct curl_slist *p = headers; p; p = p->next) {
        if (!strcmp(p->data, accept_header)) ++accept;
        else if (!strcmp(p->data, "Content-Type: application/json")) ++content;
        else if (!strcmp(p->data, "Authorization: Bearer off&line")) ++bearer;
        else mismatch = 1;
    }
    if (accept != 1 || content != (expected_body != NULL) || bearer != 1 || !writer ||
        (response_size && writer((char *)response, 1, response_size, writer_data) != response_size))
        mismatch = 1;
    return CURLE_OK;
}

static int transferred(void)
{
    return transfers == 1 && !mismatch && !headers;
}

static int received(void)
{
    return transferred() && getRawResponse() && !memcmp(getRawResponse(), response, response_size);
}

static int array_items(size_t count)
{
    return json_object_is_type(getJSONResponse(), json_type_array) && json_object_array_length(getJSONResponse()) == count;
}

int main(void)
{
    int result = 0;
    char key[] = "off&line", empty_key[] = "";
    const char archive[] = "{ \"cursor\":\"next\", \"per_page\":2, \"filters\":{\"day_added\":[\"2026-02-01\"]}, \"future\":false }\n";
    const char groups[] = "{ \"filters\": {\"scheduled_for_range\":[\"2024-2-29\",\"2026-01-04\"],\"statuses\":[1,4]},\"other\":0 }\n";
    const char archive_page[] = "{\"items\":[{\"order_id\":9,\"future\":0}],\"next_page_cursor\":\"page2\"}";
    const char history_page[] = "{\"results\":[{\"tracking_number\":\"A &/\"}],\"next_page_cursor\":null}";
    const char binary[] = {'{','}',0,'X',0};
    int64_t id = INT64_C(4294967317), invalid = 0;
    size_t size = 99;
    init(key, 0);

    expect(ARCHIVE, "POST", archive, 200, archive_page);
    CHECK(list_archived_orders_bearer_v5(archive) == 0 && received());
    CHECK(json_object_object_get_ex(getJSONResponse(), "items", NULL));
    expect(ARCHIVE, "POST", "{}", 200, "{\"items\":[]}");
    CHECK(list_archived_orders_bearer_v5(NULL) == 0 && received());
    expect(ARCHIVE, "POST", "{}", 200, "{\"items\":[],\"next_page_cursor\":false}");
    CHECK(list_archived_orders_bearer_v5(NULL) == ERR_JSON && received() && !getJSONResponse());
    expect(ARCHIVE, "POST", "{}", 403, "{\"message\":\"archive denied\"}");
    CHECK(list_archived_orders_bearer_v5(NULL) == ERR_CURL_RESP && received() && !getJSONResponse());

    expect(HISTORY "?order_id=4294967317&tracking_number=A%20%26%2F", "GET", NULL, 200, history_page);
    CHECK(get_order_history_bearer_v5(&id, "A &/") == 0 && received());
    CHECK(json_object_object_get_ex(getJSONResponse(), "results", NULL));
    expect(HISTORY "?tracking_number=A%20%26%2F", "GET", NULL, 200, history_page);
    CHECK(get_order_history_bearer_v5(NULL, "A &/") == 0 && received());
    expect(HISTORY "?order_id=4294967317", "GET", NULL, 200, history_page);
    CHECK(get_order_history_bearer_v5(&id, NULL) == 0 && received());
    expect(HISTORY, "GET", NULL, 200, "{\"results\":null}");
    CHECK(get_order_history_bearer_v5(NULL, NULL) == 0 && received());
    expect(HISTORY, "GET", NULL, 200, "{\"results\":false}");
    CHECK(get_order_history_bearer_v5(NULL, NULL) == ERR_JSON && received() && !getJSONResponse());
    expect(HISTORY, "GET", NULL, 200, "{");
    CHECK(get_order_history_bearer_v5(NULL, NULL) == ERR_JSON && received() && !getJSONResponse());
    expect(HISTORY, "GET", NULL, 200, history_page);
    CHECK(get_order_history_bearer_v5(NULL, NULL) == 0 && received() && getErrorCode() == 0);

    expect(FIELD "a%2Fb", "DELETE", "{}", 200, "{\"Data\":{\"field_uuid\":\"a/b\",\"future\":true}}");
    CHECK(remove_orders_platform_custom_field_bearer_v5("a/b") == 0 && received());
    CHECK(json_object_object_get_ex(getJSONResponse(), "Data", NULL));
    expect(FIELD "x", "DELETE", "{}", 200, "{\"data\":null}");
    CHECK(remove_orders_platform_custom_field_bearer_v5("x") == 0 && received());
    expect(FIELD "x", "DELETE", "{}", 200, "{}");
    CHECK(remove_orders_platform_custom_field_bearer_v5("x") == 0 && received());
    expect(FIELD "x", "DELETE", "{}", 200, "{\"data\":false}");
    CHECK(remove_orders_platform_custom_field_bearer_v5("x") == ERR_JSON && received() && !getJSONResponse());
    expect(FIELD "x", "DELETE", "{}", 404, "{\"message\":\"field missing\"}");
    CHECK(remove_orders_platform_custom_field_bearer_v5("x") == ERR_CURL_RESP && received() && !getJSONResponse());

    expect(GROUPS, "POST", groups, 200, "{\"data\":{\"items\":[{\"new\":0},{}]},\"another\":true}");
    CHECK(get_grouped_order_items_bearer_v5(groups, &size) == 0 && received() && size == response_size && array_items(2));
    expect(GROUPS, "POST", groups, 302, "{\"data\":{}}");
    CHECK(get_grouped_order_items_bearer_v5(groups, NULL) == 0 && received() && array_items(0));
    expect(GROUPS, "POST", groups, 200, "{}");
    CHECK(get_grouped_order_items_bearer_v5(groups, NULL) == 0 && received() && array_items(0));
    expect(GROUPS, "POST", groups, 200, "[1,2,3]");
    CHECK(get_grouped_order_items_bearer_v5(groups, NULL) == 0 && received() && array_items(3));
    expect(GROUPS, "POST", groups, 200, "{\"data\":{\"items\":null}}");
    CHECK(get_grouped_order_items_bearer_v5(groups, NULL) == 0 && received() && !getJSONResponse());
    expect(GROUPS, "POST", groups, 200, "{\"data\":[]}");
    CHECK(get_grouped_order_items_bearer_v5(groups, NULL) == ERR_JSON && received() && !getJSONResponse());
    expect(GROUPS, "POST", groups, 200, binary);
    response_size = sizeof(binary) - 1;
    CHECK(get_grouped_order_items_bearer_v5(groups, &size) == 0 && received() && !getJSONResponse() && size == response_size);
    expect(GROUPS, "POST", groups, 204, "");
    CHECK(get_grouped_order_items_bearer_v5(groups, &size) == 0 && received() && !getJSONResponse() && size == 0);
    expect(GROUPS, "POST", groups, 422, "{\"errors\":{\"filter\":[\"bad value off&line\"]}}");
    CHECK(get_grouped_order_items_bearer_v5(groups, &size) == ERR_CURL_RESP && transferred() && !size);
    CHECK(getRawResponse() && !strstr(getRawResponse(), key) && strstr(getRawResponse(), "bad value"));
    CHECK(json_object_object_get_ex(getJSONResponse(), "errors", NULL));
    expect(GROUPS, "POST", groups, 200, "{\"data\":{\"items\":false}}");
    CHECK(get_grouped_order_items_bearer_v5(groups, NULL) == 0 && received() && getErrorCode() == 0);
    CHECK(json_object_is_type(getJSONResponse(), json_type_boolean) && !json_object_get_boolean(getJSONResponse()));

    transfers = 0;
    CHECK(list_archived_orders_bearer_v5("[]") == ERR_PARAM);
    CHECK(get_order_history_bearer_v5(&invalid, NULL) == ERR_PARAM);
    CHECK(get_order_history_bearer_v5(NULL, "") == ERR_PARAM);
    CHECK(remove_orders_platform_custom_field_bearer_v5(NULL) == ERR_PARAM);
    CHECK(remove_orders_platform_custom_field_bearer_v5("..") == ERR_PARAM);
    CHECK(get_grouped_order_items_bearer_v5("{}", &size) == ERR_PARAM && !size);
    CHECK(get_grouped_order_items_bearer_v5("{\"filters\":{\"scheduled_for_range\":[\"2025-02-29\"],\"statuses\":[]}}", NULL) == ERR_PARAM);
    CHECK(!transfers);
    cleanUp();
    init(empty_key, 0);
    CHECK(list_archived_orders_bearer_v5(NULL) == ERR_PARAM);
    CHECK(get_order_history_bearer_v5(NULL, NULL) == ERR_PARAM);
    CHECK(remove_orders_platform_custom_field_bearer_v5("field") == ERR_PARAM);
    CHECK(get_grouped_order_items_bearer_v5(groups, NULL) == ERR_PARAM && !transfers);
done:
    cleanUp();
    return result;
}
