#include <curl/curl.h>
#include <route4me.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define AUTH "?api_key=off%26line"
#define V4_FIELDS "https://api.route4me.com/api.v4/order_custom_user_fields.php" AUTH
#define V5_BASE "https://wh.route4me.com/modules/api/v5.0"
#define PLATFORM V5_BASE "/orders-platform/order-custom-user-fields"
#define CATALOG V5_BASE "/order-custom-user-fields"
#define FIELD_ID INT64_C(4294967317)

static const char *url, *method, *body, *expected_url, *expected_method, *expected_body, *reply;
static struct curl_slist *headers, *owned_headers;
static curl_write_callback writer;
static void *writer_data;
static int transfers, releases, mismatch;

static void expect(const char *endpoint, const char *verb, const char *payload, const char *response)
{
    expected_url = endpoint;
    expected_method = verb;
    expected_body = payload;
    reply = response;
    method = "GET";
    url = body = NULL;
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
        case CURLOPT_CUSTOMREQUEST: method = va_arg(args, const char *); break;
        case CURLOPT_POST: if (va_arg(args, long)) method = "POST"; break;
        case CURLOPT_POSTFIELDS: body = va_arg(args, const char *); break;
        case CURLOPT_WRITEFUNCTION: writer = va_arg(args, curl_write_callback); break;
        case CURLOPT_WRITEDATA: writer_data = va_arg(args, void *); break;
        case CURLOPT_HTTPHEADER:
            headers = va_arg(args, struct curl_slist *);
            if (headers) {
                if (owned_headers) mismatch = 1;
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
void __wrap_curl_slist_free_all(struct curl_slist *list)
{
    if (list) {
        if (headers || list != owned_headers) mismatch = 1;
        owned_headers = NULL;
        ++releases;
    }
    __real_curl_slist_free_all(list);
}

static int correct_delete_body(void)
{
    json_object *payload = json_tokener_parse(body);
    json_object *id = NULL;
    int correct = json_object_is_type(payload, json_type_object) &&
                  json_object_object_length(payload) == 1 &&
                  json_object_object_get_ex(payload, "order_custom_field_id", &id) &&
                  json_object_is_type(id, json_type_int) && json_object_get_int64(id) == FIELD_ID;
    json_object_put(payload);
    return correct;
}

CURLcode __wrap_curl_easy_perform(CURL *handle)
{
    (void)handle;
    ++transfers;
    if (!expected_method || !method || strcmp(expected_method, method) ||
        !url || !expected_url || strcmp(url, expected_url) || !writer || !reply) {
        mismatch = 1;
        return CURLE_OK;
    }
    if (!expected_body) {
        if (headers || body) mismatch = 1;
    } else if (!body || !headers || !headers->data || headers->next ||
               strcmp(headers->data, "Content-Type: application/json")) {
        mismatch = 1;
    } else if (!strcmp(method, "DELETE")) {
        if (!correct_delete_body()) mismatch = 1;
    } else if (strcmp(body, expected_body)) {
        mismatch = 1;
    }
    size_t len = strlen(reply);
    if (writer((char *)reply, 1, len, writer_data) != len) mismatch = 1;
    return CURLE_OK;
}

static int matched(void)
{
    return !mismatch && transfers == 1 && !headers && !owned_headers &&
           releases == (expected_body != NULL) &&
           getRawResponse() && !strcmp(getRawResponse(), reply);
}

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr, "Order field check failed at line %d: %s\n", __LINE__, #condition); \
    result = 1; goto done; \
} } while (0)

