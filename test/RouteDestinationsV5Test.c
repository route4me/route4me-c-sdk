#include <curl/curl.h>
#include <route4me.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#define BASE "https://wh.route4me.com/modules/api/v5.0/route-destinations"
#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr, "V5 destination check failed at line %d: %s\n", __LINE__, #condition); \
    result = 1; goto done; \
} } while (0)

static const char *expected_url, *expected_method, *expected_body, *response;
static const char *url, *method, *body;
static long http_status;
static struct curl_slist *headers;
static curl_write_callback writer;
static void *writer_data;
static int transfers, mismatch;
static int query_key;

static void expect(const char *endpoint, const char *verb, const char *payload, long status, const char *reply)
{
    expected_url = endpoint;
    expected_method = verb;
    expected_body = payload;
    http_status = status;
    response = reply;
    method = "GET";
    url = body = NULL;
    writer = NULL;
    writer_data = NULL;
    transfers = mismatch = query_key = 0;
}

static void expect_mutation(const char *endpoint, const char *verb, const char *payload,
                            long status, const char *reply)
{
    expect(endpoint, verb, payload, status, reply);
    query_key = 1;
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
        case CURLOPT_FOLLOWLOCATION: if (va_arg(args, long)) mismatch = 1; break;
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
        case CURLINFO_RESPONSE_CODE: *va_arg(args, long *) = http_status; break;
        case CURLINFO_REDIRECT_URL:
            *va_arg(args, char **) = http_status == 303 && transfers == 1 ? "https://example.invalid/redirect" : NULL;
            break;
        default: va_end(args); return CURLE_UNKNOWN_OPTION;
    }
    va_end(args);
    return CURLE_OK;
}

CURLcode __wrap_curl_easy_perform(CURL *handle)
{
    (void)handle;
    ++transfers;
    if (!expected_url || !url || strcmp(expected_url, url) || !method || strcmp(expected_method, method) ||
        (expected_body ? !body || strcmp(expected_body, body) : body != NULL))
        mismatch = 1;
    int bearer = 0, accept = 0, content_type = 0;
    for (const struct curl_slist *p = headers; p; p = p->next) {
        if (!strcmp(p->data, "Authorization: Bearer off+line")) ++bearer;
        else if (!strcmp(p->data, "Accept: application/json")) ++accept;
        else if (!strcmp(p->data, "Content-Type: application/json")) ++content_type;
        else mismatch = 1;
    }
    int expected_bearer = query_key ? 0 : 1;
    if (accept != expected_bearer || bearer != expected_bearer || content_type != (expected_body != NULL))
        mismatch = 1;
    size_t size = strlen(response);
    return writer && writer((char *)response, 1, size, writer_data) == size ? CURLE_OK : CURLE_WRITE_ERROR;
}

static int matched(void)
{
    return !mismatch && transfers == 1 && !headers;
}

static int check_destination_mutations(void)
{
    int result = 0;
    const char collection[] = BASE "?api_key=off%2Bline";
    const char destination[] = BASE "/stop%20%2F%3F%2B%26?api_key=off%2Bline";
    const char visited[] = "{ \"route_id\":\"cycle/1\", \"route_destination_id\":37, \"is_visited\":true,"
                           " \"lat\":12.25,\"lng\":-80,\"extra\":{\"future\":1} }\n";
    const char unvisited[] = "{\"route_destination_id\":37,\"is_visited\":false,\"lat\":0,\"lng\":0}";
    const char record[] = "{\"route_destination_id\":37,\"route_id\":\"cycle/1\",\"alias\":\"Depot\","
                          "\"is_visited\":true,\"extra\":{\"future\":1}}";
    json_object *field = NULL, *value = NULL;
    expect_mutation(collection, "PUT", visited, 200, record);
    CHECK(update_route_destination_v5(visited) == 0 && matched() &&
          getRawResponse() && !strcmp(getRawResponse(), record));
    CHECK(json_object_object_get_ex(getJSONResponse(), "is_visited", &field) && json_object_get_boolean(field));
    CHECK(json_object_object_get_ex(getJSONResponse(), "extra", &field) &&
          json_object_object_get_ex(field, "future", &value) && json_object_get_int(value) == 1);
    expect_mutation(collection, "PUT", unvisited, 201, "{\"is_visited\":false}");
    CHECK(update_route_destination_v5(unvisited) == 0 && matched() &&
          json_object_object_get_ex(getJSONResponse(), "is_visited", &field) && !json_object_get_boolean(field));
    expect_mutation(collection, "PUT", "{}", 200, "{}");
    CHECK(update_route_destination_v5("{}") == 0 && matched());
    expect_mutation(destination, "DELETE", NULL, 200, record);
    CHECK(delete_route_destination_v5("stop /?+&") == 0 && matched() &&
          getRawResponse() && !strcmp(getRawResponse(), record));
    CHECK(json_object_object_get_ex(getJSONResponse(), "route_destination_id", &field) &&
          json_object_get_int(field) == 37 && json_object_object_get_ex(getJSONResponse(), "extra", &value));

    const char *const invalid_replies[] = {"[]", "null", "{} trailing"};
    for (size_t i = 0; i < sizeof(invalid_replies) / sizeof(invalid_replies[0]); ++i) {
        expect_mutation(destination, "DELETE", NULL, 200, invalid_replies[i]);
        CHECK(delete_route_destination_v5("stop /?+&") == ERR_JSON && matched() && !getJSONResponse() &&
              getRawResponse() && !strcmp(getRawResponse(), response));
        expect_mutation(collection, "PUT", unvisited, 200, invalid_replies[i]);
        CHECK(update_route_destination_v5(unvisited) == ERR_JSON && matched() && !getJSONResponse() &&
              getRawResponse() && !strcmp(getRawResponse(), response));
    }
    expect_mutation(collection, "PUT", visited, 303, record);
    CHECK(update_route_destination_v5(visited) == ERR_CURL_RESP && matched() && !getJSONResponse());
    expect_mutation(destination, "DELETE", NULL, 404, record);
    CHECK(delete_route_destination_v5("stop /?+&") == ERR_CURL_RESP && matched() && !getJSONResponse());
    expect_mutation(destination, "DELETE", NULL, 202, record);
    CHECK(delete_route_destination_v5("stop /?+&") == 0 && matched() && !getErrorCode());

    expect(NULL, NULL, NULL, 0, "");
    const char *const invalid_ids[] = {NULL, "", ".", ".."};
    for (size_t i = 0; i < sizeof(invalid_ids) / sizeof(invalid_ids[0]); ++i)
        CHECK(delete_route_destination_v5(invalid_ids[i]) == ERR_PARAM && !transfers);
    const char *const invalid_bodies[] = {NULL, "", "true", "[]", "{} trailing"};
    for (size_t i = 0; i < sizeof(invalid_bodies) / sizeof(invalid_bodies[0]); ++i)
        CHECK(update_route_destination_v5(invalid_bodies[i]) == ERR_PARAM && !transfers);
done:
    return result;
}

