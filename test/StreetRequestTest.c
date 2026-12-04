#include <curl/curl.h>
#include <route4me.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#define GEOCODE "https://api.route4me.com/api/address.php?address=A%20%26%20B%2F%231&format=json"
#define AUTOCOMPLETE "https://api.route4me.com/autocomplete.php?address=A%20%26%20B%2F%231"
#define KEY "&api_key=test%2Bkey%2F"
#define STREETS "https://rapid.route4me.com/street_data/"

static const char *expected_url;
static int matched_requests, transfers, failed;
static curl_write_callback writer;
static void *writer_data;
static const char *reply;
static const char one_street[] = "{ \"zipcode\": \"02108\", \"street_name\": \"Beacon Street\" }";
static const char street_list[] = "[ { \"zipcode\": \"02108\", \"street_name\": \"Charles Street\" } ]";

CURLcode __wrap_curl_easy_setopt(CURL *handle, CURLoption option, ...)
{
    (void)handle;
    va_list args;
    va_start(args, option);
    switch (option) {
        case CURLOPT_URL: {
            const char *url = va_arg(args, const char *);
            if (expected_url && strcmp(url, expected_url) == 0)
                ++matched_requests;
            else {
                fprintf(stderr, "Unexpected street request URL: %s\n", url);
                failed = 1;
            }
            break;
        }
        case CURLOPT_WRITEFUNCTION: writer = va_arg(args, curl_write_callback); break;
        case CURLOPT_WRITEDATA: writer_data = va_arg(args, void *); break;
        case CURLOPT_HTTPHEADER: if (va_arg(args, struct curl_slist *)) failed = 1; break;
        case CURLOPT_POST:
        case CURLOPT_POSTFIELDS:
        case CURLOPT_CUSTOMREQUEST:
        case CURLOPT_MIMEPOST: failed = 1; break;
        default: break;
    }
    va_end(args);
    return CURLE_OK;
}

CURLcode __wrap_curl_easy_perform(CURL *handle)
{
    (void)handle;
    ++transfers;
    size_t length = strlen(reply);
    if (!writer || writer((char *)reply, 1, length, writer_data) != length)
        failed = 1;
    return CURLE_OK;
}

static int received(int status, enum json_type type)
{
    return status == 0 && getRawResponse() && !strcmp(getRawResponse(), reply) &&
           json_object_is_type(getJSONResponse(), type);
}

static int has_street(json_object *street, const char *name)
{
    json_object *zipcode = NULL, *street_name = NULL;
    return json_object_is_type(street, json_type_object) &&
           json_object_object_get_ex(street, "zipcode", &zipcode) &&
           json_object_is_type(zipcode, json_type_string) &&
           strcmp(json_object_get_string(zipcode), "02108") == 0 &&
           json_object_object_get_ex(street, "street_name", &street_name) &&
           json_object_is_type(street_name, json_type_string) &&
           strcmp(json_object_get_string(street_name), name) == 0;
}

static void check_street_list(int status, const char *expected_name)
{
    json_object *list = getJSONResponse();
    size_t expected_count = expected_name ? 1 : 0;
    if (!received(status, json_type_array) || json_object_array_length(list) != expected_count ||
        (expected_name && !has_street(json_object_array_get_idx(list, 0), expected_name))) {
        fprintf(stderr, "Expected a street list with %zu records (SDK result %d).\n", expected_count, status);
        failed = 1;
    }
}

static void check_search(const char *endpoint, const char *zip, const char *house, const struct Limit *page,
                         const char *expected_name)
{
    expected_url = endpoint;
    reply = expected_name ? street_list : "[]";
    check_street_list(search_rapid_street_addresses(zip, house, page), expected_name);
}

