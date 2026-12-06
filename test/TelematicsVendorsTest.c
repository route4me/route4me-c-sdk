#define _POSIX_C_SOURCE 200809L
#include <curl/curl.h>
#include <curl/mprintf.h>
#include <route4me.h>
#include <errno.h>
#include <inttypes.h>
#include <limits.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define CATALOG "https://telematics.route4me.com/api/vendors.php"
#define GATEWAY "https://production-api-telematics.route4me.com/api/connections"
#define GATEWAY_VEHICLES GATEWAY "/fleet%20%2F%3F%26/vehicles"
#define GATEWAY_ERRORS "https://production-api-telematics.route4me.com/api/errors"
#define GATEWAY_INFO "https://production-api-telematics.route4me.com/api/info"
#define GATEWAY_INFO_ITEM GATEWAY_INFO "/vehicle/unit%20%2F%23%3F%2B"

static const char *endpoint, *reply;
static const char *const *parameters;
static size_t parameter_count;
static const char *url, *method, *body, *want_method, *want_body;
static const char *want_accept;
static long http_status;
static const char *next_endpoint, *next_reply;
static const char *const *next_query;
static long next_status;
static int require_quiet;
static int transfers, mismatch, releases;
static struct curl_slist *headers, *owned_headers;
static curl_write_callback writer;
static void *context;
static int timing;

#ifdef VENDOR_COUNTERS
static int building;
static size_t formats, format_bytes, escapes, reallocs, largest_buffer, url_bytes, fail_escape, fail_realloc;
static int fail_format;
static size_t decimal_formats;

int __wrap_snprintf(char *buffer, size_t size, const char *format, ...)
{
    if (building && !strcmp(format, "%d"))
        ++decimal_formats;
    va_list args;
    va_start(args, format);
    int count = vsnprintf(buffer, size, format, args);
    va_end(args);
    return count;
}

char *__wrap_curl_maprintf(const char *format, ...)
{
    if (building && fail_format)
        return NULL;
    va_list args;
    va_start(args, format);
    char *output = curl_mvaprintf(format, args);
    va_end(args);
    if (building && output && !strncmp(output, CATALOG "?", sizeof(CATALOG))) {
        ++formats;
        format_bytes += strlen(output);
    }
    return output;
}

char *__real_curl_easy_escape(CURL *, const char *, int);
char *__wrap_curl_easy_escape(CURL *handle, const char *value, int length)
{
    if (building && ++escapes == fail_escape)
        return NULL;
    return __real_curl_easy_escape(handle, value, length);
}

void *__real_realloc(void *, size_t);
void *__wrap_realloc(void *ptr, size_t size)
{
    if (building) {
        if (size > largest_buffer)
            largest_buffer = size;
        if (++reallocs == fail_realloc)
            return NULL;
    }
    return __real_realloc(ptr, size);
}
#endif

static void expect(const char *base, const char *const *query, size_t count,
                   const char *response, int accept)
{
    endpoint = base;
    parameters = query;
    parameter_count = count;
    reply = response;
    want_accept = accept ? "Accept: application/json" : NULL;
    http_status = 200;
    url = NULL;
    method = want_method = "GET";
    body = want_body = NULL;
    writer = NULL;
    context = NULL;
    transfers = mismatch = releases = 0;
    next_endpoint = next_reply = NULL;
    require_quiet = 0;
}

static void expect_gateway_fields(const char *path, const char *const *query, size_t count,
                                  const char *response, long status)
{
    expect(path, query, count, response, 0);
    want_accept = "Accept: text/html";
    http_status = status;
}

static void expect_gateway(const char *path, const char *response, long status)
{
    static const char *const query[] = {"api_token=sample%20%26%2F%2B"};
    expect_gateway_fields(path, query, 1, response, status);
}

static int url_matches(void)
{
    if (!url || !endpoint)
        return 0;
    size_t path_length = strlen(endpoint);
    if (strncmp(url, endpoint, path_length) || url[path_length] != '?')
        return 0;
    const char *field = url + path_length + 1;
    for (size_t i = 0; i < parameter_count; ++i) {
        size_t len = strlen(parameters[i]);
        if (strncmp(field, parameters[i], len))
            return 0;
        field += len;
        if (i + 1 < parameter_count && *field++ != '&')
            return 0;
    }
    return *field == '\0';
}

