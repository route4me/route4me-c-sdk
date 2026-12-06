#define _POSIX_C_SOURCE 200809L
#include <curl/curl.h>
#include <route4me.h>
#include <inttypes.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define LARGE_BATCH 4096
#define MAX_ITEMS (LARGE_BATCH + 1)
#define COUNT(a) (sizeof(a) / sizeof((a)[0]))
#define BASE "https://wh.route4me.com/modules/api/v5.0"
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "%s: route data check at %d: %s\n", \
    current ? current->name : "setup", __LINE__, #x); exit(1); } } while (0)

enum operation { BULK, LIST, SEQUENCE };
enum fault { VALID, NULL_ID, MALFORMED, WRONG_OUTER, FIRST, MIDDLE, LAST, BAD_INPUT };
struct workload {
    const char *name;
    enum operation operation;
    size_t items;
    enum fault fault;
};
static const struct workload workloads[] = {
    {"bulk-0", BULK, 0, VALID}, {"bulk-1", BULK, 1, VALID}, {"bulk-16", BULK, 16, VALID},
    {"bulk-256", BULK, 256, VALID}, {"bulk-4096", BULK, LARGE_BATCH, VALID}, {"bulk-4097", BULK, MAX_ITEMS, VALID},
    {"bulk-null-id", BULK, 16, NULL_ID},
    {"list-0", LIST, 0, VALID}, {"list-1", LIST, 1, VALID}, {"list-4096", LIST, LARGE_BATCH, VALID},
    {"sequence-0", SEQUENCE, 0, VALID}, {"sequence-1", SEQUENCE, 1, VALID},
    {"sequence-4096", SEQUENCE, LARGE_BATCH, VALID}, {"sequence-bad-first", SEQUENCE, LARGE_BATCH, FIRST},
    {"sequence-bad-middle", SEQUENCE, LARGE_BATCH, MIDDLE}, {"sequence-bad-last", SEQUENCE, LARGE_BATCH, LAST},
    {"list-malformed", LIST, 1, MALFORMED}, {"list-wrong-outer", LIST, 1, WRONG_OUTER},
    {"sequence-bad-input", SEQUENCE, 0, BAD_INPUT}
};

static const struct workload *current;
static char request[MAX_ITEMS * 32 + 128], reply[MAX_ITEMS * 48 + 128];
static char original_request[sizeof(request)];
static const char *ids[MAX_ITEMS], *original_ids[MAX_ITEMS];
static char distinct[MAX_ITEMS][16];
static char key[] = "offline";
static const char *endpoint;
static size_t reply_size, transfers;
static int checking, expected_error;
static long http_code = 200;
static json_object *expected_json;

static uint64_t cpu_ns(void)
{
    struct timespec ts;
    CHECK(clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &ts) == 0);
    return (uint64_t)ts.tv_sec * UINT64_C(1000000000) + (uint64_t)ts.tv_nsec;
}

#ifdef SDK_BENCHMARK_ALLOCATIONS
void benchmark_reset_counts(void);
void benchmark_print_counts(const char *);
size_t benchmark_live_bytes(void);
void benchmark_fail_next_realloc(void);

static int tracking, fail_string;
static struct {
    size_t strings, adds, serializations, request_parses, reply_parses, input_visits, reply_visits, map_values;
    uint64_t start, transfer_start, serialize_ns, request_parse_ns, reply_parse_ns, reply_parsed;
} metrics;

json_object *__real_json_object_new_string(const char *);
json_object *__wrap_json_object_new_string(const char *value)
{
    if (tracking) {
        ++metrics.strings;
        if (fail_string && metrics.strings == 8)
            return NULL;
    }
    return __real_json_object_new_string(value);
}

int __real_json_object_array_add(json_object *, json_object *);
int __wrap_json_object_array_add(json_object *array, json_object *item)
{
    if (tracking)
        ++metrics.adds;
    return __real_json_object_array_add(array, item);
}

json_object *__real_json_object_array_get_idx(const json_object *, size_t);
json_object *__wrap_json_object_array_get_idx(const json_object *array, size_t i)
{
    if (tracking) {
        if (transfers) ++metrics.reply_visits;
        else ++metrics.input_visits;
    }
    return __real_json_object_array_get_idx(array, i);
}

int __real_json_object_is_type(const json_object *, enum json_type);
int __wrap_json_object_is_type(const json_object *value, enum json_type type)
{
    if (tracking && transfers && current->operation == BULK && type == json_type_string)
        ++metrics.map_values;
    return __real_json_object_is_type(value, type);
}

