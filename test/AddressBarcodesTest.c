#include <route4me.h>
#include <curl/curl.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#define BASE "https://wh.route4me.com/modules/api/v5.0/address-barcodes"
#define KEY "?api_key=offline%2B%2F"
#define CHECK(expr) do { if (!(expr)) { fprintf(stderr, "Barcode check failed at line %d\n", __LINE__); return 1; } } while (0)

static const char *url, *payload, *expected_url, *expected_body, *reply;
static struct curl_slist *headers;
static int post, bearer, transfers, mismatch;
static long http_code;
static curl_write_callback writer;
static void *context;

static void expect(const char *target, int token, const char *body, int code, const char *response)
{
    expected_url = target; bearer = token; expected_body = body; http_code = code; reply = response;
    url = payload = NULL; post = 0;
}

CURLcode __wrap_curl_easy_setopt(CURL *handle, CURLoption option, ...)
{
    (void)handle;
    va_list args;
    va_start(args, option);
    switch (option) {
    case CURLOPT_URL: url = va_arg(args, const char *); break;
    case CURLOPT_POST: post = va_arg(args, long) == 1; break;
    case CURLOPT_POSTFIELDS: payload = va_arg(args, const char *); break;
    case CURLOPT_HTTPHEADER: {
        struct curl_slist *next = va_arg(args, struct curl_slist *);
        if (headers && next) mismatch = 1;
        headers = next;
        break;
    }
    case CURLOPT_WRITEFUNCTION: writer = va_arg(args, curl_write_callback); break;
    case CURLOPT_WRITEDATA: context = va_arg(args, void *); break;
    case CURLOPT_MIMEPOST:
    case CURLOPT_CUSTOMREQUEST: mismatch = 1; break;
    default: break;
    }
    va_end(args);
    return CURLE_OK;
}

CURLcode __wrap_curl_easy_getinfo(CURL *handle, CURLINFO info, ...)
{
    (void)handle;
    if (info != CURLINFO_RESPONSE_CODE) return CURLE_UNKNOWN_OPTION;
    va_list args;
    va_start(args, info);
    *va_arg(args, long *) = http_code;
    va_end(args);
    return CURLE_OK;
}

CURLcode __wrap_curl_easy_perform(CURL *handle)
{
    (void)handle;
    int accept = 0, content = 0, token = 0;
    for (const struct curl_slist *h = headers; h; h = h->next) {
        if (!strcmp(h->data, "Accept: application/json")) ++accept;
        else if (!strcmp(h->data, "Content-Type: application/json")) ++content;
        else if (!strcmp(h->data, "Authorization: Bearer offline+/")) ++token;
        else mismatch = 1;
    }
    if (!url || strcmp(url, expected_url) || post != (expected_body != NULL) || accept != 1 ||
        token != bearer || content != post || (expected_body ? (!payload || strcmp(payload, expected_body)) : payload != NULL))
        mismatch = 1;
    ++transfers;
    size_t n = strlen(reply);
    if (n && (!writer || writer((char *)reply, 1, n, context) != n)) return CURLE_WRITE_ERROR;
    return CURLE_OK;
}

int main(void)
{
    char key[] = "offline+/";
    init(key, 0);
    int64_t id = INT64_C(5000000001);
    uint32_t limit = 10;
    struct AddressBarcodeQuery query = {"r /+", &id, &limit, "page #2"};
    const char page[] = "{ \"status\":\"ok\", \"next_page_cursor\":\"after\", \"data\":[{\"barcode\":\"B2\"}] }";
    const char body[] = "{ \"route_id\":\"r\", \"route_destination_id\":5000000001, \"barcodes\":["
                        "{\"barcode\":\"A\",\"lat\":1,\"lng\":2,\"timestamp_date\":3,\"timestamp_utc\":4,"
                        "\"scanned_at\":\"2022-03-17 00:01:02\",\"scan_type\":\"QR-code\"},{\"barcode\":\"B2\"}] }\n";

    expect(BASE KEY "&route_id=r%20%2F%2B&route_destination_id=5000000001&limit=10&cursor=page%20%232", 0, NULL, 200, page);
    CHECK(get_address_barcodes_v5(BARCODE_QUERY_KEY, &query) == 0 && !strcmp(getRawResponse(), page));
    json_object *held = json_object_get(getJSONResponse()), *cursor = NULL, *data = NULL;
    CHECK(held && json_object_object_get_ex(held, "next_page_cursor", &cursor));
    CHECK(!strcmp(json_object_get_string(cursor), "after") && json_object_object_get_ex(held, "data", &data));
    CHECK(json_object_array_length(data) == 1);

    query.cursor = "";
    expect(BASE KEY "&route_id=r%20%2F%2B&route_destination_id=5000000001&limit=10", 0, NULL, 200, page);
    CHECK(get_address_barcodes_v5(BARCODE_QUERY_KEY, &query) == 0);
    expect(BASE "?route_id=r%20%2F%2B&route_destination_id=5000000001&limit=10&cursor=", 1, NULL, 200, page);
    CHECK(get_address_barcodes_v5(BARCODE_BEARER, &query) == 0);
    expect(BASE, 1, NULL, 200, "{} trailing");
    CHECK(get_address_barcodes_v5(BARCODE_BEARER, NULL) == ERR_JSON && !getJSONResponse() && !strcmp(getRawResponse(), reply));
    expect(BASE KEY, 0, body, 200, "{\"status\":true}");
    CHECK(save_address_barcodes_v5(BARCODE_QUERY_KEY, body) == 0 && getJSONResponse() && !strcmp(getRawResponse(), reply));
    expect(BASE, 1, body, 204, "");
    CHECK(save_address_barcodes_v5(BARCODE_BEARER, body) == 0 && !getJSONResponse() && getRawResponse() && !*getRawResponse());
    expect(BASE, 1, body, 403, "{\"status\":false}");
    CHECK(save_address_barcodes_v5(BARCODE_BEARER, body) == ERR_CURL_RESP && !getRawResponse() && !getJSONResponse());
    expect(BASE, 1, body, 200, "{\"status\":true}");
    CHECK(save_address_barcodes_v5(BARCODE_BEARER, body) == 0 && !getErrorCode() && getJSONResponse());
    CHECK(!mismatch && transfers == 8 && !headers && !strcmp(json_object_get_string(cursor), "after"));

    CHECK(save_address_barcodes_v5(BARCODE_QUERY_KEY, NULL) == ERR_PARAM);
    CHECK(save_address_barcodes_v5(BARCODE_BEARER, "") == ERR_PARAM);
    CHECK(get_address_barcodes_v5((enum AddressBarcodeAuthentication)99, NULL) == ERR_PARAM);
    CHECK(transfers == 8);
    json_object_put(held);
    cleanUp();
    return 0;
}
