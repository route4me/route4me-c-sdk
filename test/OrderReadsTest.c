#define _POSIX_C_SOURCE 200809L
#include <curl/curl.h>
#include <route4me.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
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
static const char *redirect_location;
static long status;
static int order_request;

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
    redirect_location = NULL;
    status = 200;
    order_request = 0;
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
        case CURLOPT_HTTPGET: if (va_arg(args, long)) { method = "GET"; body = NULL; } break;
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
    va_list args;
    va_start(args, info);
    switch (info) {
        case CURLINFO_REDIRECT_URL: *va_arg(args, char **) = transfers == 1 ? (char *)redirect_location : NULL; break;
        case CURLINFO_RESPONSE_CODE: *va_arg(args, long *) = redirect_location && transfers == 1 ? 303 : status; break;
        default: va_end(args); return CURLE_UNKNOWN_OPTION;
    }
    va_end(args);
    return CURLE_OK;
}

static int matches_payload(void)
{
    if (!expected_body || !body)
        return expected_body == body;
    if (!order_request)
        return !strcmp(expected_body, body);
    json_object *want = json_tokener_parse(expected_body), *got = json_tokener_parse(body);
    int same = want && got && json_object_equal(want, got);
    json_object_put(want);
    json_object_put(got);
    return same;
}

CURLcode __wrap_curl_easy_perform(CURL *handle)
{
    (void)handle;
    ++transfers;
    int follow = transfers == 2 && redirect_location;
    const char *target = follow ? redirect_location : expected_url;
    if (!target || !url || strcmp(target, url) || !method || strcmp(follow ? "GET" : expected_method, method) ||
        !writer || !reply || (follow ? body != NULL : !matches_payload())) {
        mismatch = 1;
        return CURLE_OK;
    }
    if (expected_body && !follow) {
        if (!headers || !headers->data || strcmp(headers->data, "Content-Type: application/json") || headers->next)
            mismatch = 1;
    } else if (headers) {
        mismatch = 1;
    }
    const char *response = redirect_location && transfers == 1 ? "redirect" : reply;
    size_t size = strlen(response);
    if (writer((char *)response, 1, size, writer_data) != size)
        mismatch = 1;
    return CURLE_OK;
}

static int matched(void)
{
    return transfers == 1 && !mismatch && !headers && getRawResponse() && !strcmp(getRawResponse(), reply);
}

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr, "Order request check failed at line %d: %s\n", __LINE__, #condition); \
    result = 1; goto done; \
} } while (0)

int __real_main(int argc, char **argv);

static int check_add_orders_cli(char *key)
{
    char *add_args[] = {"OrderBatch", "add-to-route", "r/+ &", "9223372036854775807", "4", NULL};
    const char order_endpoint[] = "https://www.route4me.com/api.v4/route.php?" AUTH "&redirect=0&route_id=r%2F%2B%20%26";
    const char order_batch[] = "{\"addresses\":[{\"order_id\":9223372036854775807},{\"order_id\":4}]}";
    const char route_reply[] = "{ \"route_id\": \"r/+ &\", \"addresses\": [ { \"order_id\": 4 } ] }";
    int result = 0;
    CHECK(setenv("ROUTE4ME_API_KEY", key, 1) == 0);
    expect(order_endpoint, "PUT", order_batch, route_reply);
    order_request = 1;
    CHECK(__real_main(5, add_args) == EXIT_SUCCESS && transfers == 1 && !mismatch && !headers);
    const char *bad_replies[] = {"{}", "null", "{\"errors\":[\"declined\"]}", "{\"route_id\":\"r\"} trailing"};
    for (size_t i = 0; i < sizeof(bad_replies) / sizeof(bad_replies[0]); ++i) {
        expect(order_endpoint, "PUT", order_batch, bad_replies[i]);
        order_request = 1;
        CHECK(__real_main(5, add_args) == EXIT_FAILURE && transfers == 1 && !mismatch);
    }
    expect(order_endpoint, "PUT", order_batch, route_reply);
    order_request = 1;
    status = 403;
    CHECK(__real_main(5, add_args) == EXIT_FAILURE && transfers == 1 && !mismatch);
    expect(NULL, NULL, NULL, NULL);
    CHECK(__real_main(3, add_args) == EXIT_FAILURE && !transfers);
    char *bad_ids[] = {"0", "", "-8", "8z", "9223372036854775808"};
    for (size_t i = 0; i < sizeof(bad_ids) / sizeof(bad_ids[0]); ++i) {
        add_args[4] = bad_ids[i];
        CHECK(__real_main(5, add_args) == EXIT_FAILURE && !transfers);
    }
done:
    return result;
}

