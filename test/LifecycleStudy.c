#define _POSIX_C_SOURCE 200809L
#include <curl/curl.h>
#include <route4me.h>
#include <errno.h>
#include <inttypes.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

struct Times { uint64_t wall, cpu; };
static struct Times setup, init_time, first_request, first_consume, other_requests, other_consume, cleanup_time;
static const char *mode, *work;
static size_t requests, cycle;
static bool redirect;
static char key[] = "offline";
static char first_head[4096], first_middle[4096], first_tail[4096], final[2][65];
static char redirect_url[] = "https://offline.invalid/final";
static const char *url, *method, *body;
static curl_write_callback writer;
static void *writer_data;
static int leg;

static uint64_t ns(clockid_t id)
{
    struct timespec t;
    if (clock_gettime(id, &t))
        abort();
    return (uint64_t)t.tv_sec * UINT64_C(1000000000) + (uint64_t)t.tv_nsec;
}

static struct Times now(void)
{
    struct Times t;
    t.wall = ns(CLOCK_MONOTONIC);
    t.cpu = ns(CLOCK_PROCESS_CPUTIME_ID);
    return t;
}

static void accumulate(struct Times *total, struct Times start)
{
    struct Times end = now();
    total->wall += end.wall - start.wall;
    total->cpu += end.cpu - start.cpu;
}

#ifdef LIFECYCLE_COUNTERS
/* Only direct allocator calls from the statically linked SDK are wrapped.
 * Metadata allocation and shared dependency allocations are outside this ledger. */
static bool in_sdk;
static struct Allocation { void *ptr; size_t bytes; struct Allocation *next; } *allocations;
static struct {
    size_t mallocs, callocs, reallocs, frees, requested, live, peak;
    size_t global_init, easy_init, easy_cleanup, global_cleanup;
} counts;

void *__real_malloc(size_t);
void *__real_calloc(size_t, size_t);
void *__real_realloc(void *, size_t);
void __real_free(void *);
CURLcode __real_curl_global_init(long);
CURL *__real_curl_easy_init(void);
void __real_curl_easy_cleanup(CURL *);
void __real_curl_global_cleanup(void);

static struct Allocation **lookup(void *ptr)
{
    struct Allocation **link = &allocations;
    while (*link && (*link)->ptr != ptr)
        link = &(*link)->next;
    return link;
}

static void record(struct Allocation *old, void *ptr, size_t size)
{
    if (!ptr)
        return;
    if (old) {
        counts.live -= old->bytes;
    } else {
        old = __real_malloc(sizeof(*old));
        if (!old)
            abort();
        old->next = allocations;
        allocations = old;
    }
    old->ptr = ptr;
    old->bytes = size;
    counts.live += size;
    if (counts.live > counts.peak)
        counts.peak = counts.live;
}

void *__wrap_malloc(size_t size)
{
    void *p = __real_malloc(size);
    if (in_sdk) {
        ++counts.mallocs;
        counts.requested += size;
        record(NULL, p, size);
    }
    return p;
}

void *__wrap_calloc(size_t n, size_t size)
{
    void *p = __real_calloc(n, size);
    if (in_sdk) {
        ++counts.callocs;
        if (n && size > SIZE_MAX / n)
            abort();
        counts.requested += n * size;
        record(NULL, p, n * size);
    }
    return p;
}

void *__wrap_realloc(void *ptr, size_t size)
{
    if (!in_sdk)
        return __real_realloc(ptr, size);
    if (!size)
        abort();
    ++counts.reallocs;
    counts.requested += size;
    struct Allocation *old = ptr ? *lookup(ptr) : NULL;
    void *p = __real_realloc(ptr, size);
    record(old, p, size);
    return p;
}

void __wrap_free(void *ptr)
{
    if (in_sdk) {
        ++counts.frees;
        struct Allocation **link = lookup(ptr);
        if (*link) {
            struct Allocation *old = *link;
            counts.live -= old->bytes;
            *link = old->next;
            __real_free(old);
        }
    }
    __real_free(ptr);
}

CURLcode __wrap_curl_global_init(long flags)
{
    if (in_sdk) ++counts.global_init;
    return __real_curl_global_init(flags);
}
CURL *__wrap_curl_easy_init(void)
{
    if (in_sdk) ++counts.easy_init;
    return __real_curl_easy_init();
}
void __wrap_curl_easy_cleanup(CURL *handle)
{
    if (in_sdk) ++counts.easy_cleanup;
    __real_curl_easy_cleanup(handle);
}
void __wrap_curl_global_cleanup(void)
{
    if (in_sdk) ++counts.global_cleanup;
    __real_curl_global_cleanup();
}
#define SDK_ACTIVE(value) (in_sdk = (value))
#elif defined(LIFECYCLE_CURL_TIMES)
static struct Times curl_global_start, curl_easy_start, curl_easy_end, curl_global_end;
CURLcode __real_curl_global_init(long);
CURL *__real_curl_easy_init(void);
void __real_curl_easy_cleanup(CURL *);
void __real_curl_global_cleanup(void);

