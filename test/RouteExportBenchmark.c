#define _POSIX_C_SOURCE 200809L
#include <curl/curl.h>
#include <route4me.h>
#include <inttypes.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "Route export benchmark failed at line %d: %s\n", __LINE__, #expr); exit(1); \
} } while (0)
#define ARRAY_COUNT(arr) (sizeof(arr) / sizeof((arr)[0]))
#define KIB 1024u
#define MIB (1024u * KIB)

#ifdef SDK_BENCHMARK_ALLOCATIONS
void benchmark_reset_counts(void);
void benchmark_print_counts(const char *name);
size_t benchmark_live_bytes(void);
void benchmark_fail_next_realloc(void);
#endif

enum fragments { SINGLE, REGULAR, UNEVEN };
struct workload {
    const char *name;
    size_t columns, bytes;
    enum fragments fragments;
    size_t iterations;
};

static const unsigned char csv[] = "route_id,route_name\r\n1,North\r\n2,South\r\n";
#define CSV_SIZE (sizeof(csv) - 1)
static const struct workload workloads[] = {
    {"form-0",   0, CSV_SIZE, SINGLE, 256},
    {"form-1",   1, CSV_SIZE, SINGLE, 256},
    {"form-16", 16, CSV_SIZE, SINGLE, 128},
    {"form-256", 256, CSV_SIZE, SINGLE, 32},
    {"empty", 16, 0, SINGLE, 128},
    {"64k-single", 16, 64 * KIB, SINGLE, 32},
    {"64k-regular", 16, 64 * KIB, REGULAR, 32},
    {"64k-uneven", 16, 64 * KIB, UNEVEN, 32},
    {"1m-single", 16, MIB, SINGLE, 6},
    {"1m-regular", 16, MIB, REGULAR, 6},
    {"1m-uneven", 16, MIB, UNEVEN, 6}
};
static const struct workload before_small = {"before-small", 16, MIB, REGULAR, 1};
static const struct workload after_large = {"small-after-1m", 16, CSV_SIZE, SINGLE, 6};
static unsigned char binary[MIB];
static const char *columns[256];
static const char *const names[] = {"route_id", "route_name", "route_id", "stop name", "zone+/&%", "order_no"};
static const char *const encoded[] = {"route_id", "route_name", "route_id", "stop+name", "zone%2B%2F%26%25", "order_no"};

static const struct workload *current;
static const unsigned char *payload;
static struct RouteExportOptions options;
static char expected_form[8192];
static const char route[] = "route /+";
static char key[] = "offline &";
static long http_status = 200;
static int check_form, timing;
static size_t callbacks, transfers;
static volatile uint32_t consumed;

static struct {
    const char *url, *form, *custom;
    struct curl_slist *headers;
    curl_mime *mime;
    long post;
    curl_write_callback write;
    void *data;
} wire;

struct times { uint64_t whole, setup, capture, consume; };
static uint64_t started, entered, captured;

static uint64_t now_ns(void)
{
    struct timespec ts;
    CHECK(clock_gettime(CLOCK_MONOTONIC, &ts) == 0);
    return (uint64_t)ts.tv_sec * UINT64_C(1000000000) + (uint64_t)ts.tv_nsec;
}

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
#define SET(member, type) do { wire.member = va_arg(args, type); \
    result = __real_curl_easy_setopt(handle, option, wire.member); } while (0)
    switch (option) {
        case CURLOPT_URL: SET(url, const char *); break;
        case CURLOPT_POST: SET(post, long); break;
        case CURLOPT_POSTFIELDS: SET(form, const char *); break;
        case CURLOPT_CUSTOMREQUEST: SET(custom, const char *); break;
        case CURLOPT_HTTPHEADER: SET(headers, struct curl_slist *); break;
        case CURLOPT_MIMEPOST: SET(mime, curl_mime *); break;
        case CURLOPT_WRITEFUNCTION: SET(write, curl_write_callback); break;
        case CURLOPT_WRITEDATA: SET(data, void *); break;
        case CURLOPT_USERAGENT:
            result = __real_curl_easy_setopt(handle, option, va_arg(args, const char *));
            break;
        default: fprintf(stderr, "Unexpected export option %d\n", (int)option); exit(1);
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
    *va_arg(args, long *) = http_status;
    va_end(args);
    return CURLE_OK;
}