int main(void)
{
    char key[] = "test";
    const struct Limit page = {37, 10};
    init(key, 0);

    expected_url = STREETS "1234567890/?api_key=test";
    reply = one_street;
    int status = get_street_address(1234567890);
    if (!received(status, json_type_object) || !has_street(getJSONResponse(), "Beacon Street")) {
        fprintf(stderr, "Street lookup did not return the requested record (SDK result %d).\n", status);
        failed = 1;
    }
    json_object *retained = json_object_get(getJSONResponse());
    expected_url = STREETS "37/10/?api_key=test";
    reply = street_list;
    check_street_list(get_all_streets(&page), "Charles Street");
    expected_url = STREETS "?api_key=test";
    reply = "[]";
    check_street_list(get_all_streets(NULL), NULL);
    if (!has_street(retained, "Beacon Street") || page.offset != 37 || page.limit != 10)
        failed = 1;
    json_object_put(retained);

    check_search(STREETS "zipcode/02108/?api_key=test", "02108", NULL, NULL, "Charles Street");
    check_search(STREETS "zipcode/A%20B/37/10/?api_key=test", "A B", NULL, &page, NULL);
    check_search(STREETS "service/02108/01A/?api_key=test", "02108", "01A", NULL, "Charles Street");
    check_search(STREETS "service/02108/A%2F2%20%26/37/10/?api_key=test", "02108", "A/2 &", &page, NULL);

    expected_url = NULL;
    const char *before_invalid = getRawResponse();
    const struct Limit invalid = {-1, 10};
    if (search_rapid_street_addresses(NULL, NULL, NULL) != ERR_PARAM ||
        search_rapid_street_addresses("", NULL, NULL) != ERR_PARAM ||
        search_rapid_street_addresses("02108", "", NULL) != ERR_PARAM ||
        search_rapid_street_addresses("..", NULL, NULL) != ERR_PARAM ||
        search_rapid_street_addresses("02108", ".", NULL) != ERR_PARAM ||
        search_rapid_street_addresses("02108", NULL, &invalid) != ERR_PARAM ||
        before_invalid != getRawResponse())
        failed = 1;

    expected_url = STREETS "1/?api_key=test";
    reply = "{";
    if (get_street_address(1) != ERR_JSON || getJSONResponse() ||
        !getRawResponse() || strcmp(getRawResponse(), reply))
        failed = 1;
    expected_url = STREETS "?api_key=test";
    reply = "";
    if (get_all_streets(NULL) != ERR_CURL_EMPTY)
        failed = 1;

    cleanUp();
    if (failed || matched_requests != 9 || transfers != 9)
        return 1;
    char lookup_key[] = "test+key/";
    init(lookup_key, 0);
    expected_url = STREETS "21/?api_key=test%2Bkey%2F";
    reply = one_street;
    if (!received(get_street_address(21), json_type_object))
        failed = 1;
    expected_url = STREETS "?api_key=test%2Bkey%2F";
    reply = street_list;
    check_street_list(get_all_streets(NULL), "Charles Street");
    check_search(STREETS "zipcode/02108/?api_key=test%2Bkey%2F", "02108", NULL, NULL, "Charles Street");
    int yes = 1, no = 0, invalid_mode = 2;
    const char *address = "A & B/#1";
    expected_url = GEOCODE KEY;
    reply = "{\"lat\":40.1,\"lng\":-73.2}";
    if (!received(geocode_address(address, NULL), json_type_object))
        failed = 1;
    expected_url = GEOCODE "&detailed=false" KEY;
    if (!received(geocode_address(address, &no), json_type_object))
        failed = 1;
    expected_url = GEOCODE "&detailed=true" KEY;
    reply = "[{\"coordinates\":{\"lat\":40.1,\"lng\":-73.2}}]";
    if (!received(geocode_address(address, &yes), json_type_array))
        failed = 1;
    expected_url = AUTOCOMPLETE "&include_ab=true&include_orders=false" KEY;
    reply = "[{\"name\":\"Office\",\"coordinates\":{\"lat\":40.1,\"lng\":-73.2}}]";
    if (!received(autocomplete_address(address, 1, 0), json_type_array))
        failed = 1;
    expected_url = AUTOCOMPLETE "&include_ab=false&include_orders=true" KEY;
    reply = "[]";
    if (!received(autocomplete_address(address, 0, 1), json_type_array))
        failed = 1;
    expected_url = GEOCODE KEY;
    reply = "{} trailing";
    if (geocode_address(address, NULL) != ERR_JSON || getJSONResponse() ||
        !getRawResponse() || strcmp(getRawResponse(), reply))
        failed = 1;
    expected_url = NULL;
    const char *previous = getRawResponse();
    if (geocode_address(NULL, NULL) != ERR_PARAM || geocode_address("", &yes) != ERR_PARAM ||
        geocode_address(address, &invalid_mode) != ERR_PARAM || autocomplete_address("", 1, 0) != ERR_PARAM ||
        autocomplete_address(address, -1, 1) != ERR_PARAM || autocomplete_address(address, 0, 2) != ERR_PARAM ||
        previous != getRawResponse())
        failed = 1;
    cleanUp();
    return failed || matched_requests != 18 || transfers != 18;
}
