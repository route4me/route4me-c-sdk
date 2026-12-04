#define _POSIX_C_SOURCE 200809L
#include <curl/curl.h>
#include <route4me.h>
#include <inttypes.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static curl_write_callback writer;
static void *writer_data;
static const char *reply;
static int delayed;
static const char *const pages[] = {
    "{\"data\":[{\"vehicle_id\":\"a\"},{\"vehicle_id\":\"b\"}]}",
    "{\"data\":[{\"vehicle_id\":\"b\"},{\"vehicle_id\":\"c\"}]}",
    "{\"data\":[]}"
};
#ifdef COUNT_INFO
static const char *expected_url, *sent_url;
static unsigned transfers, status_reads;
#endif

CURLcode __real_curl_easy_setopt(CURL *, CURLoption, ...);

CURLcode __wrap_curl_easy_setopt(CURL *handle, CURLoption option, ...)
{
    CURLcode result;
    va_list args;
    va_start(args, option);
    switch (option) {
        case CURLOPT_URL: {
            const char *url = va_arg(args, const char *);
#ifdef COUNT_INFO
            sent_url = url;
#endif
            result = __real_curl_easy_setopt(handle, option, url);
            break;
        }
        case CURLOPT_USERAGENT:
            result = __real_curl_easy_setopt(handle, option, va_arg(args, const char *));
            break;
        case CURLOPT_WRITEFUNCTION:
            writer = va_arg(args, curl_write_callback);
            result = __real_curl_easy_setopt(handle, option, writer);
            break;
        case CURLOPT_WRITEDATA:
            writer_data = va_arg(args, void *);
            result = __real_curl_easy_setopt(handle, option, writer_data);
            break;
        default:
            fprintf(stderr, "Unexpected GET option %d\n", (int)option);
            abort();
    }
    va_end(args);
    return result;
}

CURLcode __wrap_curl_easy_perform(CURL *handle)
{
    (void)handle;
#ifdef COUNT_INFO
    if (!sent_url || !expected_url || strcmp(sent_url, expected_url))
        abort();
    ++transfers;
#endif
    if (delayed) {
        struct timespec duration = {0, 1000000};
        while (nanosleep(&duration, &duration) == -1) { }
    }
    size_t size = strlen(reply);
    return writer && writer((char *)reply, 1, size, writer_data) == size ? CURLE_OK : CURLE_WRITE_ERROR;
}

static int request(unsigned page)
{
    if (!page) {
        reply = "{\"route_id\":\"r7\",\"tracking_history\":[]}";
        return get_route_tracking_history("r7");
    }
    struct VehiclePageQuery query = {.page = (int)page, .per_page = 2};
    reply = pages[page - 1];
    return get_paginated_vehicles(&query);
}

#ifdef COUNT_INFO
CURLcode __real_curl_easy_getinfo(CURL *, CURLINFO, ...);

CURLcode __wrap_curl_easy_getinfo(CURL *handle, CURLINFO info, ...)
{
    if (info != CURLINFO_RESPONSE_CODE)
        abort();
    ++status_reads;
    va_list args;
    va_start(args, info);
    long *value = va_arg(args, long *);
    va_end(args);
    CURLcode result = __real_curl_easy_getinfo(handle, info, value);
    if (result != CURLE_OK)
        abort();
    return result;
}

static int count_requests(unsigned expected_reads)
{
    expected_url = "https://api.route4me.com/api.v4/route.php?device_tracking_history=1&route_id=r7&api_key=offline";
    if (request(0) || transfers != 1 || status_reads != expected_reads)
        return 1;
    const char expected_ids[] = "abbc";
    unsigned seen = 0;
    for (unsigned page = 1; page <= 3; ++page) {
        char url[144];
        snprintf(url, sizeof(url), "https://wh.route4me.com/modules/api/v5.0/vehicles/paginate"
                 "?api_key=offline&page=%u&per_page=2", page);
        expected_url = url;
        if (request(page) || transfers != page + 1 || status_reads != transfers * expected_reads)
            return 1;
        json_object *rows = NULL;
        if (!json_object_object_get_ex(getJSONResponse(), "data", &rows) || !json_object_is_type(rows, json_type_array))
            return 1;
        size_t count = json_object_array_length(rows);
        if (count == 0)
            break;
        for (size_t i = 0; i < count; ++i) {
            json_object *id = NULL;
            if (seen >= sizeof(expected_ids) - 1 ||
                !json_object_object_get_ex(json_object_array_get_idx(rows, i), "vehicle_id", &id) ||
                !json_object_is_type(id, json_type_string) ||
                json_object_get_string_len(id) != 1 || json_object_get_string(id)[0] != expected_ids[seen++])
                return 1;
        }
    }
    printf("COUNT transfers=%u real_status_reads=%u vehicle_pages=%u returned_rows=%u\n",
           transfers, status_reads, transfers - 1, seen);
    return transfers != 4 || seen != 4;
}
#else
static int64_t now(clockid_t clock)
{
    struct timespec t;
    if (clock_gettime(clock, &t))
        abort();
    return (int64_t)t.tv_sec * INT64_C(1000000000) + t.tv_nsec;
}

static int time_requests(const char *mode)
{
    int paging = strcmp(mode, "pages") == 0;
    delayed = strcmp(mode, "delay") == 0;
    if (!paging && !delayed && strcmp(mode, "plain"))
        return 1;
    unsigned count = delayed ? 30 : paging ? 30000 : 40000;
    int64_t wall = now(CLOCK_MONOTONIC), cpu = now(CLOCK_PROCESS_CPUTIME_ID);
    if (request(paging ? 1 : 0))
        return 1;
    int64_t first_cpu = now(CLOCK_PROCESS_CPUTIME_ID) - cpu, first_wall = now(CLOCK_MONOTONIC) - wall;
    for (unsigned i = 0; i < 12; ++i)
        if (request(paging ? i % 3 + 1 : 0))
            return 1;
    wall = now(CLOCK_MONOTONIC);
    cpu = now(CLOCK_PROCESS_CPUTIME_ID);
    for (unsigned i = 0; i < count; ++i)
        if (request(paging ? i % 3 + 1 : 0))
            return 1;
    cpu = now(CLOCK_PROCESS_CPUTIME_ID) - cpu;
    wall = now(CLOCK_MONOTONIC) - wall;
    printf("TIME mode=%s calls=%u first_cpu_ns=%" PRId64 " first_wall_ns=%" PRId64
           " cpu_ns=%" PRId64 " wall_ns=%" PRId64 "\n", mode, count, first_cpu, first_wall, cpu/count, wall/count);
    return 0;
}
#endif

int main(int argc, char **argv)
{
    if (argc != 3)
        return 1;
    char key[] = "offline";
    init(key, 0);
#ifdef COUNT_INFO
    int result = strcmp(argv[1], "count") || count_requests((unsigned)strtoul(argv[2], NULL, 10));
#else
    int result = strcmp(argv[1], "time") || time_requests(argv[2]);
#endif
    cleanUp();
    return result;
}