#ifdef SDK_BENCHMARK_ALLOCATIONS
static int fail_callback;
#endif

CURLcode __wrap_curl_easy_perform(CURL *handle)
{
    (void)handle;
    if (timing)
        entered = now_ns();
    ++transfers;
    if (check_form) {
        CHECK(wire.post && !wire.custom && !wire.headers && !wire.mime);
        CHECK(wire.write && wire.data && wire.form && !strcmp(wire.form, expected_form));
        CHECK(wire.url && !strcmp(wire.url, "https://wh.route4me.com/modules/api/v5.0/"
                                  "route-export/route%20%2F%2B/export?api_key=offline%20%26"));
    }

    const size_t pieces[] = {1, 67, 4093, 129, 8191};
    for (size_t offset = 0; offset < current->bytes; ) {
        size_t remaining = current->bytes - offset;
        size_t n = remaining;
        if (current->fragments == REGULAR)
            n = 4096;
        else if (current->fragments == UNEVEN)
            n = pieces[callbacks % ARRAY_COUNT(pieces)];
        if (n > remaining)
            n = remaining;
#ifdef SDK_BENCHMARK_ALLOCATIONS
        if (fail_callback && callbacks == 1)
            benchmark_fail_next_realloc();
#endif
        ++callbacks;
        if (wire.write((char *)payload + offset, 1, n, wire.data) != n)
            return CURLE_WRITE_ERROR;
        offset += n;
    }
    if (timing)
        captured = now_ns();
    return CURLE_OK;
}

static void prepare(const struct workload *w)
{
    current = w;
    payload = w->bytes <= CSV_SIZE ? csv : binary;
    options = (struct RouteExportOptions){.columns = columns, .column_count = w->columns};
    strcpy(expected_form, "all_custom_fields=True&format=csv");
    size_t used = strlen(expected_form);
    for (size_t i = 0; i < w->columns; ++i) {
        int n = snprintf(expected_form + used, sizeof(expected_form) - used, "&columns=%s",
                         encoded[i % ARRAY_COUNT(encoded)]);
        CHECK(n > 0 && (size_t)n < sizeof(expected_form) - used);
        used += (size_t)n;
    }
}

/* Reading a bounded prefix through the public borrowed response is caller work. */
static void consume_prefix(const unsigned char *bytes, size_t length)
{
    size_t n = length < 4096 ? length : 4096;
    uint32_t hash = UINT32_C(2166136261);
    for (size_t i = 0; i < n; ++i)
        hash = (hash ^ bytes[i]) * UINT32_C(16777619);
    consumed = hash;
}

static void run_export(struct times *total)
{
    size_t length = SIZE_MAX;
    transfers = callbacks = 0;
    timing = total != NULL;
    check_form = !timing;
    const struct RouteExportOptions *params = current->columns ? &options : NULL;
    if (timing)
        started = now_ns();
    int result = export_route_v5(route, params, &length);
    uint64_t returned = timing ? now_ns() : 0;
    CHECK(result == 0 && transfers == 1 && length == current->bytes);
    const unsigned char *raw = (const unsigned char *)getRawResponse();
    CHECK(raw && !getJSONResponse() && !getErrorCode());
    if (timing) {
        uint64_t start_read = now_ns();
        consume_prefix(raw, length);
        total->consume += now_ns() - start_read;
        total->whole += returned - started;
        total->setup += entered - started;
        total->capture += captured - entered;
    }
    /* Full comparison is deliberately outside both export and consumption timing. */
    CHECK(!memcmp(raw, payload, length));
    CHECK(length || !*raw);
    if (current->fragments == SINGLE)
        CHECK(callbacks == (length != 0));
    else if (current->fragments == REGULAR)
        CHECK(callbacks == (length + 4095) / 4096);
    else
        CHECK(callbacks > 1);
}