const char *__real_json_object_to_json_string_ext(json_object *, int);
const char *__wrap_json_object_to_json_string_ext(json_object *object, int flags)
{
    if (!tracking)
        return __real_json_object_to_json_string_ext(object, flags);
    uint64_t start = cpu_ns();
    const char *encoded = __real_json_object_to_json_string_ext(object, flags);
    metrics.serialize_ns += cpu_ns() - start;
    ++metrics.serializations;
    return encoded;
}

json_object *__real_json_tokener_parse_ex(struct json_tokener *, const char *, int);
json_object *__wrap_json_tokener_parse_ex(struct json_tokener *tokener, const char *text, int length)
{
    if (!tracking)
        return __real_json_tokener_parse_ex(tokener, text, length);
    uint64_t start = cpu_ns();
    json_object *value = __real_json_tokener_parse_ex(tokener, text, length);
    uint64_t end = cpu_ns();
    if (transfers) {
        ++metrics.reply_parses;
        metrics.reply_parse_ns += end - start;
        metrics.reply_parsed = end;
    } else {
        ++metrics.request_parses;
        metrics.request_parse_ns += end - start;
    }
    return value;
}
#endif

static struct {
    const char *url, *body;
    struct curl_slist *headers;
    curl_write_callback write;
    void *data;
    long post;
} wire;
void __real_curl_easy_reset(CURL *);
void __wrap_curl_easy_reset(CURL *handle)
{
    __real_curl_easy_reset(handle);
    memset(&wire, 0, sizeof(wire));
}

CURLcode __real_curl_easy_setopt(CURL *, CURLoption, ...);
CURLcode __wrap_curl_easy_setopt(CURL *handle, CURLoption option, ...)
{
    va_list args;
    va_start(args, option);
    CURLcode result;
#define SET(field, type) do { wire.field = va_arg(args, type); \
    result = __real_curl_easy_setopt(handle, option, wire.field); } while (0)
    switch (option) {
        case CURLOPT_URL: SET(url, const char *); break;
        case CURLOPT_POST: SET(post, long); break;
        case CURLOPT_POSTFIELDS: SET(body, const char *); break;
        case CURLOPT_HTTPHEADER: SET(headers, struct curl_slist *); break;
        case CURLOPT_WRITEFUNCTION: SET(write, curl_write_callback); break;
        case CURLOPT_WRITEDATA: SET(data, void *); break;
        case CURLOPT_USERAGENT:
            result = __real_curl_easy_setopt(handle, option, va_arg(args, const char *));
            break;
        default: fprintf(stderr, "Unexpected route data option %d\n", (int)option); exit(1);
    }
#undef SET
    va_end(args);
    return result;
}

CURLcode __wrap_curl_easy_getinfo(CURL *handle, CURLINFO info, ...)
{
    (void)handle;
    CHECK(info == CURLINFO_RESPONSE_CODE);
    va_list args;
    va_start(args, info);
    *va_arg(args, long *) = http_code;
    va_end(args);
    return CURLE_OK;
}

CURLcode __wrap_curl_easy_perform(CURL *handle)
{
    (void)handle;
#ifdef SDK_BENCHMARK_ALLOCATIONS
    if (tracking)
        metrics.transfer_start = cpu_ns();
#endif
    ++transfers;
    if (checking) {
        CHECK(wire.url && !strcmp(wire.url, endpoint) && wire.post && wire.body && !strcmp(wire.body, original_request));
        const struct curl_slist *h = wire.headers;
        CHECK(h && !strcmp(h->data, "Authorization: Bearer offline"));
        h = h->next;
        CHECK(h && !strcmp(h->data, "Content-Type: application/json"));
        h = h->next;
        CHECK(h && !strcmp(h->data, "Accept: application/json") && !h->next);
        CHECK(wire.write && wire.data);
    }
    return wire.write(reply, 1, reply_size, wire.data) == reply_size ? CURLE_OK : CURLE_WRITE_ERROR;
}

static void append(char *buffer, size_t capacity, size_t *used, const char *format, ...)
{
    va_list args;
    va_start(args, format);
    int n = vsnprintf(buffer + *used, capacity - *used, format, args);
    va_end(args);
    CHECK(n >= 0 && (size_t)n < capacity - *used);
    *used += (size_t)n;
}

/* Build expected wire bytes without the SDK serializer. Keep the bulk reply
 * fixed so the effect of changing the number of requested IDs is observable. */