int main(void)
{
    int result = 0;
    char empty_key[] = "", key[] = "off+line";
    const char columns[] = BASE "/columns?columns_configurator_key=grid%20%2B%26%3F";
    const char dest[] = BASE "/stop%20%2F%2B%26";
    const char label[] = BASE "/sorting?label_code=bin%2F4%20%26%2B";
    const char order[] = BASE "/order/order%20%2F%3F%2B";
    const char set_columns[] = "{ \"columns_configurator_key\":\"grid +&?\", \"order\" : [\"eta\",\"name\"] }\n";
    const char filters[] = "{ \"filters\":{\"route_ids\":[\"r-2\",\"r-1\"]}, \"page\":2,"
                           " \"order_by\":[[\"destination_name\",\"asc\"]], \"extra\":false }\n";
    const char coordinates[] = "{ \"coordinates\" : [{\"lat\":0,\"lng\":1.25},{\"lat\":-2.5,\"lng\":0,\"extra\":true}] }\n";
    const char item[] = "{\"route_destination_id\":27,\"destination_name\":\"North dock\",\"extra\":true}";
    const char list[] = "{\"items\":[{\"route_destination_id\":27}],\"total\":1}";
    const char layout[] = "{\"categories\":[{\"category\":\"Route\",\"columns\":[{\"id\":\"eta\",\"title\":\"ETA\"}]}],"
                          "\"order\":[\"eta\"],\"default_order\":[\"name\"]}";
    json_object *field = NULL, *value = NULL;

    init(empty_key, 0);
    expect(NULL, NULL, NULL, 0, "");
    CHECK(delete_route_destination_v5("37") == ERR_PARAM && update_route_destination_v5("{}") == ERR_PARAM && !transfers);
    expect(NULL, NULL, NULL, 0, "");
    CHECK(get_route_destination_fields_v5() == ERR_PARAM && !transfers);
    cleanUp();
    init(key, 0);
    CHECK(check_destination_mutations() == 0);

    expect(columns, "GET", NULL, 200, layout);
    CHECK(get_route_destination_columns_v5("grid +&?") == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "categories", &field) && json_object_array_length(field) == 1);
    expect(BASE "/columns", "PUT", set_columns, 200, "{\"order\":[\"eta\",\"name\"]}");
    CHECK(update_route_destination_columns_v5(set_columns) == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "order", &field) &&
          !strcmp(json_object_get_string(json_object_array_get_idx(field, 1)), "name"));
    expect(BASE "/list/fields", "GET", NULL, 200, "{\"fields\":[{\"label\":\"ETA\",\"value\":\"eta\",\"kind\":\"route\",\"type\":\"string\"}]}");
    CHECK(get_route_destination_fields_v5() == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "fields", &field) &&
          json_object_object_get_ex(json_object_array_get_idx(field, 0), "value", &value) && !strcmp(json_object_get_string(value), "eta"));
    expect(dest, "GET", NULL, 200, item);
    CHECK(get_route_destination_v5("stop /+&") == 0 && matched());
    CHECK(getRawResponse() && !strcmp(getRawResponse(), item) && json_object_object_get_ex(getJSONResponse(), "extra", &field));
    expect(label, "GET", NULL, 200, "{\"destination_id\":27,\"label_code\":\"bin/4 &+\",\"sequence_no\":3}");
    CHECK(get_route_destination_by_label_v5("bin/4 &+") == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "sequence_no", &field) && json_object_get_int(field) == 3);
    expect(order, "GET", NULL, 200, list);
    CHECK(get_route_destinations_by_order_v5("order /?+") == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "items", &field) &&
          json_object_object_get_ex(json_object_array_get_idx(field, 0), "route_destination_id", &value) && json_object_get_int(value) == 27);
    expect(BASE "/list", "POST", filters, 200, list);
    CHECK(list_route_destinations_v5(filters) == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "total", &field) && json_object_get_int(field) == 1);
    expect(BASE "/sequence", "POST", coordinates, 200, "{\"optimized_sequence\":[1,0]}");
    CHECK(get_route_destination_sequence_v5(coordinates) == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "optimized_sequence", &field) &&
          json_object_array_length(field) == 2 && json_object_get_int(json_object_array_get_idx(field, 0)) == 1);

    expect(BASE "/columns", "PUT", "{}", 200, "{}");
    CHECK(update_route_destination_columns_v5("{}") == 0 && matched());
    expect(BASE "/list", "POST", "{}", 200, "{\"items\":[]}");
    CHECK(list_route_destinations_v5("{}") == 0 && matched());
    expect(BASE "/list/fields", "GET", NULL, 200, "{}");
    CHECK(get_route_destination_fields_v5() == 0 && matched());

    expect(BASE "/columns", "PUT", set_columns, 303, "{}");
    CHECK(update_route_destination_columns_v5(set_columns) == ERR_CURL_RESP && matched() && !getJSONResponse());
    expect(dest, "GET", NULL, 404, item);
    CHECK(get_route_destination_v5("stop /+&") == ERR_CURL_RESP && matched() && !getJSONResponse());
    expect(columns, "GET", NULL, 200, "{\"categories\":[1]}");
    CHECK(get_route_destination_columns_v5("grid +&?") == ERR_JSON && matched() && !getJSONResponse());
    expect(BASE "/columns", "PUT", set_columns, 200, "{\"order\":[1]}");
    CHECK(update_route_destination_columns_v5(set_columns) == ERR_JSON && matched() && !getJSONResponse());
    expect(BASE "/list/fields", "GET", NULL, 200, "{\"fields\":{}}");
    CHECK(get_route_destination_fields_v5() == ERR_JSON && matched() && !getJSONResponse());
    expect(label, "GET", NULL, 200, "[]");
    CHECK(get_route_destination_by_label_v5("bin/4 &+") == ERR_JSON && matched() && !getJSONResponse());
    expect(order, "GET", NULL, 200, "{\"items\":[null]}");
    CHECK(get_route_destinations_by_order_v5("order /?+") == ERR_JSON && matched() && !getJSONResponse());
    expect(BASE "/list", "POST", filters, 200, "{} trailing");
    CHECK(list_route_destinations_v5(filters) == ERR_JSON && matched() && !getJSONResponse());
    CHECK(getRawResponse() && !strcmp(getRawResponse(), response));
    expect(BASE "/sequence", "POST", coordinates, 200, "{\"optimized_sequence\":[\"1\"]}");
    CHECK(get_route_destination_sequence_v5(coordinates) == ERR_JSON && matched() && !getJSONResponse());
    expect(dest, "GET", NULL, 200, item);
    CHECK(get_route_destination_v5("stop /+&") == 0 && matched() && !getErrorCode());

    expect(NULL, NULL, NULL, 0, "");
    CHECK(get_route_destination_columns_v5("") == ERR_PARAM && get_route_destination_by_label_v5(NULL) == ERR_PARAM);
    CHECK(get_route_destination_v5(".") == ERR_PARAM && get_route_destinations_by_order_v5("..") == ERR_PARAM);
    CHECK(update_route_destination_columns_v5("{\"order\":[2]}") == ERR_PARAM);
    CHECK(update_route_destination_columns_v5("{\"columns_configurator_key\":false}") == ERR_PARAM);
    CHECK(list_route_destinations_v5("{} trailing") == ERR_PARAM);
    const char *const invalid_coordinates[] = {"{}", "{\"coordinates\":[]}", "{\"coordinates\":[null]}",
        "{\"coordinates\":[{\"lat\":1}]}", "{\"coordinates\":[{\"lat\":\"0\",\"lng\":1}]}"};
    for (size_t i = 0; i < sizeof(invalid_coordinates) / sizeof(invalid_coordinates[0]); ++i)
        CHECK(get_route_destination_sequence_v5(invalid_coordinates[i]) == ERR_PARAM);
    CHECK(!transfers);
done:
    cleanUp();
    return result;
}