static void workload(const struct workload *w, int measure)
{
    struct times total = {0};
    prepare(w);
    run_export(NULL);
    size_t n = measure ? w->iterations : 1;
    for (size_t i = 0; i < n; ++i) {
        if (w == &after_large) {
            prepare(&before_small);
            run_export(NULL);
            prepare(w);
        }
        run_export(measure ? &total : NULL);
    }
    if (measure) {
        CHECK(total.whole >= n && total.setup >= n && total.capture >= n && total.consume >= n);
        printf("name=%s count=%zu whole_ns=%" PRIu64 " setup_ns=%" PRIu64
               " capture_ns=%" PRIu64 " consume_ns=%" PRIu64 " response_bytes=%zu\n",
               w->name, n, total.whole / n, total.setup / n, total.capture / n, total.consume / n, w->bytes);
    } else {
        printf("check=%s columns=%zu form_bytes=%zu response_bytes=%zu callbacks=%zu\n",
               w->name, w->columns, strlen(expected_form), w->bytes, callbacks);
    }
}

static void check_recovery(void)
{
    size_t length = SIZE_MAX;
    prepare(&before_small);
    check_form = 1;
    timing = 0;
    http_status = 503;
    callbacks = transfers = 0;
    CHECK(export_route_v5(route, &options, &length) == ERR_CURL_RESP && !length && transfers == 1);
    http_status = 200;
    run_export(NULL);
#ifdef SDK_BENCHMARK_ALLOCATIONS
    benchmark_fail_next_realloc();
    length = SIZE_MAX;
    transfers = 0;
    CHECK(export_route_v5(route, &options, &length) == ERR_CURL && !length && !transfers);
    run_export(NULL);
    callbacks = transfers = 0;
    fail_callback = 1;
    length = SIZE_MAX;
    CHECK(export_route_v5(route, &options, &length) == ERR_CURL_RESP && !length && transfers == 1 && callbacks == 2);
    fail_callback = 0;
    run_export(NULL);
#endif
}

/* Start each timing workload with the same allocator and libcurl state.
 * The large-then-small case still runs both requests in the same session. */
static void time_workload(const struct workload *w)
{
    pid_t pid = fork();
    CHECK(pid >= 0);
    if (pid == 0) {
        init(key, 0);
        workload(w, 1);
        cleanUp();
        CHECK(fflush(stdout) == 0);
        _exit(0);
    }
    int status;
    CHECK(waitpid(pid, &status, 0) == pid && WIFEXITED(status) && WEXITSTATUS(status) == 0);
}

int main(int argc, char **argv)
{
    CHECK(argc == 2 && (!strcmp(argv[1], "--check") || !strcmp(argv[1], "--time")));
    int measure = !strcmp(argv[1], "--time");
#ifdef SDK_BENCHMARK_ALLOCATIONS
    CHECK(!measure);
#endif
    for (size_t i = 0; i < sizeof(binary); ++i)
        binary[i] = i % 4 ? (unsigned char)(1 + i % 255) : 0;
    for (size_t i = 0; i < ARRAY_COUNT(columns); ++i)
        columns[i] = names[i % ARRAY_COUNT(names)];
    if (measure) {
        for (size_t i = 0; i < ARRAY_COUNT(workloads); ++i)
            time_workload(&workloads[i]);
        time_workload(&after_large);
        return 0;
    }
    init(key, 0);
    for (size_t i = 0; i < ARRAY_COUNT(workloads); ++i)
        workload(&workloads[i], 0);
    workload(&after_large, 0);
    check_recovery();
    cleanUp();
#ifdef SDK_BENCHMARK_ALLOCATIONS
    for (size_t i = 0; i < ARRAY_COUNT(workloads); ++i) {
        benchmark_reset_counts();
        init(key, 0);
        prepare(&workloads[i]);
        run_export(NULL);
        cleanUp();
        benchmark_print_counts(workloads[i].name);
    }
    benchmark_reset_counts();
    init(key, 0);
    prepare(&before_small);
    run_export(NULL);
    size_t retained_large = benchmark_live_bytes();
    prepare(&after_large);
    run_export(NULL);
    size_t retained_small = benchmark_live_bytes();
    cleanUp();
    printf("export-large-small retained_large=%zu retained_small=%zu after_cleanup=%zu\n",
           retained_large, retained_small, benchmark_live_bytes());
    benchmark_print_counts("export-large-small");
#endif
    return 0;
}