int main(void)
{
    char key[] = "off&line";
    const char create[] = "{ \"order_custom_field_name\": \"door\", \"order_custom_field_label\": \"Door\" }\n";
    const char update[] = "{ \"order_custom_field_id\" : 4294967317, \"order_custom_field_label\": \"Side door\" }";
    const char success[] = "{\"result\":true,\"affected\":1}";
    const char fields[] = "[{\"order_custom_field_id\":4294967317,\"order_custom_field_name\":\"door\"}]";
    json_object *id = NULL;
    int result = 0;
    init(key, 0);

    expect(V4_FIELDS, "POST", create, success);
    CHECK(create_order_custom_user_field(create) == 0 && matched());
    expect(V4_FIELDS, "PUT", update, success);
    CHECK(update_order_custom_user_field(update) == 0 && matched());
    expect(V4_FIELDS, "DELETE", "{\"order_custom_field_id\":4294967317}", success);
    CHECK(remove_order_custom_user_field(FIELD_ID) == 0 && matched());

    expect(V4_FIELDS, "GET", NULL, fields);
    CHECK(list_order_custom_user_fields() == 0 && matched());
    json_object *items = getJSONResponse();
    CHECK(json_object_is_type(items, json_type_array) && json_object_array_length(items) == 1);
    CHECK(json_object_object_get_ex(json_object_array_get_idx(items, 0), "order_custom_field_id", &id));
    CHECK(json_object_is_type(id, json_type_int) && json_object_get_int64(id) == FIELD_ID);

    expect(V4_FIELDS, "PUT", update, "{} trailing");
    CHECK(update_order_custom_user_field(update) == ERR_JSON && matched() && !getJSONResponse());

    const char uuid[] = "field/7 ?%#";
    const char escaped_item[] = PLATFORM "/field%2F7%20%3F%25%23" AUTH;
    const char platform_update[] = "{ \"order_custom_field_label\" : \"Side door\" }\n";
    const char platform_fields[] = "{\"data\":[{\"order_custom_field_uuid\":\"sample-id\"}]}";
    const char definition[] = "{ \"order_custom_field_name\":\"door\", \"order_custom_field_type\":\"checkbox\","
                              " \"order_custom_field_label\":\"Door\", \"order_custom_field_type_info\":{\"short_label\":\"D\"} }\n";
    const char created[] = "{\"data\":{\"order_custom_field_uuid\":\"sample-id\"}}";
    expect(PLATFORM AUTH, "POST", definition, created);
    CHECK(create_orders_platform_custom_field(definition) == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "data", &items));
    CHECK(json_object_object_get_ex(items, "order_custom_field_uuid", &id));
    CHECK(json_object_is_type(id, json_type_string) && !strcmp(json_object_get_string(id), "sample-id"));
    expect(PLATFORM AUTH, "GET", NULL, platform_fields);
    CHECK(list_orders_platform_custom_fields() == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "data", &items));
    CHECK(json_object_is_type(items, json_type_array) && json_object_array_length(items) == 1);
    expect(escaped_item, "PUT", platform_update, success);
    CHECK(update_orders_platform_custom_field(uuid, platform_update) == 0 && matched());
    expect(escaped_item, "DELETE", NULL, success);
    CHECK(remove_orders_platform_custom_field(uuid) == 0 && matched());
    expect(CATALOG AUTH, "GET", NULL, "[]");
    CHECK(list_order_custom_fields_catalog() == 0 && matched());
    CHECK(json_object_is_type(getJSONResponse(), json_type_array));
    expect(PLATFORM AUTH, "GET", NULL, "[] trailing");
    CHECK(list_orders_platform_custom_fields() == ERR_JSON && matched() && !getJSONResponse());

    expect(NULL, NULL, NULL, NULL);
    CHECK(create_order_custom_user_field(NULL) == ERR_PARAM && create_order_custom_user_field("") == ERR_PARAM);
    CHECK(update_order_custom_user_field(NULL) == ERR_PARAM && update_order_custom_user_field("") == ERR_PARAM);
    CHECK(remove_order_custom_user_field(0) == ERR_PARAM && remove_order_custom_user_field(-1) == ERR_PARAM);
    const char *bad_ids[] = {NULL, "", ".", ".."};
    for (size_t i = 0; i < sizeof(bad_ids) / sizeof(bad_ids[0]); ++i) {
        CHECK(update_orders_platform_custom_field(bad_ids[i], platform_update) == ERR_PARAM);
        CHECK(remove_orders_platform_custom_field(bad_ids[i]) == ERR_PARAM);
    }
    CHECK(update_orders_platform_custom_field(uuid, NULL) == ERR_PARAM);
    CHECK(create_orders_platform_custom_field(NULL) == ERR_PARAM);
    CHECK(create_orders_platform_custom_field("") == ERR_PARAM);
    CHECK(update_orders_platform_custom_field(uuid, "") == ERR_PARAM);
    CHECK(!transfers && !releases && !headers && !owned_headers && !mismatch);
done:
    cleanUp();
    return result;
}