CURLcode __wrap_curl_easy_setopt(CURL *handle, CURLoption option, ...)
{
    (void)handle;
    va_list args;
    va_start(args, option);
    switch (option) {
        case CURLOPT_URL:
            url = va_arg(args, const char *);
#ifdef VENDOR_COUNTERS
            if (building && url)
                url_bytes = strlen(url);
            building = 0;
#endif
            break;
        case CURLOPT_POST: method = va_arg(args, long) ? "POST" : "GET"; break;
        case CURLOPT_POSTFIELDS: body = va_arg(args, const char *); break;
        case CURLOPT_MIMEPOST: mismatch = 1; break;
        case CURLOPT_VERBOSE: if (va_arg(args, long) && require_quiet) mismatch = 1; break;
        case CURLOPT_CUSTOMREQUEST: method = va_arg(args, const char *); break;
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

CURLcode __wrap_curl_easy_getinfo(CURL *handle, CURLINFO info, ...)
{
    (void)handle;
    va_list args;
    va_start(args, info);
    switch (info) {
        case CURLINFO_RESPONSE_CODE: *va_arg(args, long *) = http_status; break;
        case CURLINFO_REDIRECT_URL: *va_arg(args, char **) = NULL; break;
        default: va_end(args); return CURLE_UNKNOWN_OPTION;
    }
    va_end(args);
    return CURLE_OK;
}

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
    if (transfers == 2 && next_endpoint) {
        endpoint = next_endpoint;
        reply = next_reply;
        http_status = next_status;
        parameters = next_query;
        want_accept = "Accept: text/html";
    }
    if (!timing && !url_matches())
        mismatch = 1;
    if (!method || strcmp(method, want_method) || (want_body ? !body || strcmp(body, want_body) : body != NULL))
        mismatch = 1;
    const char *header = want_body ? "Content-Type: application/json" : want_accept;
    if (header) {
        if (!headers || !headers->data || strcmp(headers->data, header) || headers->next)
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

static int matched_request(void)
{
    return transfers == 1 && !mismatch && !headers && !owned_headers &&
           releases == (want_accept || want_body != NULL);
}

static int received(enum json_type type)
{
    return matched_request() && getRawResponse() && !strcmp(getRawResponse(), reply) &&
           json_object_is_type(getJSONResponse(), type);
}

#define COUNT(items) (sizeof(items) / sizeof((items)[0]))
struct Trial {
    const char *name;
    const struct VendorQuery *query;
    const char *const *fields;
    size_t count;
};

static int run_trial(const struct Trial *trial)
{
    expect(CATALOG, trial->fields, trial->count, "[]", 0);
#ifdef VENDOR_COUNTERS
    decimal_formats = 0;
    formats = format_bytes = escapes = reallocs = largest_buffer = url_bytes = 0;
    building = 1;
#endif
    int status = get_telematics_vendors(trial->query);
#ifdef VENDOR_COUNTERS
    building = 0;
#endif
    return status;
}

#ifdef VENDOR_COUNTERS
static int check_trial(const struct Trial *trial, int baseline)
{
    if (run_trial(trial) != 0 || !received(json_type_array))
        return 0;
    printf("VENDOR_COUNTERS case=%s url_bytes=%zu format_calls=%zu format_bytes=%zu "
           "escape_calls=%zu realloc_calls=%zu largest_url_buffer=%zu\n",
           trial->name, url_bytes, formats, format_bytes, escapes, reallocs, largest_buffer);
    if (escapes != trial->count || (trial->count <= 2 && reallocs != 0))
        return 0;
    if (baseline)
        return formats == trial->count;
    const struct VendorQuery *q = trial->query;
    size_t present = q ? (q->page != 0) + (q->per_page != 0) : 0;
    return formats <= 2 && formats <= trial->count && decimal_formats <= present;
}

static int retry_after_failure(const struct Trial *trial, size_t escape_at, int format_failure, size_t realloc_at)
{
    fail_escape = escape_at;
    fail_format = format_failure;
    fail_realloc = realloc_at;
    int failed = run_trial(trial) == ERR_CURL && !transfers && !mismatch && !headers && !owned_headers;
    fail_escape = fail_realloc = 0;
    fail_format = 0;
    return failed && run_trial(trial) == 0 && received(json_type_array);
}
#else
static uint64_t monotonic_ns(void)
{
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0)
        abort();
    return (uint64_t)now.tv_sec * UINT64_C(1000000000) + (uint64_t)now.tv_nsec;
}

static int time_trial(const struct Trial *trial, unsigned long iterations)
{
    expect(CATALOG, trial->fields, trial->count, "[]", 0);
    timing = 1;
    uint64_t start = monotonic_ns();
    if (get_telematics_vendors(trial->query) != 0)
        return 0;
    uint64_t first = monotonic_ns() - start;
    start = monotonic_ns();
    for (unsigned long i = 0; i < iterations; ++i) {
        if (get_telematics_vendors(trial->query) != 0)
            return 0;
    }
    uint64_t elapsed = monotonic_ns() - start;
    timing = 0;
    if (mismatch || (unsigned long)transfers != iterations + 1 || run_trial(trial) != 0 || !received(json_type_array))
        return 0;
    printf("VENDOR_TIMING case=%s iterations=%lu first_ns=%" PRIu64 " elapsed_ns=%" PRIu64 "\n",
           trial->name, iterations, first, elapsed);
    return 1;
}
#endif

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "Vendor request check failed at line %d: %s\n", __LINE__, #condition); \
        result = 1; \
        goto done; \
    } \
} while (0)

#ifdef VENDOR_COUNTERS
/* The hosted regression links the current SDK. The separate timing caller
 * also compiles this file against the historical vendor-search ABI. */
