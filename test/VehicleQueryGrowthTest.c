#include <curl/curl.h>
#include <curl/mprintf.h>
#include <route4me.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ENDPOINT "https://wh.route4me.com/modules/api/v5.0/vehicles/paginate"
#define BASE_URL ENDPOINT "?api_key=off%26line"
#define OPTIONS "&page=2&per_page=25&show=active&search_query=North%20%26%20East%2F%25"
enum { MAX_SORTS = 257 };
static const char reply[] = "{\"data\":[],\"total\":0}";
static const char *expected_url, *sent_url;
static curl_write_callback write_reply;
static void *write_data;
static int building_url, transfers, mismatch;
static size_t full_formats, formatted_bytes, sdk_reallocs, fail_realloc;

char *__wrap_curl_maprintf(const char *format, ...)
{
    va_list args;
    va_start(args, format);
    char *value = curl_mvaprintf(format, args);
    va_end(args);
    if (building_url && value && !strncmp(value, ENDPOINT "?", sizeof(ENDPOINT))) {
        ++full_formats;
        formatted_bytes += strlen(value);
    }
    return value;
}

void *__real_realloc(void *ptr, size_t size);
void *__wrap_realloc(void *ptr, size_t size)
{
    if (building_url) {
        ++sdk_reallocs;
        if (fail_realloc && sdk_reallocs == fail_realloc)
            return NULL;
    }
    return __real_realloc(ptr, size);
}

CURLcode __wrap_curl_easy_setopt(CURL *handle, CURLoption option, ...)
{
    (void)handle;
    va_list args;
    va_start(args, option);
    switch (option) {
        case CURLOPT_URL:
            sent_url = va_arg(args, const char *);
            building_url = 0;
            break;
        case CURLOPT_WRITEFUNCTION: write_reply = va_arg(args, curl_write_callback); break;
        case CURLOPT_WRITEDATA: write_data = va_arg(args, void *); break;
        case CURLOPT_HTTPHEADER:
            if (va_arg(args, struct curl_slist *)) mismatch = 1;
            break;
        case CURLOPT_POST:
        case CURLOPT_CUSTOMREQUEST:
        case CURLOPT_POSTFIELDS:
        case CURLOPT_MIMEPOST:
            mismatch = 1;
            break;
        default: break;
    }
    va_end(args);
    return CURLE_OK;
}

CURLcode __wrap_curl_easy_perform(CURL *handle)
{
    (void)handle;
    ++transfers;
    if (!expected_url || !sent_url || strcmp(sent_url, expected_url) || !write_reply)
        mismatch = 1;
    if (write_reply && write_reply((char *)reply, 1, sizeof(reply) - 1, write_data) != sizeof(reply) - 1)
        mismatch = 1;
    return CURLE_OK;
}

static void begin(const char *expected, size_t fail_at)
{
    expected_url = expected;
    sent_url = NULL;
    write_reply = NULL;
    write_data = NULL;
    transfers = mismatch = 0;
    full_formats = formatted_bytes = sdk_reallocs = 0;
    fail_realloc = fail_at;
    building_url = 1;
}

static int check_request(const char *label, const struct VehiclePageQuery *query,
                         const char *expected, int compare_only)
{
    begin(expected, 0);
    int result = get_paginated_vehicles(query);
    building_url = 0;
    if (result || mismatch || transfers != 1 || !getRawResponse() || strcmp(getRawResponse(), reply)) {
        fprintf(stderr, "%s: URL, GET method, transfer count or response mismatch\n", label);
        return 0;
    }
    size_t sorts = query ? query->sort_count : 0;
    printf("%s sorts=%zu url_bytes=%zu full_url_formats=%zu formatted_url_bytes=%zu sdk_reallocs=%zu\n",
           label, sorts, strlen(expected), full_formats, formatted_bytes, sdk_reallocs);
    if (!compare_only && sorts >= 32 && full_formats + sdk_reallocs > 16) {
        fprintf(stderr, "%s: URL construction exceeded 16 full formats and growth operations\n", label);
        return 0;
    }
    return 1;
}

static int large_and_small_runs(int compare_only)
{
    static const char *const values[] = {"vehicle alias", "weight/%", "vehicle alias", "region&name?"};
    static const char *const encoded[] = {"vehicle%20alias", "weight%2F%25", "vehicle%20alias", "region%26name%3F"};
    static const size_t sizes[] = {0, 1, 2, 8, 32, 64, MAX_SORTS};
    static char expected[sizeof(BASE_URL OPTIONS) + MAX_SORTS * 100];
    struct VehicleSort sorts[MAX_SORTS];
    for (size_t i = 0; i < MAX_SORTS; ++i) {
        sorts[i].field = values[i % 4];
        sorts[i].direction = i % 2 ? "desc" : "asc";
    }

    struct VehiclePageQuery query = {.page = 2, .per_page = 25, .show = "active",
                                     .search_query = "North & East/%", .sort = sorts};
    for (size_t n = 0; n < sizeof(sizes) / sizeof(sizes[0]); ++n) {
        query.sort_count = sizes[n];
        memcpy(expected, BASE_URL OPTIONS, sizeof(BASE_URL OPTIONS));
        size_t used = sizeof(BASE_URL OPTIONS) - 1;
        for (size_t i = 0; i < query.sort_count; ++i) {
            int len = snprintf(expected + used, sizeof(expected) - used,
                               "&order_by%%5B%zu%%5D%%5B0%%5D=%s&order_by%%5B%zu%%5D%%5B1%%5D=%s",
                               i, encoded[i % 4], i, i % 2 ? "desc" : "asc");
            if (len < 0 || (size_t)len >= sizeof(expected) - used)
                return 0;
            used += (size_t)len;
        }
        if (!check_request("paged", &query, expected, compare_only))
            return 0;
    }

    if (!compare_only && sdk_reallocs) {
        size_t last_growth = sdk_reallocs;
        for (size_t growth = 1; growth <= last_growth; ++growth) {
            begin(NULL, growth);
            int result = get_paginated_vehicles(&query);
            building_url = 0;
            if (result != ERR_CURL || transfers || sdk_reallocs != growth) {
                fprintf(stderr, "URL allocation failure %zu: expected ERR_CURL before transfer\n", growth);
                return 0;
            }
        }
        if (!check_request("retry", &query, expected, compare_only))
            return 0;
    }
    sorts[MAX_SORTS - 1].direction = "invalid";
    begin(NULL, 0);
    int result = get_paginated_vehicles(&query);
    building_url = 0;
    return result == ERR_PARAM && !transfers;
}

int main(int argc, char **argv)
{
    int compare_only = argc == 2 && !strcmp(argv[1], "--baseline");
    if (argc != 1 && !compare_only)
        return EXIT_FAILURE;
    char key[] = "off&line";
    struct VehiclePageQuery zero = {0};
    struct VehiclePageQuery empty = {.show = "", .search_query = ""};
    init(key, 0);
    int ok = check_request("null", NULL, BASE_URL, compare_only) &&
             check_request("zero", &zero, BASE_URL, compare_only) &&
             check_request("empty", &empty, BASE_URL "&show=&search_query=", compare_only) &&
             large_and_small_runs(compare_only);
    cleanUp();
    return ok ? EXIT_SUCCESS : EXIT_FAILURE;
}