static void prepare(const struct workload *w)
{
    current = w;
    expected_error = 0;
    size_t used = 0;
    if (w->operation == BULK) {
        endpoint = BASE "/routes/custom-data/bulk";
        append(request, sizeof(request), &used, "{\"route_ids\":[");
        for (size_t i = 0; i < w->items; ++i) {
            const char *escaped;
            switch (i % 5) {
                case 0: case 2: ids[i] = escaped = "repeat"; break;
                case 1: ids[i] = "quote\"\\&\t"; escaped = "quote\\\"\\\\&\\t"; break;
                case 3: ids[i] = escaped = ""; break;
                default:
                    snprintf(distinct[i], sizeof(distinct[i]), "id-%zu", i);
                    ids[i] = escaped = distinct[i];
                    break;
            }
            append(request, sizeof(request), &used, "%s\"%s\"", i ? "," : "", escaped);
        }
        append(request, sizeof(request), &used, "]}");
        strcpy(reply, "{\"data\":{\"repeat\":{\"zone\":\"north\"}},\"meta\":{\"unknown\":true}}");
        if (w->fault == NULL_ID) ids[w->items / 2] = NULL;
        if (!w->items || w->fault == NULL_ID) expected_error = ERR_PARAM;
        memcpy(original_ids, ids, w->items * sizeof(ids[0]));
    } else {
        int list = w->operation == LIST;
        endpoint = list ? BASE "/route-destinations/list" : BASE "/route-destinations/sequence";
        strcpy(request, list ? "{ \"filters\":{\"route_ids\":[\"r\",\"r\"]},\"page\":1,\"extra\":true }\n" :
                               "{ \"coordinates\":[{\"lat\":0,\"lng\":2.5},{\"lat\":-1,\"lng\":0}],\"extra\":true }\n");
        append(reply, sizeof(reply), &used, "{\"meta\":{\"unknown\":true},\"%s\":[", list ? "items" : "optimized_sequence");
        for (size_t i = 0; i < w->items; ++i) {
            if (i) append(reply, sizeof(reply), &used, ",");
            if ((w->fault == FIRST && i == 0) || (w->fault == MIDDLE && i == w->items / 2) ||
                (w->fault == LAST && i + 1 == w->items))
                append(reply, sizeof(reply), &used, "\"bad\"");
            else
                append(reply, sizeof(reply), &used, list ? "{\"id\":%zu,\"extra\":\"value\"}" : "%zu", i);
        }
        append(reply, sizeof(reply), &used, "]}");
        if (w->fault == MALFORMED) strcpy(reply, "{\"items\":[");
        if (w->fault == WRONG_OUTER) strcpy(reply, "[]");
        if (w->fault == BAD_INPUT) {
            strcpy(request, "{\"coordinates\":[{\"lat\":0,\"lng\":\"bad\"}]}");
            expected_error = ERR_PARAM;
        } else if (w->fault != VALID) {
            expected_error = ERR_JSON;
        }
    }
    strcpy(original_request, request);
    reply_size = strlen(reply);
    expected_json = expected_error ? NULL : json_tokener_parse(reply);
    CHECK(expected_error || expected_json);
}

static int call(void)
{
    transfers = 0;
    switch (current->operation) {
        case BULK: return get_bulk_route_custom_data_v5(ids, current->items);
        case LIST: return list_route_destinations_v5(request);
        case SEQUENCE: return get_route_destination_sequence_v5(request);
    }
    abort();
}

static void verify(int status)
{
    CHECK(status == expected_error && transfers == (expected_error != ERR_PARAM));
    CHECK(!strcmp(request, original_request));
    if (current->operation == BULK) {
        CHECK(!memcmp(ids, original_ids, current->items * sizeof(ids[0])));
        for (size_t i = 4; i < current->items; i += 5) {
            char expected_id[16];
            snprintf(expected_id, sizeof(expected_id), "id-%zu", i);
            CHECK(!strcmp(distinct[i], expected_id));
        }
    }
    if (transfers) {
        CHECK(getRawResponse() && !strcmp(getRawResponse(), reply));
        if (status == 0)
            CHECK(!getErrorCode() && getJSONResponse() && json_object_equal(getJSONResponse(), expected_json));
        else
            CHECK(getErrorCode() == status && !getJSONResponse());
    }
}