static void expect_connection_detail(const char *connection_reply, long code, const char *vendor_reply, long vendor_status)
{
    static const char *const connection_query[] = {"api_token=sample+%26%2F%2B"};
    static const char *const vendor_query[] = {"api_token=sample%20%26%2F%2B"};
    expect(GATEWAY "/fleet%20%2F%3F%26", connection_query, 1, connection_reply, 1);
    http_status = code;
    require_quiet = 1;
    if (vendor_reply) {
        next_endpoint = "https://production-api-telematics.route4me.com/api/vendors/9007199254740993";
        next_query = vendor_query;
        next_reply = vendor_reply;
        next_status = vendor_status;
    }
}

static int check_connection_detail(void)
{
    int result = 0;
    const char *token = "sample &/+";
    const char *id = "fleet /?&";
    const char *connection = "{\"id\":5,\"vendor_id\":9007199254740993,\"password\":\"synthetic-only\"}";
    const char *vendor = "{\"id\":9007199254740993,\"name\":\"demo\",\"credentials\":{}}";
    expect_connection_detail(connection, 200, NULL, 0);
    CHECK(get_gateway_connection(token, id) == 0 && received(json_type_object));
    expect_connection_detail("null", 200, NULL, 0);
    CHECK(get_gateway_connection(token, id) == 0 && received(json_type_null));
    expect_connection_detail(connection, 200, vendor, 200);
    CHECK(get_gateway_connection_vendor(token, id) == 0 && transfers == 2 && releases == 2 &&
          !mismatch && !headers && !owned_headers && !strcmp(getRawResponse(), vendor));
    json_object *field = NULL;
    CHECK(json_object_object_get_ex(getJSONResponse(), "id", &field) &&
          json_object_get_int64(field) == INT64_C(9007199254740993));
    const char *bad_connection[] = {"[]", "{}", "{\"vendor_id\":null}", "{\"vendor_id\":false}",
        "{\"vendor_id\":\"5\"}", "{\"vendor_id\":0}", "{\"vendor_id\":-2}", "{\"vendor_id\":3.5}",
        "{\"vendor_id\":9223372036854775808}", "{} trailing"};
    for (size_t i = 0; i < COUNT(bad_connection); ++i) {
        expect_connection_detail(bad_connection[i], 200, NULL, 0);
        CHECK(get_gateway_connection_vendor(token, id) == ERR_JSON && matched_request() &&
              !getJSONResponse() && !getRawResponse());
    }
    expect_connection_detail("null", 200, NULL, 0);
    CHECK(get_gateway_connection_vendor(token, id) == ERR_API && matched_request() && !getRawResponse());
    expect_connection_detail("synthetic-only", 401, NULL, 0);
    CHECK(get_gateway_connection_vendor(token, id) == ERR_CURL_RESP && matched_request() &&
          !getRawResponse() && !strstr(getErrorMessage(), "synthetic-only"));
    const char *bad_vendor[] = {"null", "[]", "{}", "{\"id\":1}", "{\"id\":\"9007199254740993\"}"};
    for (size_t i = 0; i < COUNT(bad_vendor); ++i) {
        expect_connection_detail(connection, 200, bad_vendor[i], 200);
        CHECK(get_gateway_connection_vendor(token, id) == ERR_JSON && transfers == 2 && !mismatch &&
              releases == 2 && !headers && !owned_headers && !getJSONResponse() && !getRawResponse());
    }
    expect_connection_detail(connection, 200, "synthetic-only", 503);
    CHECK(get_gateway_connection_vendor(token, id) == ERR_CURL_RESP && transfers == 2 && !mismatch &&
          !getRawResponse() && !getJSONResponse() && !strstr(getErrorMessage(), "synthetic-only"));
    expect_connection_detail(connection, 200, vendor, 200);
    CHECK(get_gateway_connection_vendor(token, id) == 0 && !getErrorCode() && transfers == 2 && !mismatch);
    expect(NULL, NULL, 0, NULL, 0);
    CHECK(get_gateway_connection("", id) == ERR_PARAM && !transfers && !getJSONResponse());
    CHECK(get_gateway_connection_vendor(token, "..") == ERR_PARAM && !transfers);
done:
    return result;
}
#endif

