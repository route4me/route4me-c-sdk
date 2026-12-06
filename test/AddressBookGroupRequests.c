#define _POSIX_C_SOURCE 200809L
#include <curl/curl.h>
#include <route4me.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define GROUPS "https://api.route4me.com/api.v4/address_book_group.php"
#define CONTACTS "https://www.route4me.com/api.v4/address_book.php"
#define V5_ADDRESSES "https://wh.route4me.com/modules/api/v5.0/address-book/addresses"
#define CLUSTERS V5_ADDRESSES "/index/clustering"
#define V5_LOCATIONS "https://wh.route4me.com/modules/api/v5.0/address-book/locations"
#define CUSTOMERS "https://wh.route4me.com/modules/api/v5.0/customers"
#define FACILITIES "https://wh.route4me.com/modules/api/v5.0/facilities"
#define LOCATION_TYPES "https://wh.route4me.com/modules/api/v5.0/address-book/locations/types"
#define INDEX V5_ADDRESSES "/index/all?api_key=off%26line"
#define KEY "api_key=offline"

static const char *url, *verb, *body, *reply;
static const char *expected_url, *alternate_url, *expected_verb, *expected_body;
static struct curl_slist *headers;
static curl_write_callback writer;
static void *writer_data;
static int transfers, mismatch, expect_json_accept;
static int expect_bearer;
static int expect_default_post_type;
static long reply_status;
static char *redirect_url;

static void expect(const char *first, const char *alternate, const char *method,
                   const char *payload, const char *response)
{
    expected_url = first;
    alternate_url = alternate;
    expected_verb = method;
    expected_body = payload;
    reply = response;
    url = body = NULL;
    verb = "GET";
    headers = NULL;
    writer = NULL;
    writer_data = NULL;
    transfers = mismatch = expect_json_accept = 0;
    expect_bearer = 0;
    expect_default_post_type = 0;
    reply_status = 200;
    redirect_url = NULL;
}

static void expect_json(const char *endpoint, const char *method, const char *payload, const char *response)
{
    expect(endpoint, NULL, method, payload, response);
    expect_json_accept = 1;
}

static void expect_bearer_json(const char *endpoint, const char *method, const char *payload,
                               const char *response, long status)
{
    expect_json(endpoint, method, payload, response);
    expect_bearer = 1;
    reply_status = status;
}

CURLcode __wrap_curl_easy_setopt(CURL *handle, CURLoption option, ...)
{
    (void)handle;
    va_list args;
    va_start(args, option);
    switch (option) {
        case CURLOPT_URL: url = va_arg(args, const char *); break;
        case CURLOPT_CUSTOMREQUEST: verb = va_arg(args, const char *); break;
        case CURLOPT_POST: if (va_arg(args, long)) verb = "POST"; break;
        case CURLOPT_POSTFIELDS: body = va_arg(args, const char *); break;
        case CURLOPT_HTTPHEADER: headers = va_arg(args, struct curl_slist *); break;
        case CURLOPT_WRITEFUNCTION: writer = va_arg(args, curl_write_callback); break;
        case CURLOPT_WRITEDATA: writer_data = va_arg(args, void *); break;
        default: break;
    }
    va_end(args);
    return CURLE_OK;
}

static int matches_delete_body(void)
{
    json_object *payload = json_tokener_parse(body);
    json_object *expected = json_tokener_parse(expected_body);
    int matches = payload && expected && json_object_equal(payload, expected);
    json_object_put(payload);
    json_object_put(expected);
    return matches;
}

CURLcode __wrap_curl_easy_getinfo(CURL *handle, CURLINFO info, ...)
{
    (void)handle;
    va_list args;
    va_start(args, info);
    switch (info) {
        case CURLINFO_RESPONSE_CODE: *va_arg(args, long *) = reply_status; break;
        case CURLINFO_REDIRECT_URL: *va_arg(args, char **) = redirect_url; break;
        default: va_end(args); return CURLE_UNKNOWN_OPTION;
    }
    va_end(args);
    return CURLE_OK;
}

CURLcode __wrap_curl_easy_perform(CURL *handle)
{
    (void)handle;
    ++transfers;
    if (!expected_url || !url || !verb || strcmp(verb, expected_verb) ||
        (strcmp(url, expected_url) && (!alternate_url || strcmp(url, alternate_url))))
        mismatch = 1;
    struct curl_slist *accept = headers;
    if (expect_bearer) {
        if (!headers || !headers->data || strcmp(headers->data, "Authorization: Bearer offline"))
            mismatch = 1;
        accept = headers ? headers->next : NULL;
    }
    if (expected_body && expect_default_post_type) {
        if (headers || !body || strcmp(body, expected_body))
            mismatch = 1;
    } else if (expected_body) {
        const struct curl_slist *content_type = accept;
        accept = accept ? accept->next : NULL;
        if (!content_type || !content_type->data || strcmp(content_type->data, "Content-Type: application/json") || !body)
            mismatch = 1;
        else if (!expect_json_accept && !strcmp(expected_verb, "DELETE")) {
            if (!matches_delete_body())
                mismatch = 1;
        } else if (strcmp(body, expected_body) != 0) {
            mismatch = 1;
        }
    } else if (body) {
        mismatch = 1;
    }
    if (expect_json_accept) {
        if (!accept || !accept->data || strcmp(accept->data, "Accept: application/json") || accept->next)
            mismatch = 1;
    } else if (accept) {
        mismatch = 1;
    }
    if (!writer || !reply) {
        mismatch = 1;
        return CURLE_OK;
    }
    size_t length = strlen(reply);
    if (writer((char *)reply, 1, length, writer_data) != length)
        mismatch = 1;
    return CURLE_OK;
}

static int matched(void)
{
    return transfers == 1 && !mismatch && getRawResponse() && !strcmp(getRawResponse(), reply);
}

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr, "Address book check failed at line %d: %s\n", __LINE__, #condition); \
    result = 1; goto done; \
} } while (0)

static int check_location_types(void)
{
    int result = 0;
    const char id[] = "type /&+";
    const char item_url[] = LOCATION_TYPES "/type%20%2F%26%2B";
    const char item[] = "{\"location_type_id\":\"type /&+\",\"name\":\"Gate\",\"is_child_type\":false}";
    const char update[] = "{ \"name\" : \"North Gate\", \"description\":\"Dock & Dispatch\", \"is_child_type\":true }\n";
    json_object *field = NULL;

    expect_bearer_json(LOCATION_TYPES, "GET", NULL,
                       "{\"data\":[{\"name\":\"Gate\"}],\"meta\":{\"total\":1},\"links\":{}}", 200);
    CHECK(list_location_types_v5() == 0 && matched() && !headers);
    CHECK(json_object_object_get_ex(getJSONResponse(), "data", &field) &&
          json_object_is_type(field, json_type_array) && json_object_array_length(field) == 1);
    expect_bearer_json(item_url, "GET", NULL, item, 200);
    CHECK(get_location_type_v5(id) == 0 && matched() && !headers);
    CHECK(json_object_object_get_ex(getJSONResponse(), "location_type_id", &field) &&
          !strcmp(json_object_get_string(field), id));
    expect_bearer_json(item_url, "PUT", update, "{\"location_type_id\":\"type /&+\",\"name\":\"North Gate\"}", 200);
    CHECK(update_location_type_v5(id, update) == 0 && matched() && !headers);
    CHECK(json_object_object_get_ex(getJSONResponse(), "name", &field) &&
          !strcmp(json_object_get_string(field), "North Gate"));
    expect_bearer_json(item_url, "DELETE", "{}", "{\"status\":false}", 200);
    CHECK(delete_location_type_v5(id) == 0 && matched() && !headers);
    CHECK(json_object_object_get_ex(getJSONResponse(), "status", &field) &&
          json_object_is_type(field, json_type_boolean) && !json_object_get_boolean(field));

    expect_bearer_json(item_url, "PUT", update, "{}", 302);
    redirect_url = "https://example.invalid/new";
    CHECK(update_location_type_v5(id, update) == ERR_CURL_RESP && transfers == 1 && !mismatch && !headers);
    expect_bearer_json(item_url, "GET", NULL, "{} trailing", 200);
    CHECK(get_location_type_v5(id) == ERR_JSON && matched() && !getJSONResponse());
    const char *bad_ack[] = {"{}", "{\"status\":1}", "[]", ""};
    for (size_t i = 0; i < sizeof(bad_ack) / sizeof(bad_ack[0]); ++i) {
        expect_bearer_json(item_url, "DELETE", "{}", bad_ack[i], *bad_ack[i] ? 200 : 204);
        CHECK(delete_location_type_v5(id) == ERR_JSON && matched() && !getJSONResponse());
    }
    expect_bearer_json(item_url, "DELETE", "{}", "{\"status\":true}", 200);
    CHECK(delete_location_type_v5(id) == 0 && matched() && !headers && !getErrorCode());
    CHECK(json_object_object_get_ex(getJSONResponse(), "status", &field) && json_object_get_boolean(field));

    expect(NULL, NULL, NULL, NULL, NULL);
    const char *bad_id[] = {NULL, "", " \t", ".", ".."};
    for (size_t i = 0; i < sizeof(bad_id) / sizeof(bad_id[0]); ++i) {
        CHECK(get_location_type_v5(bad_id[i]) == ERR_PARAM);
        CHECK(update_location_type_v5(bad_id[i], update) == ERR_PARAM);
        CHECK(delete_location_type_v5(bad_id[i]) == ERR_PARAM);
    }
    const char *bad_body[] = {NULL, "", "[]", "{", "{}", "{\"name\":3}", "{\"name\":\"  \"}", "{\"name\":\"Gate\"} null"};
    for (size_t i = 0; i < sizeof(bad_body) / sizeof(bad_body[0]); ++i)
        CHECK(update_location_type_v5(id, bad_body[i]) == ERR_PARAM);
    CHECK(!transfers && !headers);
done:
    return result;
}

