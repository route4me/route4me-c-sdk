#include <curl/curl.h>
#include <route4me.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#define GEOCODE "https://api.route4me.com/api/address.php?address=A%20%26%20B%2F%231&format=json"
#define AUTOCOMPLETE "https://api.route4me.com/autocomplete.php?address=A%20%26%20B%2F%231"
#define KEY "&api_key=test%2Bkey%2F"

static const char *expected_url;
static int matched_requests, transfers, failed;
static curl_write_callback writer;
static void *writer_data;
static const char *reply = "{\"results\":[]}";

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

static void check_search(const char *endpoint, const char *zip, const char *house, const struct Limit *page)
{
    expected_url = endpoint;
    if (search_rapid_street_addresses(zip, house, page) != 0 ||
        !getRawResponse() || strcmp(getRawResponse(), reply) ||
        !json_object_is_type(getJSONResponse(), json_type_object))
        failed = 1;
}

static int received(int status, enum json_type type)
{
    return status == 0 && getRawResponse() && !strcmp(getRawResponse(), reply) &&
           json_object_is_type(getJSONResponse(), type);
}

int main(void)
{
    char key[] = "test";
    const struct Limit page = {37, 10};
    init(key, 0);

    expected_url = "https://rapid.route4me.com/street_data/1234567890/?api_key=test";
    get_street_address(1234567890);
    expected_url = "https://rapid.route4me.com/street_data/37/10/?api_key=test";
    get_all_streets(&page);
    expected_url = "https://rapid.route4me.com/street_data/?api_key=test";
    get_all_streets(NULL);

    check_search("https://rapid.route4me.com/street_data/zipcode/02108/?api_key=test",
                 "02108", NULL, NULL);
    check_search("https://rapid.route4me.com/street_data/zipcode/A%20B/37/10/?api_key=test",
                 "A B", NULL, &page);
    check_search("https://rapid.route4me.com/street_data/service/02108/01A/?api_key=test",
                 "02108", "01A", NULL);
    check_search("https://rapid.route4me.com/street_data/service/02108/A%2F2%20%26/37/10/?api_key=test",
                 "02108", "A/2 &", &page);

    expected_url = NULL;
    const struct Limit invalid = {-1, 10};
    if (search_rapid_street_addresses(NULL, NULL, NULL) != ERR_PARAM ||
        search_rapid_street_addresses("", NULL, NULL) != ERR_PARAM ||
        search_rapid_street_addresses("02108", "", NULL) != ERR_PARAM ||
        search_rapid_street_addresses("..", NULL, NULL) != ERR_PARAM ||
        search_rapid_street_addresses("02108", ".", NULL) != ERR_PARAM ||
        search_rapid_street_addresses("02108", NULL, &invalid) != ERR_PARAM)
        failed = 1;

    cleanUp();
    if (failed || matched_requests != 7 || transfers != 7)
        return 1;
    char lookup_key[] = "test+key/";
    init(lookup_key, 0);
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
    return failed || matched_requests != 13 || transfers != 13;
}