CURLcode __wrap_curl_global_init(long flags)
{
    struct Times start = now();
    CURLcode rc = __real_curl_global_init(flags);
    accumulate(&curl_global_start, start);
    return rc;
}

CURL *__wrap_curl_easy_init(void)
{
    struct Times start = now();
    CURL *handle = __real_curl_easy_init();
    accumulate(&curl_easy_start, start);
    return handle;
}

void __wrap_curl_easy_cleanup(CURL *handle)
{
    struct Times start = now();
    __real_curl_easy_cleanup(handle);
    accumulate(&curl_easy_end, start);
}

void __wrap_curl_global_cleanup(void)
{
    struct Times start = now();
    __real_curl_global_cleanup();
    accumulate(&curl_global_end, start);
}
#define SDK_ACTIVE(value) ((void)0)
#else
#define SDK_ACTIVE(value) ((void)0)
#endif

static void make_fixture(void)
{
    for (size_t i = 0; i < 2; ++i) {
        int prefix = snprintf(final[i], sizeof(final[i]), "{\"tag\":%zu,\"pad\":\"", i);
        if (prefix < 0 || prefix > 62)
            abort();
        memset(final[i] + prefix, 'x', 62 - (size_t)prefix);
        memcpy(final[i] + 62, "\"}", 3);
    }
    if (redirect) {
        const char prefix[] = "{\"tag\":9,\"pad\":\"";
        memset(first_head, 'y', sizeof(first_head));
        memcpy(first_head, prefix, sizeof(prefix) - 1);
        memset(first_middle, 'y', sizeof(first_middle));
        memset(first_tail, 'y', sizeof(first_tail));
        memcpy(first_tail + sizeof(first_tail) - 2, "\"}", 2);
    }
}

CURLcode __wrap_curl_easy_setopt(CURL *handle, CURLoption option, ...)
{
    (void)handle;
    va_list args;
    va_start(args, option);
    switch (option) {
        case CURLOPT_URL: url = va_arg(args, const char *); break;
        case CURLOPT_CUSTOMREQUEST: method = va_arg(args, const char *); break;
        case CURLOPT_POSTFIELDS: body = va_arg(args, const char *); break;
        case CURLOPT_WRITEFUNCTION: writer = va_arg(args, curl_write_callback); break;
        case CURLOPT_WRITEDATA: writer_data = va_arg(args, void *); break;
        default: break;
    }
    va_end(args);
    return CURLE_OK;
}

CURLcode __wrap_curl_easy_getinfo(CURL *handle, CURLINFO info, ...)
{
    (void)handle;
    va_list args;
    va_start(args, info);
    if (info == CURLINFO_RESPONSE_CODE)
        *va_arg(args, long *) = redirect && leg == 1 ? 303L : 200L;
    else if (info == CURLINFO_REDIRECT_URL)
        *va_arg(args, char **) = redirect && leg == 1 ? redirect_url : NULL;
    va_end(args);
    return CURLE_OK;
}

static void supply(char *data, size_t size)
{
    if (writer(data, 1, size, writer_data) != size)
        abort();
}

CURLcode __wrap_curl_easy_perform(CURL *handle)
{
    (void)handle;
    ++leg;
    if (!writer || !writer_data || !url)
        abort();
    if (!redirect) {
        if (leg != 1 || method || body || strcmp(url, "https://telematics.route4me.com/api/vendors.php?api_key=offline"))
            abort();
    } else if (leg == 1) {
        if (!method || strcmp(method, "PUT") || !body || strcmp(body, "{}") ||
            strcmp(url, "https://api.route4me.com/api.v4/address.php?route_destination_id=17&route_id=offline-id&api_key=offline"))
            abort();
        supply(first_head, sizeof(first_head));
        for (unsigned i = 0; i < 254; ++i)
            supply(first_middle, sizeof(first_middle));
        supply(first_tail, sizeof(first_tail));
        return CURLE_OK;
    } else if (leg != 2 || method || strcmp(url, redirect_url)) {
        abort();
    }
    supply(final[cycle % 2], 64);
    return CURLE_OK;
}

static bool correct_tag(json_object *object, size_t index)
{
    json_object *tag = NULL;
    return object && json_object_object_get_ex(object, "tag", &tag) &&
           json_object_is_type(tag, json_type_int) && json_object_get_int(tag) == (int)(index % 2);
}

static void initialize(void)
{
    struct Times start = now();
    SDK_ACTIVE(true);
    init(key, 0);
    SDK_ACTIVE(false);
    accumulate(&init_time, start);
}

static void request(void)
{
    leg = 0;
    url = method = body = NULL;
    writer = NULL;
    writer_data = NULL;
    struct Times start = now();
    SDK_ACTIVE(true);
    int rc = redirect ? update_route_destination_address("offline-id", 17, "{}") : get_telematics_vendors(NULL);
    SDK_ACTIVE(false);
    accumulate(cycle == 0 ? &first_request : &other_requests, start);
    if (rc || leg != (redirect ? 2 : 1))
        abort();
}