static int check_facility_resources(void)
{
    int result = 0;
    int page = 2, per_page = 7, status = 1, type_id = 13, zero = 0;
    struct FacilityListQuery query = {.page = &page, .per_page = &per_page, .status = &status,
                                      .facility_type_id = &type_id, .search_query = "North /&+"};
    const char page_url[] = FACILITIES "?page=2&per_page=7&status=1&facility_type_id=13&search_query=North%20%2F%26%2B";
    const char list[] = "{\"data\":[{\"facility_id\":\"depot /&\"}],\"current_page\":2,\"total\":8}";
    const char item_url[] = FACILITIES "/depot%20%2F%26";
    const char item[] = "{\"facility_id\":\"depot /&\",\"facility_alias\":\"North\"}";
    const char update[] = "{ \"facility_alias\" : \"North & West\" }\n";
    json_object *field = NULL;

    expect_bearer_json(page_url, "GET", NULL, list, 200);
    CHECK(list_facilities_v5(&query) == 0 && matched() && !headers);
    CHECK(json_object_object_get_ex(getJSONResponse(), "data", &field) && json_object_array_length(field) == 1);
    CHECK(json_object_object_get_ex(getJSONResponse(), "total", &field) && json_object_get_int(field) == 8);
    query = (struct FacilityListQuery){.status = &zero, .search_query = ""};
    expect_bearer_json(FACILITIES "?status=0&search_query=", "GET", NULL, "{\"data\":[]}", 200);
    CHECK(list_facilities_v5(&query) == 0 && matched() && !headers);
    expect_bearer_json(FACILITIES, "GET", NULL, "{\"data\":[]}", 200);
    CHECK(list_facilities_v5(NULL) == 0 && matched() && !headers);

    expect_bearer_json(item_url, "GET", NULL, item, 200);
    CHECK(get_facility_v5("depot /&") == 0 && matched() && !headers);
    CHECK(json_object_object_get_ex(getJSONResponse(), "facility_id", &field) &&
          !strcmp(json_object_get_string(field), "depot /&"));
    expect_bearer_json(FACILITIES "/types", "GET", NULL, "{\"data\":[{\"facility_type_id\":13}]}", 200);
    CHECK(list_facility_types_v5() == 0 && matched() && !headers);
    CHECK(json_object_object_get_ex(getJSONResponse(), "data", &field) && json_object_array_length(field) == 1);
    expect_bearer_json(FACILITIES "/types/13", "GET", NULL, "{\"facility_type_id\":13}", 200);
    CHECK(get_facility_type_v5(13) == 0 && matched() && !headers);
    CHECK(json_object_object_get_ex(getJSONResponse(), "facility_type_id", &field) && json_object_get_int(field) == 13);
    expect_bearer_json(item_url, "PUT", update, item, 200);
    CHECK(update_facility_v5("depot /&", update) == 0 && matched() && !headers);
    expect_bearer_json(item_url, "DELETE", "{}", "[]", 200);
    CHECK(delete_facility_v5("depot /&") == 0 && matched() && !headers);
    CHECK(json_object_is_type(getJSONResponse(), json_type_array) && !json_object_array_length(getJSONResponse()));

    expect_bearer_json(item_url, "PUT", update, "{}", 303);
    redirect_url = "https://example.invalid/unused";
    CHECK(update_facility_v5("depot /&", update) == ERR_CURL_RESP && transfers == 1 && !mismatch && !headers);
    expect_bearer_json(item_url, "GET", NULL, "{}", 404);
    CHECK(get_facility_v5("depot /&") == ERR_CURL_RESP && transfers == 1 && !mismatch && !headers && !getJSONResponse());
    expect_bearer_json(FACILITIES "/types", "GET", NULL, "{} trailing", 200);
    CHECK(list_facility_types_v5() == ERR_JSON && matched() && !headers && !getJSONResponse());
    expect_bearer_json(item_url, "DELETE", "{}", "", 204);
    CHECK(delete_facility_v5("depot /&") == ERR_JSON && transfers == 1 && !mismatch && !headers);
    expect_bearer_json(item_url, "DELETE", "{}", "{}", 200);
    CHECK(delete_facility_v5("depot /&") == ERR_JSON && transfers == 1 && !mismatch && !headers);
    expect_bearer_json(item_url, "GET", NULL, "[]", 200);
    CHECK(get_facility_v5("depot /&") == ERR_JSON && transfers == 1 && !mismatch && !headers);
    expect_bearer_json(item_url, "GET", NULL, item, 200);
    CHECK(get_facility_v5("depot /&") == 0 && matched() && !headers);

    expect(NULL, NULL, NULL, NULL, NULL);
    CHECK(get_facility_type_v5(0) == ERR_PARAM && get_facility_type_v5(-1) == ERR_PARAM);
    CHECK(get_facility_v5(NULL) == ERR_PARAM && delete_facility_v5("..") == ERR_PARAM);
    CHECK(update_facility_v5(".", "{}") == ERR_PARAM);
    CHECK(update_facility_v5("ok", NULL) == ERR_PARAM && update_facility_v5("ok", "[]") == ERR_PARAM);
    CHECK(update_facility_v5("ok", "{} trailing") == ERR_PARAM && !transfers);
done:
    return result;
}