#ifdef SDK_BENCHMARK_ALLOCATIONS
static void tracked_call(void)
{
    /* Build fixtures before this boundary. SDK allocation wrappers do not
     * measure storage allocated internally by dynamically linked json-c/cURL. */
    benchmark_reset_counts();
    init(key, 0);
    memset(&metrics, 0, sizeof(metrics));
    tracking = 1;
    checking = 0;
    metrics.start = cpu_ns();
    int result = call();
    uint64_t end = cpu_ns();
    tracking = 0;
    verify(result);
    if (metrics.reply_visits) {
        size_t expected = current->items;
        if (current->fault == FIRST) expected = 1;
        if (current->fault == MIDDLE) expected = current->items / 2 + 1;
        CHECK(metrics.reply_visits == expected);
    }
    printf("tracked=%s items=%zu strings=%zu array_adds=%zu serializations=%zu input_parses=%zu reply_parses=%zu "
           "input_visits=%zu reply_visits=%zu bulk_field_visits=%zu pretransfer_ns=%" PRIu64 " serialize_ns=%" PRIu64
           " input_parse_ns=%" PRIu64 " reply_parse_ns=%" PRIu64 " postparse_ns=%" PRIu64 " retained=%zu\n",
           current->name, current->items, metrics.strings, metrics.adds, metrics.serializations,
           metrics.request_parses, metrics.reply_parses, metrics.input_visits, metrics.reply_visits, metrics.map_values,
           (metrics.transfer_start ? metrics.transfer_start : end) - metrics.start, metrics.serialize_ns,
           metrics.request_parse_ns, metrics.reply_parse_ns,
           metrics.reply_parsed ? end - metrics.reply_parsed : 0, benchmark_live_bytes());
    cleanUp();
    benchmark_print_counts(current->name);
}
#endif

static void run_workload(const struct workload *w, int time_calls)
{
    prepare(w);
    init(key, 0);
    checking = 1;
    verify(call());
    if (time_calls) {
        checking = 0;
        size_t iterations = w->items >= LARGE_BATCH ? 8 : (w->items >= 256 ? 32 : 128);
        uint64_t elapsed = 0;
        for (size_t i = 0; i < iterations; ++i) {
            uint64_t start = cpu_ns();
            int result = call();
            elapsed += cpu_ns() - start;
            CHECK(result == expected_error);
        }
        verify(expected_error);
        printf("name=%s count=%zu items=%zu whole_ns=%" PRIu64 "\n", w->name, iterations, w->items, elapsed / iterations);
    } else {
        printf("check=%s items=%zu input_bytes=%zu reply_bytes=%zu result=%d\n",
               w->name, w->items, strlen(request), reply_size, expected_error);
    }
    cleanUp();
#ifdef SDK_BENCHMARK_ALLOCATIONS
    tracked_call();
#endif
    json_object_put(expected_json);
    expected_json = NULL;
}

static void check_recovery(void)
{
    const struct workload small = {"bulk-recovery", BULK, 16, VALID};
    const struct workload bad = {"sequence-recovery", SEQUENCE, 16, MIDDLE};
    prepare(&bad);
#ifdef SDK_BENCHMARK_ALLOCATIONS
    benchmark_reset_counts();
#endif
    init(key, 0);
    checking = 1;
    verify(call());
    prepare(&small);
    verify(call());
    http_code = 503;
    CHECK(call() == ERR_CURL_RESP && transfers == 1 && !getJSONResponse());
    http_code = 200;
    verify(call());
#ifdef SDK_BENCHMARK_ALLOCATIONS
    memset(&metrics, 0, sizeof(metrics));
    fail_string = tracking = 1;
    CHECK(call() == ERR_CURL && transfers == 0 && metrics.strings == 8);
    fail_string = tracking = 0;
    verify(call());
    benchmark_fail_next_realloc();
    CHECK(call() == ERR_CURL_RESP && transfers == 1 && !getJSONResponse());
    verify(call());
#endif
    cleanUp();
#ifdef SDK_BENCHMARK_ALLOCATIONS
    benchmark_print_counts("error-recovery");
#endif
    json_object_put(expected_json);
    expected_json = NULL;
}

int main(int argc, char **argv)
{
    CHECK(argc == 2 && (!strcmp(argv[1], "--check") || !strcmp(argv[1], "--time")));
    int measure = !strcmp(argv[1], "--time");
#ifdef SDK_BENCHMARK_ALLOCATIONS
    CHECK(!measure);
    puts("Allocation totals count direct static SDK calls; shared json-c and cURL internals are excluded.");
#endif
    for (size_t i = 0; i < COUNT(workloads); ++i)
        run_workload(&workloads[i], measure);
    if (!measure)
        check_recovery();
    return 0;
}