static json_object *consume(json_object *previous)
{
    struct Times start = now();
    const char *raw = getRawResponse();
    json_object *json = getJSONResponse();
    struct response_data current = getCurrentResponse();
    if (!raw || strcmp(raw, final[cycle % 2]) || current.m_raw_resp != raw || current.m_json_resp != json ||
        getErrorCode() != 0 || !correct_tag(json, cycle))
        abort();
    if (previous && !correct_tag(previous, cycle - 1))
        abort();
    json_object *retained = json_object_get(json);
    json_object_put(previous);
    accumulate(cycle == 0 ? &first_consume : &other_consume, start);
    return retained;
}

static void cleanup(json_object *retained)
{
    struct Times start = now();
    SDK_ACTIVE(true);
    cleanUp();
    SDK_ACTIVE(false);
    accumulate(&cleanup_time, start);
    struct response_data current = getCurrentResponse();
    if (getRawResponse() || getJSONResponse() || getErrorCode() || getErrorMessage() ||
        current.m_raw_resp || current.m_json_resp || current.m_err_code || current.m_err_msg || !correct_tag(retained, cycle))
        abort();
    json_object_put(retained);
#ifdef LIFECYCLE_COUNTERS
    if (allocations || counts.live)
        abort();
#endif
}

static void emit(struct Times entry)
{
    struct Times before_output = now();
    printf("LIFECYCLE mode=%s work=%s n=%zu entry_mono_ns=%" PRIu64 " entry_cpu_ns=%" PRIu64
           " before_output_mono_ns=%" PRIu64 " before_output_cpu_ns=%" PRIu64, mode, work, requests,
           entry.wall, entry.cpu, before_output.wall, before_output.cpu);
    const struct { const char *label; struct Times total; } stages[] = {
        {"setup", setup}, {"init", init_time}, {"first_request", first_request}, {"first_consume", first_consume},
        {"remaining_request", other_requests}, {"remaining_consume", other_consume}, {"cleanup", cleanup_time},
#ifdef LIFECYCLE_CURL_TIMES
        {"curl_global_init", curl_global_start}, {"curl_easy_init", curl_easy_start},
        {"curl_easy_cleanup", curl_easy_end}, {"curl_global_cleanup", curl_global_end},
#endif
    };
    for (size_t i = 0; i < sizeof(stages)/sizeof(stages[0]); ++i)
        printf(" %s_wall_ns=%" PRIu64 " %s_cpu_ns=%" PRIu64, stages[i].label, stages[i].total.wall,
               stages[i].label, stages[i].total.cpu);
#ifdef LIFECYCLE_COUNTERS
    printf(" malloc_calls=%zu calloc_calls=%zu realloc_calls=%zu free_calls=%zu requested_bytes=%zu "
           "peak_live=%zu live_after_cleanup=%zu global_init=%zu easy_init=%zu easy_cleanup=%zu global_cleanup=%zu",
           counts.mallocs, counts.callocs, counts.reallocs, counts.frees, counts.requested, counts.peak,
           counts.live, counts.global_init, counts.easy_init, counts.easy_cleanup, counts.global_cleanup);
#endif
    putchar('\n');
}

int main(int argc, char **argv)
{
    struct Times entry = now();
    if (argc == 2 && !strcmp(argv[1], "--load")) {
        mode = "load";
        work = "none";
        emit(entry);
        return EXIT_SUCCESS;
    }
    if (argc < 3 || (strcmp(argv[2], "small") && strcmp(argv[2], "redirect")))
        return EXIT_FAILURE;
    work = argv[2];
    redirect = !strcmp(work, "redirect");
    bool reuse = false;
    if (argc == 3 && !strcmp(argv[1], "--once")) {
        mode = "once";
        requests = 1;
    } else if (argc == 4 && (!strcmp(argv[1], "--reuse") || !strcmp(argv[1], "--cycles"))) {
        char *end;
        errno = 0;
        uintmax_t count = strtoumax(argv[3], &end, 10);
        if (*argv[3] < '0' || *argv[3] > '9' || *end || errno == ERANGE || count == 0 || count >= SIZE_MAX)
            return EXIT_FAILURE;
        requests = (size_t)count;
        reuse = !strcmp(argv[1], "--reuse");
        mode = reuse ? "reuse" : "cycles";
    } else {
        return EXIT_FAILURE;
    }

    struct Times start = now();
    make_fixture();
    accumulate(&setup, start);
    json_object *retained = NULL;
    for (cycle = 0; cycle < requests; ++cycle) {
        if (!reuse || cycle == 0)
            initialize();
        request();
        retained = consume(retained);
        if (!reuse || cycle + 1 == requests) {
            cleanup(retained);
            retained = NULL;
        }
    }
#ifdef LIFECYCLE_COUNTERS
    size_t lifecycles = reuse ? 1 : requests;
    if (counts.global_init != lifecycles || counts.easy_init != lifecycles ||
        counts.easy_cleanup != lifecycles || counts.global_cleanup != lifecycles)
        abort();
#endif
    emit(entry);
    return EXIT_SUCCESS;
}