static int check_location_queries(void)
{
    int result = 0;
    const char query[] = "{ \"filters\":{\"search_query\":\"North & South / %2F\"}, \"page\":2,"
                         " \"order_by\":[[\"name\",\"asc\"]] }\n";
    const char export_body[] = "{ \"columns\":[\"address_id\"], \"address_ids\":[17], \"filename\":\"North & South.csv\" }";
    const struct {
        int (*call)(const char *);
        const char *url, *body, *response, *field;
        enum json_type field_type;
    } cases[] = {
        {get_locations_combined_v5, V5_LOCATIONS "/list/combined", query, "{\"data\":{},\"config\":{}}", "data", json_type_object},
        {list_locations_v5, V5_LOCATIONS "/list", query, "{\"items\":[],\"total_items_count\":0}", "items", json_type_array},
        {get_locations_clustering_v5, V5_LOCATIONS "/clustering", "{}", "{\"clusters\":[],\"locations\":[]}", "clusters", json_type_array},
        {get_locations_heatmap_v5, V5_LOCATIONS "/heatmap", "{}", "{\"data\":[[1,2]],\"fields\":[]}", "data", json_type_array},
        {get_locations_territories_v5, V5_LOCATIONS "/territories", "{}", "{\"items\":[],\"current_page_index\":1}", "items", json_type_array}
    };
    json_object *field = NULL;
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        expect_bearer_json(cases[i].url, "POST", cases[i].body, cases[i].response, 200);
        CHECK(cases[i].call(cases[i].body) == 0 && matched() && !headers);
        CHECK(json_object_object_get_ex(getJSONResponse(), cases[i].field, &field) &&
              json_object_is_type(field, cases[i].field_type));
    }
    expect_bearer_json(V5_LOCATIONS "/export/columns", "POST", "{}",
                       "[{\"field_name\":\"address_id\",\"field_title\":\"Address ID\"}]", 200);
    CHECK(get_locations_export_columns_v5("{}") == 0 && matched() && !headers);
    CHECK(json_object_is_type(getJSONResponse(), json_type_array) && json_object_array_length(getJSONResponse()) == 1);
    CHECK(json_object_object_get_ex(json_object_array_get_idx(getJSONResponse(), 0), "field_name", &field) &&
          json_object_is_type(field, json_type_string) && !strcmp(json_object_get_string(field), "address_id"));

    expect_bearer_json(V5_LOCATIONS "/export", "POST", export_body, "{\"status\":false}", 200);
    CHECK(export_locations_v5(export_body) == 0 && matched() && !headers);
    CHECK(json_object_object_get_ex(getJSONResponse(), "status", &field) &&
          json_object_is_type(field, json_type_boolean) && !json_object_get_boolean(field));
    expect_bearer_json(V5_LOCATIONS "/list", "POST", query, "{\"error\":true}", 403);
    CHECK(list_locations_v5(query) == ERR_CURL_RESP && transfers == 1 && !mismatch && !headers && !getJSONResponse());
    expect_bearer_json(V5_LOCATIONS "/clustering", "POST", "{}", "{} trailing", 200);
    CHECK(get_locations_clustering_v5("{}") == ERR_JSON && matched() && !getJSONResponse());
    expect_bearer_json(V5_LOCATIONS "/heatmap", "POST", "{}", "[]", 200);
    CHECK(get_locations_heatmap_v5("{}") == ERR_JSON && matched() && !getJSONResponse());
    expect_bearer_json(V5_LOCATIONS "/export/columns", "POST", "{}", "{}", 200);
    CHECK(get_locations_export_columns_v5("{}") == ERR_JSON && matched() && !getJSONResponse());
    expect_bearer_json(V5_LOCATIONS "/export", "POST", export_body, "{\"status\":1}", 200);
    CHECK(export_locations_v5(export_body) == ERR_JSON && matched() && !getJSONResponse());
    expect_bearer_json(V5_LOCATIONS "/export", "POST", export_body, "{\"status\":true}", 200);
    CHECK(export_locations_v5(export_body) == 0 && matched() && !headers && !getErrorCode());
    CHECK(json_object_object_get_ex(getJSONResponse(), "status", &field) && json_object_get_boolean(field));
    const long empty_statuses[] = {200, 202, 204};
    for (size_t i = 0; i < sizeof(empty_statuses) / sizeof(empty_statuses[0]); ++i) {
        expect_bearer_json(V5_LOCATIONS "/export", "POST", export_body, "", empty_statuses[i]);
        CHECK(export_locations_v5(export_body) == 0 && matched() && !headers &&
              !getJSONResponse() && !getErrorCode() && !getErrorMessage());
    }
    expect_bearer_json(V5_LOCATIONS "/export", "POST", export_body, "{\"job_id\":17}", 202);
    CHECK(export_locations_v5(export_body) == 0 && matched() &&
          json_object_object_get_ex(getJSONResponse(), "job_id", &field) && json_object_get_int(field) == 17);
    expect_bearer_json(V5_LOCATIONS "/export", "POST", export_body, "{\"status\":null}", 202);
    CHECK(export_locations_v5(export_body) == 0 && matched() &&
          json_object_object_get_ex(getJSONResponse(), "status", &field) && !field);
    expect_bearer_json(V5_LOCATIONS "/export", "POST", export_body, "null", 202);
    CHECK(export_locations_v5(export_body) == ERR_JSON && matched() && !getJSONResponse());
    expect_bearer_json(V5_LOCATIONS "/export", "POST", export_body, "", 503);
    CHECK(export_locations_v5(export_body) == ERR_CURL_RESP && transfers == 1 && !mismatch && !getJSONResponse());
    expect_bearer_json(V5_LOCATIONS "/list", "POST", query, "", 202);
    CHECK(list_locations_v5(query) == ERR_JSON && matched() && !getJSONResponse());

    expect(NULL, NULL, NULL, NULL, NULL);
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i)
        CHECK(cases[i].call("[]") == ERR_PARAM);
    CHECK(get_locations_export_columns_v5(NULL) == ERR_PARAM && export_locations_v5("{} trailing") == ERR_PARAM);
    CHECK(!transfers && !headers);
done:
    return result;
}

int __real_main(int argc, char **argv);

static int contact_example(char *command, char *first, char *second, char *third)
{
    char *args[] = {"AddressBookReads", command, first, second, third, NULL};
    int argc = 0;
    while (args[argc])
        ++argc;
    return __real_main(argc, args);
}

static int check_contact_examples(void)
{
    int result = 0;
    char contact[] = "{ \"address_id\":42, \"address_alias\" : \"North & West\", \"extra\":false }\n";
    const char saved[] = "{\"address_id\":42,\"extra\":false}";
    const char list[] = "{\"results\":[{\"address_id\":42}],\"total\":1}";
    const char base[] = CONTACTS "?api_key=off%26line";
    const char item[] = CONTACTS "?api_key=off%26line&address_id=a%20%26%2F7";
    CHECK(setenv("ROUTE4ME_API_KEY", "off&line", 1) == 0);

    expect(base, NULL, "POST", contact, saved);
    expect_default_post_type = 1;
    CHECK(contact_example("create-v4", contact, NULL, NULL) == EXIT_SUCCESS && transfers == 1 && !mismatch);
    expect(item, NULL, "GET", NULL, saved);
    CHECK(contact_example("get-v4", "a &/7", NULL, NULL) == EXIT_SUCCESS && transfers == 1 && !mismatch);
    expect(item, NULL, "PUT", contact, saved);
    expect_default_post_type = 1;
    CHECK(contact_example("update-v4", "a &/7", contact, NULL) == EXIT_SUCCESS && transfers == 1 && !mismatch);
    expect(base, NULL, "PUT", contact, saved);
    CHECK(contact_example("update-v4", contact, NULL, NULL) == EXIT_SUCCESS && transfers == 1 && !mismatch);
    expect(item, NULL, "DELETE", NULL, "{\"deleted\":true}");
    CHECK(contact_example("delete-v4", "a &/7", NULL, NULL) == EXIT_SUCCESS && transfers == 1 && !mismatch);
    expect(CONTACTS "?api_key=off%26line&query=A%20%26%20B", NULL, "GET", NULL, list);
    CHECK(contact_example("search-v4", "A & B", NULL, NULL) == EXIT_SUCCESS && transfers == 1 && !mismatch);
    expect(CONTACTS "?api_key=off%26line&limit=25&offset=0&query=A%20%26%20B", NULL, "GET", NULL, list);
    CHECK(contact_example("search-v4", "A & B", "0", "25") == EXIT_SUCCESS && transfers == 1 && !mismatch);
    expect(CONTACTS "?api_key=off%26line&limit=25&offset=7&query=A%20%26+B%2B%25", NULL, "GET", NULL, list);
    CHECK(contact_example("search-v4", "A%20%26+B%2B%", "7", "25") == EXIT_SUCCESS && transfers == 1 && !mismatch);
    expect_json(V5_ADDRESSES "/show?address_id=9223372036854775807&api_key=off%26line", "GET", NULL, saved);
    CHECK(contact_example("get-v5", "9223372036854775807", NULL, NULL) == EXIT_SUCCESS && transfers == 1 && !mismatch);

    expect(NULL, NULL, NULL, NULL, NULL);
    CHECK(contact_example("search-v4", "A", "0", "-1") == EXIT_FAILURE && transfers == 0);
    CHECK(contact_example("search-v4", "A", "0", "99999999999999999999") == EXIT_FAILURE && transfers == 0);
    CHECK(contact_example("update-v4", "{\"address_alias\":\"North\"}", NULL, NULL) == EXIT_FAILURE && transfers == 0);
    CHECK(contact_example("get-v5", "0", NULL, NULL) == EXIT_FAILURE && transfers == 0);
done:
    return result;
}

static int check_single_contact(void)
{
    int result = 0;
    const char url[] = V5_ADDRESSES "/show?address_id=42&api_key=offline";
    json_object *field;
    expect_json(url, "GET", NULL, "{\"address_id\":42,\"coordinates\":{\"lat\":1.25},\"unknown\":false}");
    CHECK(get_address_book_contact_v5(42) == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "unknown", &field) &&
          json_object_is_type(field, json_type_boolean) && !json_object_get_boolean(field));
    expect_json(url, "GET", NULL, "[]");
    CHECK(get_address_book_contact_v5(42) == ERR_JSON && matched() && !getJSONResponse());
    expect_json(url, "GET", NULL, "");
    CHECK(get_address_book_contact_v5(42) == ERR_JSON && matched() && !getJSONResponse());
    expect_json(url, "GET", NULL, "{\"message\":\"not found\"}");
    reply_status = 404;
    CHECK(get_address_book_contact_v5(42) == ERR_CURL_RESP && transfers == 1 && !mismatch && !getJSONResponse());
    expect_json(url, "GET", NULL, "{}");
    reply_status = 406;
    CHECK(get_address_book_contact_v5(42) == ERR_CURL_RESP && transfers == 1 && !mismatch && !getJSONResponse());
    expect(NULL, NULL, NULL, NULL, NULL);
    CHECK(get_address_book_contact_v5(-1) == ERR_PARAM && transfers == 0);