int __wrap_main(void)
{
    char key[] = "off&line", legacy_key[] = "offline";
    if (check_add_orders_cli(key))
        return 1;
    const char filter[] = "{ \"filter\" : { \"query\": \"north & west\", \"statuses\": [1,2] } }\n";
    const char orders[] = "{\"results\":[{\"order_id\":123}]}";
    const char updates[] = "{\"data\":[{\"order_id\":123,\"updated_timestamp\":\"4294967317\"}]}";
    uint32_t all = 0, offset = UINT32_MAX;
    int64_t timestamp = INT64_C(4294967317), epoch = 0, minimum = INT64_MIN;
    json_object *items = NULL, *order_data = NULL;
    int result = 0;
    init(legacy_key, 0);
    expect("https://www.route4me.com/api.v4/order.php?api_key=offline&id=17", "GET", NULL, "{}");
    CHECK(get_order("17") == 0 && matched());
    cleanUp();
    init(key, 0);
    const char with_parameters[] = "{\"addresses\":[{\"order_id\":7,\"alias\":\"Store\"}],\"parameters\":{\"route_name\":\"new\"}}";
    order_data = json_tokener_parse(with_parameters);
    CHECK(order_data);
    expect("https://www.route4me.com/api.v4/route.php?" AUTH "&redirect=1&route_id=r", "PUT", with_parameters,
           "{ \"route_id\": \"r\", \"addresses\": [] }");
    order_request = 1;
    redirect_location = "https://www.route4me.com/api.v4/route.php?route_id=r";
    CHECK(add_order_to_route("r", order_data, 1) == 0 && transfers == 2 && !mismatch && !headers &&
          !strcmp(getRawResponse(), reply) && json_object_object_get_ex(getJSONResponse(), "addresses", &items));
    expect("https://www.route4me.com/api.v4/route.php?" AUTH "&redirect=0&route_id=r", "PUT", with_parameters, "{} trailing");
    order_request = 1;
    CHECK(add_order_to_route("r", order_data, 0) == ERR_JSON && matched() && !getJSONResponse());
    expect("https://www.route4me.com/api.v4/route.php?" AUTH "&redirect=0&route_id=r", "PUT", with_parameters, "{\"route_id\":\"r\"}");
    order_request = 1;
    CHECK(add_order_to_route("r", order_data, 0) == 0 && matched() && !getErrorCode());
    expect(NULL, NULL, NULL, NULL);
    CHECK(add_order_to_route(NULL, order_data, 0) == ERR_PARAM && !transfers);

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

    const char create[] = "{ \"data\": [{\"address_alias\":\"A & B\"}] }\n";
    const char remove[] = "{\"order_ids\":[\"1A\",\"2B\"]}";
    const char patch[] = "{\"order_ids\":[\"2B\",\"1A\"],\"data\":{\"address_alias\":\"updated\"}}";
    const char by_filter[] = "{\"filters\":{\"statuses\":[1]}, \"data\":{\"address_alias\":\"updated\"}}";
    const char accepted[] = "{\"success\":true}";
    const char changed[] = "[{\"order_id\":\"1A\"}]";
    expect(V5_BASE "/orders-platform/batch-create?" AUTH, "POST", create, accepted);
    CHECK(batch_create_orders_v5(create, NULL) == 0 && matched());
    expect(V5_BASE "/orders-platform/batch-create?organization_api_key=org%2F%26&" AUTH, "POST", create, accepted);
    CHECK(batch_create_orders_v5(create, "org/&") == 0 && matched());
    expect(V5_BASE "/orders-platform/batch-delete?" AUTH, "POST", remove, accepted);
    CHECK(batch_delete_orders_v5(remove) == 0 && matched());
    expect(V5_BASE "/orders-platform/batch-update?" AUTH, "POST", patch, changed);
    CHECK(batch_update_orders_v5(patch) == 0 && matched() && json_object_array_length(getJSONResponse()) == 1);
    expect(V5_BASE "/orders-platform/batch-update/filter?" AUTH, "PUT", by_filter, accepted);
    CHECK(batch_update_orders_by_filter_v5(by_filter, NULL) == 0 && matched());
    expect(V5_BASE "/orders-platform/batch-update/filter?organization_api_key=org%2F%26&" AUTH,
           "PUT", by_filter, "{} trailing");
    CHECK(batch_update_orders_by_filter_v5(by_filter, "org/&") == ERR_JSON && matched() && !getJSONResponse());
    expect(V5_BASE "/orders-platform/batch-delete?" AUTH, "POST", remove, accepted);
    CHECK(batch_delete_orders_v5(remove) == 0 && matched() && json_object_object_get_ex(getJSONResponse(), "success", &items));

    expect(NULL, NULL, NULL, NULL);
    CHECK(batch_create_orders_v5(NULL, NULL) == ERR_PARAM && batch_create_orders_v5(create, "") == ERR_PARAM);
    CHECK(batch_delete_orders_v5("") == ERR_PARAM && batch_update_orders_v5(NULL) == ERR_PARAM);
    CHECK(batch_update_orders_by_filter_v5("", NULL) == ERR_PARAM && batch_update_orders_by_filter_v5(by_filter, "") == ERR_PARAM);
    CHECK(list_archived_orders_v5("") == ERR_PARAM && get_grouped_orders_v5(NULL) == ERR_PARAM);
    CHECK(search_orders_v5(NULL) == ERR_PARAM && search_orders_v5("") == ERR_PARAM);
    CHECK(get_order_history_v5(&invalid_id, NULL) == ERR_PARAM && get_order_history_v5(NULL, "") == ERR_PARAM);
    CHECK(filter_orders(NULL, &all, &offset) == ERR_PARAM && filter_orders("", NULL, NULL) == ERR_PARAM);
    CHECK(transfers == 0);
done:
    json_object_put(order_data);
    cleanUp();
    return result;
}