int main(int argc, char **argv)
{
    const char *catalog = CATALOG;
    const char *const key_only[] = {"api_key=offline"};
    const char *const lookup[] = {"api_key=offline", "vendor_id=17"};
    const char *const filters[] = {"api_key=offline", "s=Fleet%20%26%20GPS", "feature=real%2Ftime",
        "size=global", "country=GB", "is_integrated=1", "page=1", "per_page=15"};
    const char *const explicit_zero[] = {"api_key=offline", "is_integrated=0"};
    const char *const comparison[] = {"api_key=offline", "vendors=1%2C50%2C52"};
    const char *const connection[] = {"api_token=demo%2F%26%20token", "api_key=offline"};
    const char *const single[] = {"api_key=offline", "api_token=demo%2F%26%20token",
                                  "connection_token=unit%3F%26%20%2F"};
    const char *connections = "https://api.route4me.com/api.v4/telematics/connections.php";
    const char *gateway_vendors = "https://api.route4me.com/api.v4/telematics/vendors.php";
    int yes = 1, no = 0, invalid = 2, result = 0;
    char key[] = "offline";
#ifdef VENDOR_COUNTERS
    init(key, 1);
    CHECK(check_connection_detail() == 0);
    const char registration_url[] = "https://production-api-telematics.route4me.com/api";
    const char *vendor_query[] = {"api_key=offline", "member_id=4294967297", "is_virtual=true"};
    const char registered[] = "{\"id\":4294967297,\"api_token\":\"fixture\",\"extra\":null}";
    expect_gateway_fields(registration_url, vendor_query, COUNT(vendor_query), registered, 201);
    require_quiet = 1;
    CHECK(register_telematics_vendor_account(INT64_C(4294967297), 1) == 0 && received(json_type_object));
    vendor_query[2] = "is_virtual=false";
    expect_gateway_fields(registration_url, vendor_query, COUNT(vendor_query), registered, 200);
    require_quiet = 1;
    CHECK(register_telematics_vendor_account(INT64_C(4294967297), 0) == 0 && received(json_type_object));
    expect_gateway_fields(registration_url, vendor_query, COUNT(vendor_query), "{\"id\":7}", 200);
    require_quiet = 1;
    CHECK(register_telematics_vendor_account(INT64_C(4294967297), 0) == ERR_JSON && matched_request() &&
          !getJSONResponse() && !getRawResponse());
    expect_gateway_fields(registration_url, vendor_query, COUNT(vendor_query), "{\"error\":\"declined\"}", 403);
    require_quiet = 1;
    CHECK(register_telematics_vendor_account(INT64_C(4294967297), 0) == ERR_CURL_RESP && matched_request());
    expect(NULL, NULL, 0, NULL, 0);
    CHECK(register_telematics_vendor_account(0, 1) == ERR_PARAM &&
          register_telematics_vendor_account(9, 2) == ERR_PARAM && !transfers);
    cleanUp();
#endif
    init(key, 0);

    enum { LONG_SIZE = 4096 };
    char long_search[LONG_SIZE + 1], long_field[2 + LONG_SIZE * 3 + 1] = "s=";
    static const char *const encoded[] = {"%20", "%26", "%2F", "%25"};
    for (size_t i = 0; i < LONG_SIZE; ++i) {
        long_search[i] = " &/%"[i % 4];
        memcpy(long_field + 2 + 3 * i, encoded[i % 4], 3);
    }
    long_search[LONG_SIZE] = '\0';

    const struct VendorQuery empty_query = {0}, one_query = {.vendor_id = "17"};
    const struct VendorQuery page = {.page = 1}, per_page = {.per_page = 15};
    const struct VendorQuery both = {.page = 1, .per_page = 15};
    const char *const page_fields[] = {"api_key=offline", "page=1"};
    const char *const per_page_fields[] = {"api_key=offline", "per_page=15"};
    const char *const both_fields[] = {"api_key=offline", "page=1", "per_page=15"};
    const struct VendorQuery two_query = {.vendor_id = "17", .search = "Fleet & GPS"};
    const char *const two_fields[] = {"api_key=offline", "vendor_id=17", "s=Fleet%20%26%20GPS"};
    const struct VendorQuery all_query = {
        .vendor_id = "17", .search = "Fleet & GPS", .feature = "real/time", .size = "global",
        .country = "GB", .vendor_ids = "1,50,52", .is_integrated = &yes, .page = 1, .per_page = 15
    };
    struct VendorQuery long_query = all_query;
    long_query.search = long_search;
    const char *const all_fields[] = {"api_key=offline", "vendor_id=17", "s=Fleet%20%26%20GPS", "feature=real%2Ftime",
        "size=global", "country=GB", "vendors=1%2C50%2C52", "is_integrated=1", "page=1", "per_page=15"};
    const char *long_fields[COUNT(all_fields)];
    memcpy(long_fields, all_fields, sizeof(long_fields));
    long_fields[2] = long_field;
    const struct Trial trials[] = {
        {"zero", NULL, key_only, COUNT(key_only)}, {"empty", &empty_query, key_only, COUNT(key_only)},
        {"singleton", &one_query, lookup, COUNT(lookup)}, {"nine-short", &all_query, all_fields, COUNT(all_fields)},
        {"nine-long", &long_query, long_fields, COUNT(long_fields)},
        {"two-short", &two_query, two_fields, COUNT(two_fields)},
        {"page-only", &page, page_fields, COUNT(page_fields)},
        {"per-page-only", &per_page, per_page_fields, COUNT(per_page_fields)},
        {"both-pages", &both, both_fields, COUNT(both_fields)}
    };

#ifdef VENDOR_COUNTERS
    int baseline = argc == 2 && !strcmp(argv[1], "--baseline");
    CHECK(argc == 1 || baseline);
    for (size_t i = 0; i < COUNT(trials); ++i)
        CHECK(check_trial(&trials[i], baseline));
    const struct Trial *multi = &trials[3];
    CHECK(retry_after_failure(multi, 1, 0, 0));
    CHECK(retry_after_failure(multi, 7, 0, 0));
    CHECK(retry_after_failure(multi, 0, 1, 0));
    if (!baseline)
        CHECK(retry_after_failure(multi, 0, 0, 1));
#else
    if (argc != 1) {
        CHECK(argc == 4 && !strcmp(argv[1], "--timing"));
        char *end;
        errno = 0;
        unsigned long iterations = strtoul(argv[3], &end, 10);
        CHECK(*argv[3] >= '0' && *argv[3] <= '9' && !*end && errno != ERANGE &&
              iterations > 0 && iterations < INT_MAX);
        size_t i = 0;
        while (i < COUNT(trials) && strcmp(trials[i].name, argv[2]))
            ++i;
        CHECK(i < COUNT(trials) && time_trial(&trials[i], iterations));
        goto done;
    }
    for (size_t i = 0; i < COUNT(trials); ++i)
        CHECK(run_trial(&trials[i]) == 0 && received(json_type_array));
#endif

    const char *const empty_field[] = {"api_key=offline", "s="};
    const struct VendorQuery present_empty = {.search = ""};
    expect(catalog, empty_field, COUNT(empty_field), "[]", 0);
    CHECK(get_telematics_vendors(&present_empty) == 0 && received(json_type_array));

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
    const char algorithms_url[] = "https://oa.route4me.com/api/v1/algos/";
    const char catalog_reply[] = "{\"data\":[{\"algo_id\":\"sample\",\"algo_name\":\"Example\","
                                 "\"algo_params\":{\"minimum\":3},\"created_at\":4294967301,\"detection_type\":1}]}";
    expect(algorithms_url, key_only, COUNT(key_only), catalog_reply, 1);
    CHECK(get_oa_algorithms() == 0 && received(json_type_object));
    json_object *algorithms = NULL, *algorithm_params = NULL;
    CHECK(json_object_object_get_ex(getJSONResponse(), "data", &algorithms) && json_object_array_length(algorithms) == 1);
    CHECK(json_object_object_get_ex(json_object_array_get_idx(algorithms, 0), "algo_params", &algorithm_params) &&
          json_object_is_type(algorithm_params, json_type_object));
    expect(algorithms_url, key_only, COUNT(key_only), "{} trailing", 1);
    CHECK(get_oa_algorithms() == ERR_JSON && transfers == 1 && !mismatch && !getJSONResponse());
    expect(algorithms_url, key_only, COUNT(key_only), "{\"data\":[]}", 1);
    CHECK(get_oa_algorithms() == 0 && received(json_type_object));
    expect(connections, connection, COUNT(connection), "[]", 0);
    CHECK(get_telematics_connections("demo/& token") == 0 && received(json_type_array));
    expect(connections, single, COUNT(single), "{\"connection_name\":\"example\"}", 0);
    CHECK(get_telematics_connection("demo/& token", "unit?& /") == 0 && received(json_type_object));
    expect(gateway_vendors, connection, COUNT(connection), "[{\"vendor_id\":17}]", 0);
    CHECK(get_telematics_gateway_vendors("demo/& token") == 0 && received(json_type_array));
    CHECK(json_object_array_length(getJSONResponse()) == 1);

    const char *connections_v5 = "https://wh.route4me.com/modules/api/v5.0/telematics/connections";
    const char *pending = "https://wh.route4me.com/modules/api/v5.0/vehicles/sync/pending";
    const char *const filtered[] = {"api_key=offline", "page=2", "per_page=100", "connection_token=unit%3F%26%20%2F"};
    const char sync_json[] = "{ \"vehicle_alias\":\"A & B\", \"r4m_telematics_gateway_connection_id\":37,"
                             "\"r4m_telematics_gateway_vehicle_id\":40, \"external_telematics_vehicle_ids\":50 }";
    expect(connections_v5, key_only, COUNT(key_only), "[]", 1);
    CHECK(list_telematics_connections_v5(0, 0, NULL) == 0 && received(json_type_array));
    expect(connections_v5, page_fields, COUNT(page_fields), "[]", 1);
    CHECK(list_telematics_connections_v5(1, 0, "") == 0 && received(json_type_array));
    expect(connections_v5, per_page_fields, COUNT(per_page_fields), "[]", 1);
    CHECK(list_telematics_connections_v5(0, 15, NULL) == 0 && received(json_type_array));
    expect(connections_v5, filtered, COUNT(filtered), "[{\"name\":\"A\"}]", 1);
    CHECK(list_telematics_connections_v5(2, 100, "unit?& /") == 0 && received(json_type_array));
    CHECK(json_object_array_length(getJSONResponse()) == 1);
    expect(pending, key_only, COUNT(key_only), "{\"vehicle_id\":\"sample-17\"}", 0);
    want_method = "POST"; want_body = sync_json;
    CHECK(sync_pending_vehicle_v5(sync_json) == 0 && received(json_type_object));
    expect(pending, key_only, COUNT(key_only), "broken", 0);
    want_method = "POST"; want_body = sync_json;
    CHECK(sync_pending_vehicle_v5(sync_json) == ERR_JSON && !mismatch && transfers == 1);
    CHECK(!headers && !owned_headers && releases == 1);
    CHECK(getRawResponse() && !strcmp(getRawResponse(), "broken") && !getJSONResponse());
    expect(connections_v5, key_only, COUNT(key_only), "[]", 1);
    CHECK(list_telematics_connections_v5(0, 0, NULL) == 0 && received(json_type_array));

    const char *const member_query[] = {"member_id=4294967297", "api_key=offline"};
    const char *const write_api[] = {"api_token=gateway%2F%3F%26%20a"};
    const char *const write_both[] = {"api_token=gateway%2F%3F%26%20a", "connection_token=unit%20%2B%26"};
    const char create_json[] = "{\"vendor_id\":17,\"name\":\"A & B\"}";
    const char update_json[] = "{ \"vendor_id\":17, \"name\":\"B\" }";
    expect("https://api.route4me.com/api.v4/telematics/register.php", member_query, COUNT(member_query),
           "{\"id\":4294967297,\"api_token\":\"sample\"}", 0);
    CHECK(register_telematics_member(INT64_C(4294967297)) == 0 && received(json_type_object));
    expect(connections, write_api, COUNT(write_api), "{\"id\":7}", 0);
    want_method = "POST"; want_body = create_json;
    CHECK(create_telematics_connection("gateway/?& a", create_json) == 0 && received(json_type_object));
    expect(connections, write_both, COUNT(write_both), "{\"id\":7,\"name\":\"B\"}", 0);
    want_method = "PUT"; want_body = update_json;
    CHECK(update_telematics_connection("gateway/?& a", "unit +&", update_json) == 0 && received(json_type_object));
    expect(connections, write_both, COUNT(write_both), "{\"id\":7}", 0);
    want_method = "DELETE";
    CHECK(delete_telematics_connection("gateway/?& a", "unit +&") == 0 && received(json_type_object));
    expect(connections, write_api, COUNT(write_api), "broken", 0);
    want_method = "POST"; want_body = create_json;
    CHECK(create_telematics_connection("gateway/?& a", create_json) == ERR_JSON && !mismatch && transfers == 1);
    CHECK(getRawResponse() && !strcmp(getRawResponse(), "broken") && !getJSONResponse());
    CHECK(!headers && !owned_headers && releases == 1);
    const char *api_token = "sample &/+";
    const char *connection_token = "fleet /?&";
    json_object *field = NULL;
    const char *vehicle_id = "unit /#?+";
    expect_gateway(GATEWAY_INFO "/vehicles", "[{\"vehicle_id\":\"example\"}]", 200);
    CHECK(list_gateway_vehicle_info(api_token) == 0 && received(json_type_array));
    CHECK(json_object_array_length(getJSONResponse()) == 1);
    CHECK(json_object_object_get_ex(json_object_array_get_idx(getJSONResponse(), 0), "vehicle_id", &field) &&
          !strcmp(json_object_get_string(field), "example"));
    expect_gateway(GATEWAY_INFO_ITEM, "{\"vehicle_id\":\"example\",\"active\":true}", 200);
    CHECK(get_gateway_vehicle_info(api_token, vehicle_id) == 0 && received(json_type_object));
    CHECK(json_object_object_get_ex(getJSONResponse(), "active", &field) && json_object_get_boolean(field));
    expect_gateway(GATEWAY_INFO_ITEM "/track", "[{\"sample\":1}]", 200);
    CHECK(get_gateway_vehicle_track(api_token, vehicle_id) == 0 && received(json_type_array));
    CHECK(json_object_array_length(getJSONResponse()) == 1);
    CHECK(json_object_object_get_ex(json_object_array_get_idx(getJSONResponse(), 0), "sample", &field) &&
          json_object_get_int(field) == 1);

    expect_gateway(GATEWAY_INFO_ITEM, "{\"error\":true}", 404);
    CHECK(get_gateway_vehicle_info(api_token, vehicle_id) == ERR_CURL_RESP && matched_request() && !getJSONResponse());
    expect_gateway(GATEWAY_INFO "/vehicles", "[] trailing", 200);
    CHECK(list_gateway_vehicle_info(api_token) == ERR_JSON && matched_request() && !getJSONResponse());
    CHECK(getRawResponse() && !strcmp(getRawResponse(), reply));
    expect_gateway(GATEWAY_INFO "/vehicles", "{}", 200);
    CHECK(list_gateway_vehicle_info(api_token) == ERR_JSON && matched_request() && !getJSONResponse());
    expect_gateway(GATEWAY_INFO_ITEM, "[]", 200);
    CHECK(get_gateway_vehicle_info(api_token, vehicle_id) == ERR_JSON && matched_request() && !getJSONResponse());
    expect_gateway(GATEWAY_INFO_ITEM "/track", "{}", 200);
    CHECK(get_gateway_vehicle_track(api_token, vehicle_id) == ERR_JSON && matched_request() && !getJSONResponse());
    expect_gateway(GATEWAY_INFO_ITEM "/track", "[]", 200);
    CHECK(get_gateway_vehicle_track(api_token, vehicle_id) == 0 && received(json_type_array));
    CHECK(getErrorCode() == 0 && json_object_array_length(getJSONResponse()) == 0);

    expect_gateway(GATEWAY, "[{\"id\":3,\"name\":\"Example\"}]", 200);
    CHECK(list_gateway_connections(api_token) == 0 && received(json_type_array));
    CHECK(json_object_array_length(getJSONResponse()) == 1);
    CHECK(json_object_object_get_ex(json_object_array_get_idx(getJSONResponse(), 0), "id", &field));
    CHECK(json_object_get_int(field) == 3);

    expect_gateway(GATEWAY_VEHICLES, "[{\"vehicle_id\":\"example\"}]", 200);
    CHECK(list_gateway_vehicles(api_token, connection_token) == 0 && received(json_type_array));
    CHECK(json_object_array_length(getJSONResponse()) == 1);
    CHECK(json_object_object_get_ex(json_object_array_get_idx(getJSONResponse(), 0), "vehicle_id", &field));
    CHECK(!strcmp(json_object_get_string(field), "example"));

    expect_gateway(GATEWAY_VEHICLES "/locations", "[{\"vehicle_id\":\"example\",\"Latitude\":0.25}]", 200);
    CHECK(get_gateway_vehicle_locations(api_token, connection_token) == 0 && received(json_type_array));
    CHECK(json_object_array_length(getJSONResponse()) == 1);
    CHECK(json_object_object_get_ex(json_object_array_get_idx(getJSONResponse(), 0), "Latitude", &field));
    CHECK(json_object_get_double(field) == 0.25);

    expect_gateway(GATEWAY_VEHICLES "/resync", "{\"status\":\"ok\"}", 200);
    CHECK(resync_gateway_vehicles(api_token, connection_token) == 0 && received(json_type_object));
    CHECK(json_object_object_get_ex(getJSONResponse(), "status", &field));
    CHECK(!strcmp(json_object_get_string(field), "ok"));

    expect_gateway(GATEWAY_VEHICLES "/resync", "{\"status\":\"ok\"}", 403);
    CHECK(resync_gateway_vehicles(api_token, connection_token) == ERR_CURL_RESP && matched_request());
    CHECK(!getJSONResponse());
    expect_gateway(GATEWAY_VEHICLES "/locations", "[] trailing", 200);
    CHECK(get_gateway_vehicle_locations(api_token, connection_token) == ERR_JSON && matched_request());
    CHECK(!getJSONResponse() && getRawResponse() && !strcmp(getRawResponse(), reply));
    expect_gateway(GATEWAY, "[]", 200);
    CHECK(list_gateway_connections(api_token) == 0 && received(json_type_array));
    CHECK(json_object_array_length(getJSONResponse()) == 0);

    const char *const error_page[] = {"api_token=sample%20%26%2F%2B", "limit=25", "page=2"};
    const char *const only_page[] = {"api_token=sample%20%26%2F%2B", "page=3"};
    const char error_result[] = "{\"current_page\":2,\"per_page\":25,\"total\":26,"
        "\"data\":[{\"id\":4294967301,\"connection_id\":9,\"error\":\"Timeout\",\"http_code\":504}]}";
    const char empty_page[] = "{\"current_page\":3,\"data\":[],\"total\":26}";
    expect_gateway_fields(GATEWAY_ERRORS, error_page, COUNT(error_page), error_result, 200);
    CHECK(list_gateway_errors(api_token, 25, 2) == 0 && received(json_type_object));
    CHECK(json_object_object_get_ex(getJSONResponse(), "total", &field) && json_object_get_int(field) == 26);
    CHECK(json_object_object_get_ex(getJSONResponse(), "current_page", &field) && json_object_get_int(field) == 2);
    json_object *errors = NULL;
    CHECK(json_object_object_get_ex(getJSONResponse(), "data", &errors));
    CHECK(json_object_is_type(errors, json_type_array) && json_object_array_length(errors) == 1);
    json_object *entry = json_object_array_get_idx(errors, 0);
    CHECK(json_object_object_get_ex(entry, "id", &field) && json_object_get_int64(field) == INT64_C(4294967301));
    CHECK(json_object_object_get_ex(entry, "http_code", &field) && json_object_get_int(field) == 504);
    CHECK(json_object_object_get_ex(entry, "error", &field) && !strcmp(json_object_get_string(field), "Timeout"));
    expect_gateway_fields(GATEWAY_ERRORS, error_page, 2, "{\"error\":\"denied\"}", 403);
    CHECK(list_gateway_errors(api_token, 25, 0) == ERR_CURL_RESP && matched_request() && !getJSONResponse());
    expect_gateway(GATEWAY_ERRORS, "[] trailing", 200);
    CHECK(list_gateway_errors(api_token, 0, 0) == ERR_JSON && matched_request() && !getJSONResponse());
    expect_gateway_fields(GATEWAY_ERRORS, only_page, COUNT(only_page), empty_page, 200);
    CHECK(list_gateway_errors(api_token, 0, 3) == 0 && received(json_type_object));
    CHECK(json_object_object_get_ex(getJSONResponse(), "data", &errors) && json_object_array_length(errors) == 0);

    expect(catalog, key_only, COUNT(key_only), "{\"vendors\":[]}", 0);
    CHECK(get_telematics_vendors(NULL) == 0 && received(json_type_object));

    expect(NULL, NULL, 0, NULL, 0);
    const char *prior_raw = getRawResponse();
    json_object *prior_json = getJSONResponse();
#ifdef VENDOR_COUNTERS
    building = 1;
    decimal_formats = 0;
#endif
    q = (struct VendorQuery){.page=-1};
    CHECK(get_telematics_vendors(&q) == ERR_PARAM);
    q = (struct VendorQuery){.per_page=-1};
    CHECK(get_telematics_vendors(&q) == ERR_PARAM);
    q = (struct VendorQuery){.is_integrated=&invalid};
    CHECK(get_telematics_vendors(&q) == ERR_PARAM);
    q = (struct VendorQuery){.is_integrated=&invalid, .page=1, .per_page=15};
    CHECK(get_telematics_vendors(&q) == ERR_PARAM);
    CHECK(getRawResponse() == prior_raw && getJSONResponse() == prior_json);
#ifdef VENDOR_COUNTERS
    building = 0;
    CHECK(decimal_formats == 0);
#endif
    CHECK(get_telematics_connections(NULL) == ERR_PARAM && get_telematics_connections("") == ERR_PARAM);
    CHECK(get_telematics_connection(NULL, "unit") == ERR_PARAM && get_telematics_connection("", "unit") == ERR_PARAM);
    CHECK(get_telematics_connection("demo", NULL) == ERR_PARAM && get_telematics_connection("demo", "") == ERR_PARAM);
    CHECK(get_telematics_gateway_vendors(NULL) == ERR_PARAM && get_telematics_gateway_vendors("") == ERR_PARAM);
    CHECK(list_telematics_connections_v5(-1, 10, NULL) == ERR_PARAM);
    CHECK(list_telematics_connections_v5(1, -1, NULL) == ERR_PARAM);
    CHECK(list_telematics_connections_v5(1, 101, NULL) == ERR_PARAM);
    CHECK(sync_pending_vehicle_v5(NULL) == ERR_PARAM && sync_pending_vehicle_v5("") == ERR_PARAM);
    CHECK(register_telematics_member(0) == ERR_PARAM && register_telematics_member(-1) == ERR_PARAM);
    CHECK(create_telematics_connection(NULL, "{}") == ERR_PARAM && create_telematics_connection("api", "") == ERR_PARAM);
    CHECK(update_telematics_connection("api", "", "{}") == ERR_PARAM && update_telematics_connection("api", "connection", NULL) == ERR_PARAM);
    CHECK(delete_telematics_connection("", "connection") == ERR_PARAM && delete_telematics_connection("api", NULL) == ERR_PARAM);
    CHECK(list_gateway_connections(NULL) == ERR_PARAM && list_gateway_connections("") == ERR_PARAM);
    CHECK(list_gateway_vehicle_info(NULL) == ERR_PARAM && list_gateway_vehicle_info("") == ERR_PARAM);
    CHECK(get_gateway_vehicle_info("", vehicle_id) == ERR_PARAM && get_gateway_vehicle_track(NULL, vehicle_id) == ERR_PARAM);
    CHECK(list_gateway_errors(NULL, 0, 0) == ERR_PARAM && list_gateway_errors("", 1, 1) == ERR_PARAM);
    CHECK(list_gateway_errors(api_token, -1, 0) == ERR_PARAM && list_gateway_errors(api_token, 1, -1) == ERR_PARAM);
    CHECK(list_gateway_vehicles(NULL, connection_token) == ERR_PARAM);
    CHECK(get_gateway_vehicle_locations("", connection_token) == ERR_PARAM);
    CHECK(resync_gateway_vehicles(NULL, connection_token) == ERR_PARAM);
    const char *bad_paths[] = {NULL, "", ".", ".."};
    for (size_t i = 0; i < COUNT(bad_paths); ++i) {
        CHECK(list_gateway_vehicles(api_token, bad_paths[i]) == ERR_PARAM);
        CHECK(get_gateway_vehicle_info(api_token, bad_paths[i]) == ERR_PARAM);
        CHECK(get_gateway_vehicle_track(api_token, bad_paths[i]) == ERR_PARAM);
        CHECK(get_gateway_vehicle_locations(api_token, bad_paths[i]) == ERR_PARAM);
        CHECK(resync_gateway_vehicles(api_token, bad_paths[i]) == ERR_PARAM);
    }
#ifdef VENDOR_COUNTERS
    building = 1;
    escapes = 0;
    fail_escape = 2;
    CHECK(update_telematics_connection("api", "connection", "{}") == ERR_CURL);
    building = 0;
    fail_escape = 0;
#endif
    CHECK(getRawResponse() == prior_raw && getJSONResponse() == prior_json);
    CHECK(transfers == 0 && !mismatch);
done:
    cleanUp();
    return result;
}