done:
    return result;
}

int __wrap_main(void)
{
    char key[] = "offline";
    const struct Limit page = {.offset = 7, .limit = 12};
    const char id[] = "a/7 &\"";
    const char create[] = "{ \"group_name\" : \"Dispatch\" }";
    const char update[] = "{ \"group_id\" : \"7\", \"group_name\" : \"North\" }\n";
    const char groups[] = "[{\"group_id\":\"7\"}]";
    const char group[] = "{\"group_id\":\"7\"}";
    const char success[] = "{\"status\":true}";
    const char contacts[] = "{\"results\":[]}";
    json_object *ids = NULL, *invalid = NULL;
    int result = 0;
    if (check_contact_examples())
        return 1;
    init(key, 0);

    CHECK(check_single_contact() == 0);
    CHECK(check_location_queries() == 0);
    CHECK(check_facility_resources() == 0);
    CHECK(check_location_types() == 0);

    const char customer_query[] = "{ \"filters\":{\"search_query\":\"North\"},\"order_by\":[\"name\"],"
                                  "\"page\":1,\"per_page\":20,\"fields\":[\"customer_id\"] }";
    const char customer_url[] = CUSTOMERS "/list";
    const char customers[] = "{\"items\":[{\"customer_id\":4294967301}]}";
    json_object *items, *first_id;
    expect_json(customer_url, "POST", customer_query, customers);
    expect_bearer = 1;
    CHECK(list_customers_v5(customer_query) == 0 && matched() && !headers);
    CHECK(json_object_object_get_ex(getJSONResponse(), "items", &items) &&
          json_object_is_type(items, json_type_array) && json_object_array_length(items) == 1);
    CHECK(json_object_object_get_ex(json_object_array_get_idx(items, 0), "customer_id", &first_id) &&
          json_object_get_int64(first_id) == INT64_C(4294967301));
    expect_json(customer_url, "POST", "{}", "{} trailing");
    expect_bearer = 1;
    CHECK(list_customers_v5("{}") == ERR_JSON && matched() && !headers && !getJSONResponse());
    expect_json(customer_url, "POST", "{}", "{\"items\":[]}");
    expect_bearer = 1;
    CHECK(list_customers_v5("{}") == 0 && matched() && !headers);
    expect(NULL, NULL, NULL, NULL, NULL);
    CHECK(list_customers_v5(NULL) == ERR_PARAM && list_customers_v5("") == ERR_PARAM && !transfers);

    const char customer_id[] = "alpha /+?&";
    const char customer_item[] = CUSTOMERS "/alpha%20%2F%2B%3F%26";
    const char customer_update_url[] = CUSTOMERS "/alpha%20%2F%2B%3F%26?customer_id=alpha%20%2F%2B%3F%26";
    const char new_customer[] = "{ \"name\" : \"A & B\", \"external_id\":\"Q\\\"T\" }";
    const char changes_to_customer[] = "{ \"name\":\"New\" }\n";
    const char customer_record[] = "{\"customer_id\":\"alpha /+?&\",\"name\":\"A & B\"}";
    expect_bearer_json(CUSTOMERS, "POST", new_customer, customer_record, 201);
    CHECK(create_customer_v5(new_customer) == 0 && matched() && !headers);
    CHECK(json_object_object_get_ex(getJSONResponse(), "customer_id", &first_id));
    CHECK(json_object_is_type(first_id, json_type_string) && !strcmp(json_object_get_string(first_id), customer_id));
    expect_bearer_json(customer_item, "GET", NULL, customer_record, 200);
    CHECK(get_customer_v5(customer_id) == 0 && matched() && !headers);
    expect_bearer_json(customer_update_url, "PUT", changes_to_customer, "{\"affected\":1}", 200);
    CHECK(update_customer_v5(customer_id, changes_to_customer) == 0 && matched() && !headers);
    json_object *affected = NULL;
    CHECK(json_object_object_get_ex(getJSONResponse(), "affected", &affected) && json_object_get_int(affected) == 1);
    expect_bearer_json(customer_item, "DELETE", "{}", "", 204);
    CHECK(delete_customer_v5(customer_id) == 0 && transfers == 1 && !mismatch && !headers && !getJSONResponse());

    expect_bearer_json(customer_item, "DELETE", "{}", "", 200);
    CHECK(delete_customer_v5(customer_id) == ERR_JSON && transfers == 1 && !mismatch && !headers);
    expect_bearer_json(customer_item, "GET", NULL, "{\"error\":\"absent\"}", 404);
    CHECK(get_customer_v5(customer_id) == ERR_CURL_RESP && transfers == 1 && !mismatch && !headers && !getJSONResponse());
    expect_bearer_json(customer_update_url, "PUT", changes_to_customer, "{}", 303);
    redirect_url = "https://example.invalid/unused";
    CHECK(update_customer_v5(customer_id, changes_to_customer) == ERR_CURL_RESP);
    CHECK(transfers == 1 && !mismatch && !headers && !getJSONResponse());
    expect_bearer_json(CUSTOMERS, "POST", "{}", "{} trailing", 201);
    CHECK(create_customer_v5("{}") == ERR_JSON && matched() && !headers && !getJSONResponse());
    expect_bearer_json(customer_item, "DELETE", "{}", "{\"affected\":1}", 200);
    CHECK(delete_customer_v5(customer_id) == 0 && matched() && !headers);

    expect(NULL, NULL, NULL, NULL, NULL);
    const char *bad_customer_ids[] = {NULL, "", ".", ".."};
    for (size_t i = 0; i < sizeof(bad_customer_ids) / sizeof(bad_customer_ids[0]); ++i) {
        CHECK(get_customer_v5(bad_customer_ids[i]) == ERR_PARAM);
        CHECK(update_customer_v5(bad_customer_ids[i], "{}") == ERR_PARAM);
        CHECK(delete_customer_v5(bad_customer_ids[i]) == ERR_PARAM);
    }
    const char *bad_customer_bodies[] = {NULL, "", "[]", "1", "null", "{", "{} trailing"};
    for (size_t i = 0; i < sizeof(bad_customer_bodies) / sizeof(bad_customer_bodies[0]); ++i) {
        CHECK(create_customer_v5(bad_customer_bodies[i]) == ERR_PARAM);
        CHECK(update_customer_v5(customer_id, bad_customer_bodies[i]) == ERR_PARAM);
    }
    CHECK(!transfers && !headers);

    expect(GROUPS "?" KEY, NULL, "GET", NULL, groups);
    CHECK(list_address_book_groups(NULL) == 0 && matched());
    CHECK(json_object_is_type(getJSONResponse(), json_type_array) && json_object_array_length(getJSONResponse()) == 1);

    expect(GROUPS "?offset=7&limit=12&" KEY, GROUPS "?" KEY "&offset=7&limit=12", "GET", NULL, groups);
    CHECK(list_address_book_groups(&page) == 0 && matched());
    expect(GROUPS "?group_id=a%2F7%20%26%22&" KEY, GROUPS "?" KEY "&group_id=a%2F7%20%26%22", "GET", NULL, group);
    CHECK(get_address_book_group(id) == 0 && matched());

    const char search_url[] = "https://api.route4me.com/api/address_book/get_search_group_addresses.php?" KEY;
    const char search[] = "{ \"fields\" : [\"address_id\"], \"group_id\" : \"a/7 &\\\"\" }\n";
    const char found[] = "{\"results\":[[42]],\"total\":1,\"index_query\":\"\"}";
    expect(search_url, NULL, "POST", search, found);
    CHECK(search_address_book_group_contacts(search) == 0 && matched() && !headers);
    json_object *results = NULL;
    CHECK(json_object_object_get_ex(getJSONResponse(), "results", &results) && json_object_array_length(results) == 1);
    json_object *row = json_object_array_get_idx(results, 0);
    CHECK(json_object_is_type(row, json_type_array) && json_object_get_int(json_object_array_get_idx(row, 0)) == 42);
    expect(search_url, NULL, "POST", search, "{} trailing");
    CHECK(search_address_book_group_contacts(search) == ERR_JSON && matched() && !getJSONResponse() && !headers);

    const char group_filter[] = "{ \"fields\":[\"address_id\",\"address_group\"], \"offset\":0,"
                                " \"limit\":10, \"filter\":{\"query\":\"A & B\",\"display\":\"all\"} }\n";
    const char projection[] = "{ \"results\":[[42,\"North\"]], \"total\":1, \"fields\":[\"address_id\",\"address_group\"] }";
    const char filter_url[] = "https://api.route4me.com/api.v4/address_book.php?" KEY;
    const char version_url[] = "https://api.route4me.com/api.v4/address_book.php?" KEY "&app_version=835";
    expect(filter_url, NULL, "POST", group_filter, projection);
    expect_default_post_type = 1;
    CHECK(search_address_book_groups_v4(group_filter, NULL) == 0 && matched() && !headers);
    json_object *columns = NULL, *search_total = NULL;
    CHECK(json_object_object_get_ex(getJSONResponse(), "fields", &columns) && json_object_array_length(columns) == 2);
    CHECK(json_object_object_get_ex(getJSONResponse(), "total", &search_total) && json_object_get_int(search_total) == 1);
    CHECK(json_object_object_get_ex(getJSONResponse(), "results", &results));
    row = json_object_array_get_idx(results, 0);
    CHECK(json_object_array_length(row) == 2 && !strcmp(json_object_get_string(json_object_array_get_idx(row, 1)), "North"));
    expect(version_url, NULL, "POST", group_filter, projection);
    CHECK(search_address_book_groups_v4(group_filter, "835") == 0 && matched() && !headers);
    expect("https://api.route4me.com/api.v4/address_book.php?" KEY "&app_version=a%26b%20c", NULL,
           "POST", group_filter, "{} invalid");
    CHECK(search_address_book_groups_v4(group_filter, "a&b c") == ERR_JSON && matched() && !getJSONResponse());
    expect(filter_url, NULL, "POST", group_filter, "{\"errors\":[\"invalid filter\"]}");
    expect_default_post_type = 1;
    CHECK(search_address_book_groups_v4(group_filter, NULL) == ERR_API && matched() && getJSONResponse());
    expect(filter_url, NULL, "POST", group_filter, "{\"errors\":[\"denied\"]}");
    expect_default_post_type = 1;
    reply_status = 403;
    CHECK(search_address_book_groups_v4(group_filter, NULL) == ERR_CURL_RESP && transfers == 1 && !mismatch);
    CHECK(!getJSONResponse() && !getRawResponse());
    expect(version_url, NULL, "POST", group_filter, "");
    reply_status = 204;
    CHECK(search_address_book_groups_v4(group_filter, "835") == 0 && matched() && !getErrorCode() && !getJSONResponse());
    expect(NULL, NULL, NULL, NULL, NULL);
    CHECK(search_address_book_groups_v4(NULL, NULL) == ERR_PARAM && search_address_book_groups_v4("", "835") == ERR_PARAM);
    CHECK(search_address_book_groups_v4(group_filter, "") == ERR_PARAM && transfers == 0);

    expect(GROUPS "?" KEY, NULL, "POST", create, group);
    CHECK(create_address_book_group(create) == 0 && matched());
    expect(GROUPS "?" KEY, NULL, "PUT", update, group);
    CHECK(update_address_book_group(update) == 0 && matched());
    expect(GROUPS "?" KEY, NULL, "DELETE", "{\"group_id\":\"a/7 &\\\"\"}", success);
    CHECK(remove_address_book_group(id) == 0 && matched());

    ids = json_tokener_parse("[\"north\",\"A\\\"7\",\"north\",\"A\\u0000B\",\"M\\u00fcnchen\",\"\\u0000\"]");
    CHECK(ids);
    expect("https://api.route4me.com/api.v4/address_book.php?" KEY, NULL, "DELETE",
           "{\"address_ids\":[\"north\",\"A\\\"7\",\"north\",\"A\\u0000B\",\"M\\u00fcnchen\",\"\\u0000\"]}", success);
    CHECK(remove_address_book_contacts_v4(ids) == 0 && matched() && !headers);
    CHECK(json_object_array_length(ids) == 6);
    CHECK(!strcmp(json_object_get_string(json_object_array_get_idx(ids, 0)), "north"));
    CHECK(!strcmp(json_object_get_string(json_object_array_get_idx(ids, 1)), "A\"7"));
    CHECK(!strcmp(json_object_get_string(json_object_array_get_idx(ids, 2)), "north"));
    json_object *binary_id = json_object_array_get_idx(ids, 3);
    CHECK(json_object_get_string_len(binary_id) == 3 && !memcmp(json_object_get_string(binary_id), "A\0B", 3));
    CHECK(!strcmp(json_object_get_string(json_object_array_get_idx(ids, 4)), "M\xc3\xbcnchen"));
    json_object *nul_id = json_object_array_get_idx(ids, 5);
    CHECK(json_object_get_string_len(nul_id) == 1 && json_object_get_string(nul_id)[0] == '\0');

    expect(CONTACTS "?" KEY, NULL, "GET", NULL, contacts);
    CHECK(get_all_address_book_contacts(NULL) == 0 && matched());
    expect(CONTACTS "?" KEY "&limit=12&offset=7", NULL, "GET", NULL, contacts);
    CHECK(get_all_address_book_contacts(&page) == 0 && matched());

    int location_zero = 0, location_limit = 12, range_start = 3, range_end = 8, invalid_offset = -1;
    struct AddressBookLocationQuery options = {
        .address_ids = "9,7,9", .offset = &location_zero, .limit = &location_limit,
        .fields = "address_id,address_alias", .display = "unrouted",
        .query = "A & B", .start = &range_start, .end = &range_end
    };
    const char list_result[] = "{\"results\":[{\"address_id\":9}],\"total\":1}";
    expect(CONTACTS "?" KEY, NULL, "GET", NULL, list_result);
    CHECK(get_address_book_locations_v4(NULL) == 0 && matched());
    json_object *total;
    CHECK(json_object_object_get_ex(getJSONResponse(), "total", &total) && json_object_get_int(total) == 1);
    expect(CONTACTS "?" KEY "&address_id=9%2C7%2C9&offset=0&limit=12&fields=address_id%2Caddress_alias"
           "&display=unrouted&query=A%20%26%20B&start=3&end=8", NULL, "GET", NULL, list_result);
    CHECK(get_address_book_locations_v4(&options) == 0 && matched());
    struct AddressBookLocationQuery sparse = {.limit = &location_zero, .query = ""};
    expect(CONTACTS "?" KEY "&limit=0&query=", NULL, "GET", NULL, "malformed");
    CHECK(get_address_book_locations_v4(&sparse) == ERR_JSON && matched() && !getJSONResponse());
    sparse.offset = &invalid_offset;
    expect(NULL, NULL, "GET", NULL, NULL);
    CHECK(get_address_book_locations_v4(&sparse) == ERR_PARAM && transfers == 0);

    expect(GROUPS "?" KEY, NULL, "GET", NULL, "[] trailing");
    CHECK(list_address_book_groups(NULL) == ERR_JSON && matched() && !getJSONResponse());

    const char fields[] = "{\"data\":[\"gate\"]}";
    expect(V5_ADDRESSES "/custom-fields?" KEY, NULL, "GET", NULL, fields);
    CHECK(get_address_custom_fields_v5() == 0 && matched());
    json_object *data = NULL;
    CHECK(json_object_object_get_ex(getJSONResponse(), "data", &data));
    CHECK(json_object_is_type(data, json_type_array) && json_object_array_length(data) == 1);
    expect(V5_ADDRESSES "/job-tracker/result/a%2F7%20%26%22?" KEY, NULL, "GET", NULL, success);
    CHECK(get_address_job_result_v5(id) == 0 && matched());

    const char selected_ids[] = "{ \"address_ids\": [4294967301,3,4294967301] }\n";
    const char selected[] = "{\"fields\":[\"address_id\"],\"results\":[{\"address_id\":4294967301}],\"total\":1}";
    expect_json(V5_ADDRESSES "/show", "POST", selected_ids, selected);
    expect_bearer = 1;
    CHECK(get_address_book_contacts_by_ids_bearer_v5(selected_ids) == 0 && matched() && !headers);
    CHECK(json_object_object_get_ex(getJSONResponse(), "results", &data) && json_object_array_length(data) == 1);
    json_object *selected_id = NULL;
    CHECK(json_object_object_get_ex(json_object_array_get_idx(data, 0), "address_id", &selected_id) &&
          json_object_get_int64(selected_id) == INT64_C(4294967301));
    expect_json(V5_ADDRESSES "/show", "POST", selected_ids, "{} trailing");
    expect_bearer = 1;
    CHECK(get_address_book_contacts_by_ids_bearer_v5(selected_ids) == ERR_JSON && matched() && !getJSONResponse());
    expect(NULL, NULL, NULL, NULL, NULL);
    CHECK(get_address_book_contacts_by_ids_bearer_v5(NULL) == ERR_PARAM &&
          get_address_book_contacts_by_ids_bearer_v5("") == ERR_PARAM && !transfers);

    const char save_url[] = "https://api.route4me.com/api/address_book/save_geocoded.php?" KEY;
    const char save_body[] = "{\"optimization_problem_id\":\"region \\\"A\\\" & 2\"}";
    expect(save_url, NULL, "POST", save_body, "{\"status\":true,\"address_count\":2}");
    CHECK(save_geocoded_addresses("region \"A\" & 2") == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "address_count", &data) && json_object_get_int(data) == 2);
    expect(save_url, NULL, "POST", save_body, "{} trailing");
    CHECK(save_geocoded_addresses("region \"A\" & 2") == ERR_JSON && matched() && !getJSONResponse());
    expect(save_url, NULL, "POST", save_body, "{\"status\":false}");
    CHECK(save_geocoded_addresses("region \"A\" & 2") == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "status", &data) && !json_object_get_boolean(data));
    expect(NULL, NULL, "POST", NULL, NULL);
    CHECK(save_geocoded_addresses(NULL) == ERR_PARAM && save_geocoded_addresses("") == ERR_PARAM && !transfers);

    const char job_status[] = V5_ADDRESSES "/job-tracker/status/a%2F7%20%26%22";
    const char job_result[] = V5_ADDRESSES "/job-tracker/result/a%2F7%20%26%22";
    long code = 0;
    expect_json(V5_ADDRESSES "/job-tracker/status/a%2F7%20%26%22?" KEY, "GET", NULL, "{\"status\":true}");
    CHECK(get_address_job_status_v5(ADDRESS_JOB_QUERY_KEY, id, &code) == 0 && matched() && code == 200);
    CHECK(json_object_object_get_ex(getJSONResponse(), "status", &data) && json_object_get_boolean(data));
    expect_json(job_status, "GET", NULL, "");
    expect_bearer = 1;
    reply_status = 202;
    CHECK(get_address_job_status_v5(ADDRESS_JOB_BEARER, id, &code) == 0 && matched() && code == 202 &&
          !getJSONResponse());
    expect_json(job_result, "GET", NULL, "{\"error\":\"unknown job\"}");
    expect_bearer = 1;
    reply_status = 404;
    CHECK(get_address_job_result_with_status_v5(ADDRESS_JOB_BEARER, id, &code) == ERR_CURL_RESP &&
          matched() && code == 404 && getErrorCode() == ERR_CURL_RESP);
    expect_json(V5_ADDRESSES "/job-tracker/result/a%2F7%20%26%22?" KEY, "GET", NULL, "{} trailing");
    CHECK(get_address_job_result_with_status_v5(ADDRESS_JOB_QUERY_KEY, id, &code) == ERR_JSON &&
          matched() && code == 200 && !getJSONResponse());
    expect_json(job_result, "GET", NULL, "{\"results\":[]}");
    expect_bearer = 1;
    CHECK(get_address_job_result_with_status_v5(ADDRESS_JOB_BEARER, id, NULL) == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "results", &data) && json_object_is_type(data, json_type_array));
    expect(NULL, NULL, "GET", NULL, NULL);
    CHECK(get_address_job_status_v5(ADDRESS_JOB_QUERY_KEY, "..", &code) == ERR_PARAM && code == 0 && !transfers);
    CHECK(get_address_job_result_with_status_v5((enum AddressJobAuth)99, id, &code) == ERR_PARAM && !transfers);

    const char batch_create[] = "{ \"data\": [{\"address_1\":\"1 Main\"},{\"address_1\":\"2 Oak\"}] }\n";
    expect(V5_ADDRESSES "/batch-create?" KEY, NULL, "POST", batch_create, success);
    CHECK(batch_create_address_book_contacts_v5(batch_create) == 0 && matched() && !headers);
    CHECK(json_object_object_get_ex(getJSONResponse(), "status", &data) && json_object_get_boolean(data));

    const char batch_update[] = "{ \"address_ids\": [12,42], \"address_alias\": \"North\" }\n";
    const char updated[] = "[{\"address_id\":12},{\"address_id\":42}]";
    expect(V5_ADDRESSES "/batch-update?" KEY, NULL, "PUT", batch_update, updated);
    CHECK(batch_update_address_book_contacts_v5(batch_update) == 0 && matched() && !headers);
    CHECK(json_object_is_type(getJSONResponse(), json_type_array) && json_object_array_length(getJSONResponse()) == 2);

    const char cluster_data[] = "{\"data\":[]}";
    expect(CLUSTERS "?" KEY, NULL, "GET", NULL, cluster_data);
    CHECK(get_address_clusters_v5(NULL, NULL) == 0 && matched());
    expect(CLUSTERS "?" KEY "&display=", CLUSTERS "?display=&" KEY, "GET", NULL, cluster_data);
    CHECK(get_address_clusters_v5("", NULL) == 0 && matched());
    expect(CLUSTERS "?" KEY "&query=", CLUSTERS "?query=&" KEY, "GET", NULL, cluster_data);
    CHECK(get_address_clusters_v5(NULL, "") == 0 && matched());
    expect(CLUSTERS "?" KEY "&display=x%2Fy&query=north%20%26%20east",
           CLUSTERS "?display=x%2Fy&query=north%20%26%20east&" KEY, "GET", NULL, cluster_data);
    CHECK(get_address_clusters_v5("x/y", "north & east") == 0 && matched());

    const char cluster_query[] = "{ \"query\" : \"north & east\", \"display\" : \"all\" }\n";
    expect(CLUSTERS "?" KEY, NULL, "POST", cluster_query, cluster_data);
    CHECK(query_address_clusters_v5(cluster_query) == 0 && matched() && !headers);
    CHECK(json_object_object_get_ex(getJSONResponse(), "data", &data) && json_object_is_type(data, json_type_array));
    expect(CLUSTERS "?" KEY, NULL, "GET", NULL, "{} trailing");
    CHECK(get_address_clusters_v5(NULL, NULL) == ERR_JSON && matched() && !getJSONResponse());

    expect(NULL, NULL, NULL, NULL, NULL);
    CHECK(remove_address_book_contacts_v4(NULL) == ERR_PARAM);
    const char *bad_ids[] = {"{}", "\"one\"", "[]", "[\"\"]", "[\"valid\",17]", "[null]", "[{}]",
                             "[true,\"first\"]", "[\"first\",[],\"last\"]", "[\"last\",null]"};
    for (size_t i = 0; i < sizeof(bad_ids) / sizeof(bad_ids[0]); ++i) {
        invalid = json_tokener_parse(bad_ids[i]);
        CHECK(invalid && remove_address_book_contacts_v4(invalid) == ERR_PARAM);
        json_object_put(invalid);
        invalid = NULL;
    }
    CHECK(batch_create_address_book_contacts_v5(NULL) == ERR_PARAM && batch_create_address_book_contacts_v5("") == ERR_PARAM);
    CHECK(batch_update_address_book_contacts_v5(NULL) == ERR_PARAM && batch_update_address_book_contacts_v5("") == ERR_PARAM);
    const char *invalid_job_ids[] = {NULL, "", ".", ".."};
    for (size_t i = 0; i < sizeof(invalid_job_ids) / sizeof(invalid_job_ids[0]); ++i)
        CHECK(get_address_job_result_v5(invalid_job_ids[i]) == ERR_PARAM);
    CHECK(query_address_clusters_v5(NULL) == ERR_PARAM && query_address_clusters_v5("") == ERR_PARAM);
    const struct Limit negative_offset = {.offset = -1, .limit = 1};
    const struct Limit zero_limit = {.offset = 0, .limit = 0};
    CHECK(list_address_book_groups(&negative_offset) == ERR_PARAM);
    CHECK(list_address_book_groups(&zero_limit) == ERR_PARAM);
    CHECK(get_address_book_group(NULL) == ERR_PARAM && get_address_book_group("") == ERR_PARAM);
    CHECK(search_address_book_group_contacts(NULL) == ERR_PARAM && search_address_book_group_contacts("") == ERR_PARAM);
    CHECK(create_address_book_group(NULL) == ERR_PARAM && create_address_book_group("") == ERR_PARAM);
    CHECK(update_address_book_group(NULL) == ERR_PARAM && update_address_book_group("") == ERR_PARAM);
    CHECK(remove_address_book_group(NULL) == ERR_PARAM && remove_address_book_group("") == ERR_PARAM);
    CHECK(transfers == 0);

    cleanUp();
    char escaped_key[] = "off&line";
    init(escaped_key, 0);

    const char contacts_json[] = "{\"results\":[{\"address_id\":42}],\"total\":1}";
    const char default_contacts[] = CONTACTS "?api_key=off%26line&format=json";
    expect(default_contacts, NULL, "GET", NULL, contacts_json);
    CHECK(list_customer_contacts_v4(NULL) == 0 && matched() && !headers);
    json_object *contact_count;
    CHECK(json_object_object_get_ex(getJSONResponse(), "total", &contact_count) && json_object_get_int(contact_count) == 1);
    struct CustomerContactQueryV4 contact_query = {.address_ids = "", .fields = ""};
    expect(default_contacts, NULL, "GET", NULL, contacts_json);
    CHECK(list_customer_contacts_v4(&contact_query) == 0 && matched() && !headers);
    contact_query = (struct CustomerContactQueryV4){
        .address_ids = "9,7,9", .limit = 17, .offset = UINT64_MAX, .start = 4,
        .query = "A & B", .fields = "address_id,address_alias", .display = "unrouted"
    };
    const char selected_contacts[] = CONTACTS "?api_key=off%26line&format=json&address_id=9%2C7%2C9"
        "&limit=17&offset=18446744073709551615&start=4&query=A%20%26%20B&fields=address_id%2Caddress_alias&display=unrouted";
    expect(selected_contacts, NULL, "GET", NULL, contacts_json);
    CHECK(list_customer_contacts_v4(&contact_query) == 0 && matched() && !headers);
    const char v5_groups_url[] = "https://wh.route4me.com/modules/api/v5.0/address-book/groups?api_key=off%26line";
    const char v5_filter_url[] = "https://wh.route4me.com/modules/api/v5.0/address-book/groups/filter/all?api_key=off%26line";
    const char v5_groups[] = "{\"results\":[{\"group_id\":\"g-7\",\"group_name\":\"North\",\"group_color\":\"blue\",\"filter\":{}}]}";
    const char v5_filter[] = "{ \"rules\": {\"condition\":\"AND\",\"rules\":[{\"field\":\"address_city\",\"operator\":\"equal\","
                             "\"value\":\"North & East\"}]}, \"fields\":[\"address_id\"], \"order_by\":[[\"address_1\",\"desc\"]] }\n";
    const char v5_matches[] = "{\"results\":[{\"address_id\":42}],\"total\":1,\"fields\":null}";
    json_object *v5_results = NULL, *v5_value = NULL;
    expect(v5_groups_url, NULL, "GET", NULL, v5_groups);
    CHECK(list_address_book_groups_v5() == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "results", &v5_results) &&
          json_object_is_type(v5_results, json_type_array) && json_object_array_length(v5_results) == 1);
    CHECK(json_object_object_get_ex(json_object_array_get_idx(v5_results, 0), "group_id", &v5_value) &&
          json_object_is_type(v5_value, json_type_string) && !strcmp(json_object_get_string(v5_value), "g-7"));
    expect_json(v5_filter_url, "POST", v5_filter, v5_matches);
    CHECK(filter_addresses_by_group_rules_v5(v5_filter) == 0 && matched() && !headers);
    CHECK(json_object_object_get_ex(getJSONResponse(), "results", &v5_results) &&
          json_object_is_type(v5_results, json_type_array) && json_object_array_length(v5_results) == 1);
    CHECK(json_object_object_get_ex(json_object_array_get_idx(v5_results, 0), "address_id", &v5_value) &&
          json_object_get_int(v5_value) == 42);
    expect_json(v5_filter_url, "POST", v5_filter, "{} trailing");
    CHECK(filter_addresses_by_group_rules_v5(v5_filter) == ERR_JSON && matched() && !getJSONResponse() && !headers);
    expect(NULL, NULL, "POST", NULL, NULL);
    CHECK(filter_addresses_by_group_rules_v5(NULL) == ERR_PARAM && filter_addresses_by_group_rules_v5("") == ERR_PARAM);
    CHECK(transfers == 0);
    const char depots[] = "[{\"address_id\":17,\"is_depot\":1}]\n";
    expect(V5_ADDRESSES "/depots?api_key=off%26line", NULL, "GET", NULL, depots);
    CHECK(get_address_book_depots_v5() == 0 && matched());
    CHECK(json_object_is_type(getJSONResponse(), json_type_array) && json_object_array_length(getJSONResponse()) == 1);

    const char indexed[] = "{ \"results\" : [{\"address_id\":27}], \"total\" : 1 }\n";
    expect(INDEX, NULL, "GET", NULL, indexed);
    CHECK(get_address_book_index_v5(NULL) == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "results", &results) && json_object_array_length(results) == 1);
    struct AddressBookIndexQuery index_query = {0};
    expect(INDEX, NULL, "GET", NULL, indexed);
    CHECK(get_address_book_index_v5(&index_query) == 0 && matched());
    int zero = 0, count = 25;
    const int negative = -1;
    char phrase[] = "gate & A/B?";
    index_query = (struct AddressBookIndexQuery){
        .offset = &zero, .limit = &count, .display = "routed",
        .fields = "address_id,address_alias", .query = phrase
    };
    expect(INDEX "&offset=0&limit=25&display=routed&fields=address_id%2Caddress_alias&query=gate%20%26%20A%2FB%3F",
           NULL, "GET", NULL, indexed);
    CHECK(get_address_book_index_v5(&index_query) == 0 && matched());
    CHECK(index_query.query == phrase && !strcmp(phrase, "gate & A/B?") && zero == 0 && count == 25);
    index_query = (struct AddressBookIndexQuery){.limit = &zero, .query = ""};
    expect(INDEX "&limit=0&query=", NULL, "GET", NULL, "{} trailing");
    CHECK(get_address_book_index_v5(&index_query) == ERR_JSON && matched() && !getJSONResponse());
    expect(V5_ADDRESSES "/depots?api_key=off%26line", NULL, "GET", NULL, "[] trailing");
    CHECK(get_address_book_depots_v5() == ERR_JSON && matched() && !getJSONResponse());
    expect(NULL, NULL, NULL, NULL, NULL);
    index_query = (struct AddressBookIndexQuery){.offset = &negative};
    CHECK(get_address_book_index_v5(&index_query) == ERR_PARAM);
    index_query = (struct AddressBookIndexQuery){.limit = &negative};
    CHECK(get_address_book_index_v5(&index_query) == ERR_PARAM && transfers == 0);

    const char area_ids_url[] = V5_ADDRESSES "/export-by-area-ids?api_key=off%26line";
    const char areas_url[] = V5_ADDRESSES "/export-by-areas?api_key=off%26line";
    const char by_id[] = "{ \"territory_ids\" : [\"zone-7\",\"zone-7\"], \"filename\" : \"area ids.csv\" }\n";
    const char by_area[] = "{\"filter\":{\"selected_areas\":[{\"type\":\"circle\",\"value\":{"
        "\"center\":{\"lat\":1,\"lng\":2},\"distance\":3}}],\"filename\":\"sample.csv\"}}";
    expect_json(area_ids_url, "POST", by_id, "{ \"status\" : true }\n");
    CHECK(export_address_book_by_area_ids_v5(by_id) == 0 && matched() && !headers);
    CHECK(json_object_object_get_ex(getJSONResponse(), "status", &data) &&
          json_object_is_type(data, json_type_boolean) && json_object_get_boolean(data));
    expect_json(areas_url, "POST", by_area, "{\"status\":false,\"status_code\":409}");
    CHECK(export_address_book_by_areas_v5(by_area) == 0 && matched() && !headers);
    CHECK(json_object_object_get_ex(getJSONResponse(), "status", &data) &&
          json_object_is_type(data, json_type_boolean) && !json_object_get_boolean(data));
    CHECK(json_object_object_get_ex(getJSONResponse(), "status_code", &data) && json_object_get_int(data) == 409);
    expect_json(areas_url, "POST", by_area, "{} trailing");
    CHECK(export_address_book_by_areas_v5(by_area) == ERR_JSON && matched() && !getJSONResponse() && !headers);
    expect(NULL, NULL, NULL, NULL, NULL);
    CHECK(export_address_book_by_area_ids_v5(NULL) == ERR_PARAM && export_address_book_by_area_ids_v5("") == ERR_PARAM);
    CHECK(export_address_book_by_areas_v5(NULL) == ERR_PARAM && export_address_book_by_areas_v5("") == ERR_PARAM);
    CHECK(transfers == 0);

    const char pagination[] = V5_ADDRESSES "/index/pagination?api_key=off%26line";
    const char page_reply[] = "{ \"results\":[{\"address_id\":42}], \"total\":26, \"current_page\":2,"
        " \"last_page\":2, \"per_page\":25 }\n";
    expect_json(pagination, "GET", NULL, page_reply);
    CHECK(get_address_book_page_v5(NULL) == 0 && matched() && !headers);
    CHECK(json_object_object_get_ex(getJSONResponse(), "current_page", &data) && json_object_get_int(data) == 2);
    const uint32_t maximum = UINT32_MAX, zero_size = 0;
    struct AddressBookPageQuery page_query = {
        .page = &maximum, .per_page = &zero_size, .display = "unrouted",
        .fields = "address_id,address_alias", .query = "A & B/?"
    };
    expect_json(V5_ADDRESSES "/index/pagination?api_key=off%26line&page=4294967295&per_page=0&display=unrouted"
                "&fields=address_id%2Caddress_alias&query=A%20%26%20B%2F%3F", "GET", NULL, page_reply);
    CHECK(get_address_book_page_v5(&page_query) == 0 && matched() && !headers);
    page_query = (struct AddressBookPageQuery){.query = ""};
    expect_json(V5_ADDRESSES "/index/pagination?api_key=off%26line&query=", "GET", NULL, "{} trailing");
    CHECK(get_address_book_page_v5(&page_query) == ERR_JSON && matched() && !getJSONResponse() && !headers);

    const char full_search[] = "{ \"fields\":[\"address_id\"], \"filter\":{\"query\":\"depot\"}, \"offset\":0, \"limit\":3 }\n";
    const char page_search[] = "{\"filter\":{\"display\":\"routed\"},\"page\":2,\"per_page\":25}";
    const char lookup[] = "{ \"address_ids\" : [4294967301,42,4294967301] }\n";
    expect_json(INDEX, "POST", full_search, indexed);
    CHECK(search_address_book_index_v5(full_search) == 0 && matched() && !headers);
    CHECK(json_object_object_get_ex(getJSONResponse(), "total", &data) && json_object_get_int(data) == 1);
    expect_json(pagination, "POST", page_search, page_reply);
    CHECK(search_address_book_page_v5(page_search) == 0 && matched() && !headers);
    CHECK(json_object_object_get_ex(getJSONResponse(), "last_page", &data) && json_object_get_int(data) == 2);
    expect_json(V5_ADDRESSES "/show?api_key=off%26line", "POST", lookup,
                "{\"results\":[{\"address_id\":4294967301}],\"total\":1}");
    CHECK(get_address_book_contacts_by_ids_v5(lookup) == 0 && matched() && !headers);
    CHECK(json_object_object_get_ex(getJSONResponse(), "results", &results) && json_object_array_length(results) == 1);
    CHECK(json_object_object_get_ex(json_object_array_get_idx(results, 0), "address_id", &data) &&
          json_object_get_int64(data) == INT64_C(4294967301));
    expect_json(V5_ADDRESSES "/show?api_key=off%26line", "POST", lookup, "{} trailing");
    CHECK(get_address_book_contacts_by_ids_v5(lookup) == ERR_JSON && matched() && !getJSONResponse() && !headers);
    expect(NULL, NULL, NULL, NULL, NULL);
    CHECK(search_address_book_index_v5(NULL) == ERR_PARAM && search_address_book_index_v5("") == ERR_PARAM);
    CHECK(search_address_book_page_v5(NULL) == ERR_PARAM && search_address_book_page_v5("") == ERR_PARAM);
    CHECK(get_address_book_contacts_by_ids_v5(NULL) == ERR_PARAM && get_address_book_contacts_by_ids_v5("") == ERR_PARAM);
    CHECK(transfers == 0);

    const char member_url[] = "https://api.route4me.com/api.v4/address_book.php?member_id=4294967301&api_key=off%26line";
    const char contact[] = "{ \"address_1\" : \"1 Main St\", \"address_alias\" : \"Depot\" }\n";
    const char saved[] = "{\"address_id\":4294967301,\"address_alias\":\"Depot\"}";
    const char single_url[] = V5_ADDRESSES "?api_key=off%26line";
    expect_json(single_url, "POST", contact, saved);
    CHECK(add_address_book_contact_v5(contact) == 0 && matched() && !headers);
    CHECK(json_object_object_get_ex(getJSONResponse(), "address_id", &data) &&
          json_object_is_type(data, json_type_int) && json_object_get_int64(data) == INT64_C(4294967301));
    CHECK(json_object_object_get_ex(getJSONResponse(), "address_alias", &data) &&
          json_object_is_type(data, json_type_string) && !strcmp(json_object_get_string(data), "Depot"));
    expect_json(single_url, "POST", contact, "{} trailing");
    CHECK(add_address_book_contact_v5(contact) == ERR_JSON && matched() && !getJSONResponse() && !headers);

    const char facility_url[] = "https://wh.route4me.com/modules/api/v5.0/facilities?api_key=off%26line";
    const char facility[] = "{ \"facility_alias\":\"East\", \"address\":\"1 Main St\","
        " \"coordinates\":{\"lat\":1.25,\"lng\":-2.5}, \"facility_types\":[{\"facility_type_id\":3,\"is_default\":true}] }\n";
    expect_json(facility_url, "POST", facility, "{\"facility_id\":\"f-7\",\"facility_alias\":\"East\"}");
    CHECK(create_facility_v5(facility) == 0 && matched() && !headers);
    CHECK(json_object_object_get_ex(getJSONResponse(), "facility_id", &data) &&
          json_object_is_type(data, json_type_string) && !strcmp(json_object_get_string(data), "f-7"));
    const char type_url[] = "https://wh.route4me.com/modules/api/v5.0/address-book/locations/types?api_key=off%26line";
    const char location_type[] = "{ \"name\":\"Gate\", \"description\":\"Receiving & dispatch\","
        " \"is_parent_type\":false, \"is_child_type\":true }\n";
    expect_json(type_url, "POST", location_type, "{\"location_type_id\":\"t-2\",\"is_parent_type\":false}");
    CHECK(create_location_type_v5(location_type) == 0 && matched() && !headers);
    CHECK(json_object_object_get_ex(getJSONResponse(), "location_type_id", &data) &&
          json_object_is_type(data, json_type_string) && !strcmp(json_object_get_string(data), "t-2"));
    CHECK(json_object_object_get_ex(getJSONResponse(), "is_parent_type", &data) &&
          json_object_is_type(data, json_type_boolean) && !json_object_get_boolean(data));
    expect_json(type_url, "POST", location_type, "{} trailing");
    CHECK(create_location_type_v5(location_type) == ERR_JSON && matched() && !getJSONResponse() && !headers);
    expect(member_url, NULL, "POST", contact, saved);
    CHECK(add_address_book_contact_for_member_v4(INT64_C(4294967301), contact) == 0 && matched() && !headers);
    CHECK(json_object_object_get_ex(getJSONResponse(), "address_id", &data) && json_object_get_int64(data) == INT64_C(4294967301));
    const char update_url[] = V5_ADDRESSES "/9223372036854775807?api_key=off%26line";
    const char changes[] = "{ \"first_name\" : \"Alex\", \"service_time\" : 300 }\n";
    expect_json(update_url, "PUT", changes, "{\"address_id\":9223372036854775807,\"service_time\":300}");
    CHECK(update_address_book_contact_v5(INT64_MAX, changes) == 0 && matched() && !headers);
    CHECK(json_object_object_get_ex(getJSONResponse(), "address_id", &data) && json_object_get_int64(data) == INT64_MAX);
    const char delete_url[] = V5_ADDRESSES "/delete-by-areas?api_key=off%26line";
    const char area_filter[] = "{ \"filter\" : {\"selected_areas\":[{\"type\":\"circle\",\"value\":{"
        "\"center\":{\"lat\":1,\"lng\":2},\"distance\":3}}]} }\n";
    expect_json(delete_url, "DELETE", area_filter, "{\"status\":false}");
    CHECK(remove_address_book_contacts_by_areas_v5(area_filter) == 0 && matched() && !headers);
    CHECK(json_object_object_get_ex(getJSONResponse(), "status", &data) &&
          json_object_is_type(data, json_type_boolean) && !json_object_get_boolean(data));
    expect_json(delete_url, "DELETE", area_filter, "{} trailing");
    CHECK(remove_address_book_contacts_by_areas_v5(area_filter) == ERR_JSON && matched() && !getJSONResponse() && !headers);
    expect(NULL, NULL, NULL, NULL, NULL);
    CHECK(add_address_book_contact_for_member_v4(0, contact) == ERR_PARAM &&
          add_address_book_contact_for_member_v4(1, NULL) == ERR_PARAM && add_address_book_contact_for_member_v4(1, "") == ERR_PARAM);
    CHECK(add_address_book_contact_v5(NULL) == ERR_PARAM && add_address_book_contact_v5("") == ERR_PARAM);
    CHECK(create_facility_v5(NULL) == ERR_PARAM && create_facility_v5("") == ERR_PARAM);
    CHECK(create_location_type_v5(NULL) == ERR_PARAM && create_location_type_v5("") == ERR_PARAM);
    CHECK(update_address_book_contact_v5(-1, changes) == ERR_PARAM && update_address_book_contact_v5(1, "") == ERR_PARAM &&
          update_address_book_contact_v5(1, NULL) == ERR_PARAM);
    CHECK(remove_address_book_contacts_by_areas_v5(NULL) == ERR_PARAM && remove_address_book_contacts_by_areas_v5("") == ERR_PARAM);
    CHECK(transfers == 0);
done:
    json_object_put(invalid);
    json_object_put(ids);
    cleanUp();
    return result;
}
