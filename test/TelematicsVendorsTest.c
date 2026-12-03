#include <curl/curl.h>
#include <route4me.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

static const char *endpoint, *reply;
static const char *const *parameters;
static size_t parameter_count;
static const char *url;
static int want_accept, transfers, mismatch, releases;
static struct curl_slist *headers, *owned_headers;
static curl_write_callback writer;
static void *context;

static void expect(const char *base, const char *const *query, size_t count,
                   const char *response, int accept)
{
    endpoint = base;
    parameters = query;
    parameter_count = count;
    reply = response;
    want_accept = accept;
    url = NULL;
    writer = NULL;
    context = NULL;
    transfers = mismatch = releases = 0;
}

static int url_matches(void)
{
    if (!url || !endpoint)
        return 0;
    size_t path_length = strlen(endpoint);
    if (strncmp(url, endpoint, path_length) || url[path_length] != '?')
        return 0;
    unsigned seen = 0;
    const char *field = url + path_length + 1;
    for (;;) {
        const char *end = strchr(field, '&');
        size_t len = end ? (size_t)(end - field) : strlen(field);
        size_t i = 0;
        while (i < parameter_count &&
               (strlen(parameters[i]) != len || memcmp(field, parameters[i], len)))
            ++i;
        if (i == parameter_count || seen & (1u << i))
            return 0;
        seen |= 1u << i;
        if (!end)
            return seen == (1u << parameter_count) - 1u;
        field = end + 1;
    }
}

CURLcode __wrap_curl_easy_setopt(CURL *handle, CURLoption option, ...)
{
    (void)handle;
    va_list args;
    va_start(args, option);
    switch (option) {
        case CURLOPT_URL: url = va_arg(args, const char *); break;
        case CURLOPT_POST: mismatch |= va_arg(args, long) != 0; break;
        case CURLOPT_POSTFIELDS:
        case CURLOPT_MIMEPOST:
            mismatch = 1;
            break;
        case CURLOPT_CUSTOMREQUEST: {
            const char *method = va_arg(args, const char *);
            mismatch |= method && strcmp(method, "GET");
            break;
        }
        case CURLOPT_HTTPHEADER:
            headers = va_arg(args, struct curl_slist *);
            if (headers) {
                if (owned_headers)
                    mismatch = 1;
                owned_headers = headers;
            }
            break;
        case CURLOPT_WRITEFUNCTION: writer = va_arg(args, curl_write_callback); break;
        case CURLOPT_WRITEDATA: context = va_arg(args, void *); break;
        default: break;
    }
    va_end(args);
    return CURLE_OK;
}

void __real_curl_slist_free_all(struct curl_slist *);

void __wrap_curl_slist_free_all(struct curl_slist *list)
{
    if (list) {
        if (owned_headers != list || headers)
            mismatch = 1;
        owned_headers = NULL;
        ++releases;
    }
    __real_curl_slist_free_all(list);
}

CURLcode __wrap_curl_easy_perform(CURL *handle)
{
    (void)handle;
    ++transfers;
    if (!url_matches())
        mismatch = 1;
    if (want_accept) {
        if (!headers || !headers->data || strcmp(headers->data, "Accept: application/json") || headers->next)
            mismatch = 1;
    } else if (headers) {
        mismatch = 1;
    }
    if (reply) {
        size_t length = strlen(reply);
        if (!writer || writer((char *)reply, 1, length, context) != length)
            mismatch = 1;
    }
    return CURLE_OK;
}

static int received(enum json_type type)
{
    return transfers == 1 && !mismatch && !headers && !owned_headers &&
           releases == want_accept && getRawResponse() && !strcmp(getRawResponse(), reply) &&
           json_object_is_type(getJSONResponse(), type);
}

#define COUNT(items) (sizeof(items) / sizeof((items)[0]))
#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "Vendor request check failed at line %d: %s\n", __LINE__, #condition); \
        result = 1; \
        goto done; \
    } \
} while (0)

