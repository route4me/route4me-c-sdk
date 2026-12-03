#include <curl/curl.h>
#include <route4me.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#define FILTER_URL "https://api.route4me.com/api.v4/order.php?"
#define CHANGES_URL "https://api.route4me.com/api.v4/orders/changes.php?"
#define AUTH "api_key=off%26line"
#define V5_BASE "https://wh.route4me.com/modules/api/v5.0"

static const char *url, *method, *body, *expected_url, *expected_method, *expected_body, *reply;
static struct curl_slist *headers;
static curl_write_callback writer;
static void *writer_data;
static int transfers, mismatch;

static void expect(const char *endpoint, const char *verb, const char *payload, const char *response)
{
    expected_url = endpoint;
    expected_method = verb;
    expected_body = payload;
    reply = response;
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

CURLcode __wrap_curl_easy_perform(CURL *handle)
{
    (void)handle;
    ++transfers;
    if (!expected_url || !url || strcmp(expected_url, url) || !method || strcmp(expected_method, method) ||
        !writer || !reply || (expected_body ? !body || strcmp(expected_body, body) : body != NULL)) {
        mismatch = 1;
        return CURLE_OK;
    }
    if (expected_body) {
        if (!headers || !headers->data || strcmp(headers->data, "Content-Type: application/json") || headers->next)
            mismatch = 1;
    } else if (headers) {
        mismatch = 1;
    }
    size_t size = strlen(reply);
    if (writer((char *)reply, 1, size, writer_data) != size)
        mismatch = 1;
    return CURLE_OK;
}

static int matched(void)
{
    return transfers == 1 && !mismatch && !headers && getRawResponse() && !strcmp(getRawResponse(), reply);
}

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr, "Order read check failed at line %d: %s\n", __LINE__, #condition); \
    result = 1; goto done; \
} } while (0)

int main(void)
{
    char key[] = "off&line";
    char legacy_key[] = "offline";
    const char filter[] = "{ \"filter\" : { \"query\": \"north & west\", \"statuses\": [1,2] } }\n";
    const char orders[] = "{\"results\":[{\"order_id\":123}]}";
    const char updates[] = "{\"data\":[{\"order_id\":123,\"updated_timestamp\":\"4294967317\"}]}";
    uint32_t all = 0, offset = UINT32_MAX;
    int64_t timestamp = INT64_C(4294967317), epoch = 0, minimum = INT64_MIN;
    json_object *items = NULL;
    int result = 0;
    init(legacy_key, 0);
    expect("https://www.route4me.com/api.v4/order.php?api_key=offline&id=17", "GET", NULL, "{}");
    CHECK(get_order("17") == 0 && matched());
    cleanUp();
    init(key, 0);

    expect(FILTER_URL AUTH, "POST", filter, orders);
    CHECK(filter_orders(filter, NULL, NULL) == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "results", &items) && json_object_array_length(items) == 1);
    expect(FILTER_URL "limit=0&" AUTH, "POST", filter, orders);
    CHECK(filter_orders(filter, &all, NULL) == 0 && matched());
    expect(FILTER_URL "offset=4294967295&" AUTH, "POST", filter, orders);
    CHECK(filter_orders(filter, NULL, &offset) == 0 && matched());
    expect(FILTER_URL "limit=0&offset=4294967295&" AUTH, "POST", filter, orders);
    CHECK(filter_orders(filter, &all, &offset) == 0 && matched());

    expect(CHANGES_URL "last_known_ts=4294967317&" AUTH, "GET", NULL, updates);
    CHECK(get_orders_updates(&timestamp) == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "data", &items) && json_object_array_length(items) == 1);
    expect(CHANGES_URL "last_known_ts=0&" AUTH, "GET", NULL, updates);
    CHECK(get_orders_updates(&epoch) == 0 && matched());
    expect(CHANGES_URL "last_known_ts=-9223372036854775808&" AUTH, "GET", NULL, updates);
    CHECK(get_orders_updates(&minimum) == 0 && matched());
    expect(CHANGES_URL AUTH, "GET", NULL, updates);
    CHECK(get_orders_updates(NULL) == 0 && matched());
    expect(CHANGES_URL AUTH, "GET", NULL, "{} trailing");
    CHECK(get_orders_updates(NULL) == ERR_JSON && matched() && !getJSONResponse());

    const char archive_query[] = "{ \"cursor\": \"\", \"per_page\": 20 }\n";
    const char search[] = "{ \"order_ids\": [4294967317], \"fields\": [\"order_id\"] }";
    const char groups[] = "{ \"filters\": { \"scheduled_for_range\": [\"2026-01-01\",\"2026-01-03\"], \"statuses\": [] } }";
    const char page[] = "{\"data\":{\"items\":[]}}";
    const int64_t order_id = INT64_C(4294967317), invalid_id = 0;
    expect(V5_BASE "/orders/archive?" AUTH, "POST", archive_query, page);
    CHECK(list_archived_orders_v5(archive_query) == 0 && matched());
    expect(V5_BASE "/orders/archive?" AUTH, "POST", NULL, page);
    CHECK(list_archived_orders_v5(NULL) == 0 && matched());
    expect(V5_BASE "/orders-platform?" AUTH, "POST", search, page);
    CHECK(search_orders_v5(search) == 0 && matched());
    expect(V5_BASE "/orders/aggregation/combined?" AUTH, "POST", groups, page);
    CHECK(get_grouped_orders_v5(groups) == 0 && matched());
    expect(V5_BASE "/orders/history?" AUTH, "GET", NULL, page);
    CHECK(get_order_history_v5(NULL, NULL) == 0 && matched());
    expect(V5_BASE "/orders/history?" AUTH "&order_id=4294967317", "GET", NULL, page);
    CHECK(get_order_history_v5(&order_id, NULL) == 0 && matched());
    expect(V5_BASE "/orders/history?" AUTH "&tracking_number=box%2F2%20%26", "GET", NULL, page);
    CHECK(get_order_history_v5(NULL, "box/2 &") == 0 && matched());
    expect(V5_BASE "/orders/history?" AUTH "&order_id=4294967317&tracking_number=x", "GET", NULL, page);
    CHECK(get_order_history_v5(&order_id, "x") == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "data", &items) && json_object_is_type(items, json_type_object));
    expect(V5_BASE "/orders-platform?" AUTH, "POST", search, "{} trailing");
    CHECK(search_orders_v5(search) == ERR_JSON && matched() && !getJSONResponse());

    expect(NULL, NULL, NULL, NULL);
    CHECK(list_archived_orders_v5("") == ERR_PARAM && get_grouped_orders_v5(NULL) == ERR_PARAM);
    CHECK(search_orders_v5(NULL) == ERR_PARAM && search_orders_v5("") == ERR_PARAM);
    CHECK(get_order_history_v5(&invalid_id, NULL) == ERR_PARAM && get_order_history_v5(NULL, "") == ERR_PARAM);
    CHECK(filter_orders(NULL, &all, &offset) == ERR_PARAM && filter_orders("", NULL, NULL) == ERR_PARAM);
    CHECK(transfers == 0);
done:
    cleanUp();
    return result;
}