int main(void)
{
    const char *catalog = "https://telematics.route4me.com/api/vendors.php";
    const char *const key_only[] = {"api_key=offline"};
    const char *const lookup[] = {"api_key=offline", "vendor_id=17"};
    const char *const filters[] = {"api_key=offline", "s=Fleet%20%26%20GPS", "feature=real%2Ftime",
        "size=global", "country=GB", "page=1", "per_page=15", "is_integrated=1"};
    const char *const explicit_zero[] = {"api_key=offline", "is_integrated=0"};
    const char *const comparison[] = {"api_key=offline", "vendors=1%2C50%2C52"};
    const char *const connection[] = {"api_key=offline", "api_token=demo%2F%26%20token"};
    const char *const single[] = {"api_key=offline", "api_token=demo%2F%26%20token",
                                  "connection_token=unit%3F%26%20%2F"};
    const char *connections = "https://api.route4me.com/api.v4/telematics/connections.php";
    const char *gateway_vendors = "https://api.route4me.com/api.v4/telematics/vendors.php";
    int yes = 1, no = 0, invalid = 2, result = 0;
    char key[] = "offline";
    init(key, 0);

    expect(catalog, key_only, COUNT(key_only), "{\"vendors\":[]}", 0);
    CHECK(get_telematics_vendors(NULL) == 0 && received(json_type_object));
    struct VendorQuery q = {.vendor_id = "17"};
    expect(catalog, lookup, COUNT(lookup), "{\"vendor\":{\"vendor_id\":17}}", 0);
    CHECK(get_telematics_vendors(&q) == 0 && received(json_type_object));

    q = (struct VendorQuery){.search="Fleet & GPS", .feature="real/time", .size="global", .country="GB",
                             .is_integrated=&yes, .page=1, .per_page=15};
    expect(catalog, filters, COUNT(filters), "{\"vendors\":[{}]}", 0);
    CHECK(get_telematics_vendors(&q) == 0 && received(json_type_object));
    q = (struct VendorQuery){.is_integrated=&no};
    expect(catalog, explicit_zero, COUNT(explicit_zero), "{\"vendors\":[]}", 0);
    CHECK(get_telematics_vendors(&q) == 0 && received(json_type_object));
    q = (struct VendorQuery){.vendor_ids="1,50,52"};
    expect(catalog, comparison, COUNT(comparison), "{\"vendors\":[{},{}]}", 0);
    CHECK(get_telematics_vendors(&q) == 0 && received(json_type_object));

    expect("https://oa.route4me.com/api/v1/vendors", key_only, COUNT(key_only), "[]", 1);
    CHECK(get_oa_vendors() == 0 && received(json_type_array));
    expect(connections, connection, COUNT(connection), "[]", 0);
    CHECK(get_telematics_connections("demo/& token") == 0 && received(json_type_array));
    expect(connections, single, COUNT(single), "{\"connection_name\":\"example\"}", 0);
    CHECK(get_telematics_connection("demo/& token", "unit?& /") == 0 && received(json_type_object));
    expect(gateway_vendors, connection, COUNT(connection), "[{\"vendor_id\":17}]", 0);
    CHECK(get_telematics_gateway_vendors("demo/& token") == 0 && received(json_type_array));
    CHECK(json_object_array_length(getJSONResponse()) == 1);

    expect(catalog, key_only, COUNT(key_only), "{\"vendors\":[]}", 0);
    CHECK(get_telematics_vendors(NULL) == 0 && received(json_type_object));

    expect(NULL, NULL, 0, NULL, 0);
    q = (struct VendorQuery){.page=-1};
    CHECK(get_telematics_vendors(&q) == ERR_PARAM);
    q = (struct VendorQuery){.per_page=-1};
    CHECK(get_telematics_vendors(&q) == ERR_PARAM);
    q = (struct VendorQuery){.is_integrated=&invalid};
    CHECK(get_telematics_vendors(&q) == ERR_PARAM);
    CHECK(get_telematics_connections(NULL) == ERR_PARAM && get_telematics_connections("") == ERR_PARAM);
    CHECK(get_telematics_connection(NULL, "unit") == ERR_PARAM && get_telematics_connection("", "unit") == ERR_PARAM);
    CHECK(get_telematics_connection("demo", NULL) == ERR_PARAM && get_telematics_connection("demo", "") == ERR_PARAM);
    CHECK(get_telematics_gateway_vendors(NULL) == ERR_PARAM && get_telematics_gateway_vendors("") == ERR_PARAM);
    CHECK(transfers == 0 && !mismatch);
done:
    cleanUp();
    return result;
}
