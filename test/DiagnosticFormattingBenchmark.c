#define _POSIX_C_SOURCE 200809L
#include <curl/curl.h>
#include <route4me.h>
#include <inttypes.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static const char success[] = "{\"route_id\":\"r7\"}";
static const char invalid_json[] = "{} trailing";
static const char body_error[] = "Optimization deletion requires a request body";
static const char point_error[] = "Route notes require a location point";
static const char data_error[] = "Route note data must be a JSON object";
static const char parse_error[] = "json parse error(s)\n";
static const char empty_error[] = "empty http response";
static struct MapPoint point;
static const char *reply;
static size_t reply_length;
static curl_write_callback writer;
static void *receiver;

#ifdef COUNT_DIAG
static unsigned tracking, refuse, transfers, verbose_options;
static int requested_verbose;
static size_t allocs, alloc_bytes, scans, copies, bounded_copies;
void *__real_realloc(void *, size_t);
size_t __real_strlen(const char *);
char *__real_strcpy(char *, const char *);
void *__real_memcpy(void *, const void *, size_t);
void *__wrap_realloc(void *p, size_t n)
{
    if (tracking) {
        ++allocs;
        alloc_bytes += n;
        if (refuse) return NULL;
    }
    return __real_realloc(p, n);
}
size_t __wrap_strlen(const char *s)
{
    if (tracking) ++scans;
    return __real_strlen(s);
}
char *__wrap_strcpy(char *to, const char *from)
{
    if (tracking) ++copies;
    return __real_strcpy(to, from);
}
void *__wrap_memcpy(void *to, const void *from, size_t n)
{
    if (tracking) ++bounded_copies;
    return __real_memcpy(to, from, n);
}
#endif

CURLcode __real_curl_easy_setopt(CURL *, CURLoption, ...);
CURLcode __wrap_curl_easy_setopt(CURL *handle, CURLoption option, ...)
{
    va_list args;
    va_start(args, option);
    CURLcode result;
    switch (option) {
        case CURLOPT_URL:
        case CURLOPT_USERAGENT:
            result = __real_curl_easy_setopt(handle, option, va_arg(args, const char *));
            break;
        case CURLOPT_WRITEFUNCTION:
            writer = va_arg(args, curl_write_callback);
            result = __real_curl_easy_setopt(handle, option, writer);
            break;
        case CURLOPT_WRITEDATA:
            receiver = va_arg(args, void *);
            result = __real_curl_easy_setopt(handle, option, receiver);
            break;
        case CURLOPT_VERBOSE: {
            long value = va_arg(args, long);
#ifdef COUNT_DIAG
            if (value != 1L) abort();
            ++verbose_options;
#endif
            result = __real_curl_easy_setopt(handle, option, value);
            break;
        }
        default: abort();
    }
    va_end(args);
    return result;
}
CURLcode __wrap_curl_easy_perform(CURL *handle)
{
    (void)handle;
#ifdef COUNT_DIAG
    ++transfers;
#endif
    if (!writer || (reply_length && writer((char *)reply, 1, reply_length, receiver) != reply_length))
        abort();
    return CURLE_OK;
}

enum workload { VALID, REMOVE_NULL, REMOVE_EMPTY, NOTE_PRECEDENCE, NOTE_DATA, MALFORMED, EMPTY, MIXED };
static const char *const names[] = {"valid", "remove-null", "remove-empty", "note-precedence",
                                     "note-data", "malformed", "empty", "mixed"};
static int run_call(enum workload kind, unsigned seq)
{
    if (kind == MIXED)
        kind = seq % 100 == 99 ? REMOVE_NULL : VALID;
    switch (kind) {
        case REMOVE_NULL: return remove_optimization(NULL) != ERR_PARAM;
        case REMOVE_EMPTY: return remove_optimization("") != ERR_PARAM;
        case NOTE_PRECEDENCE:
            return add_route_notes("r7", "9", "sample", "web", NULL, "[") != ERR_PARAM;
        case NOTE_DATA:
            return add_route_notes("r7", "9", "sample", "web", &point, "[]") != ERR_PARAM;
        case MALFORMED:
            reply = invalid_json;
            reply_length = sizeof(invalid_json)-1;
            return get_route_tracking_history("r7") != ERR_JSON;
        case EMPTY:
            reply = "";
            reply_length = 0;
            return get_route_tracking_history("r7") != ERR_CURL_EMPTY;
        case VALID:
            reply = success;
            reply_length = sizeof(success)-1;
            return get_route_tracking_history("r7") != 0;
        default: abort();
    }
}

#ifdef COUNT_DIAG
static int diagnostic(enum workload kind, const char *message, unsigned expected_transfers, int error)
{
    transfers = verbose_options = 0;
    allocs = alloc_bytes = scans = copies = bounded_copies = 0;
    tracking = 1;
    int failed = run_call(kind, 0);
    tracking = 0;
    if (failed || transfers != expected_transfers || verbose_options != expected_transfers * requested_verbose)
        return 1;
    const char *actual = getErrorMessage();
    if (getErrorCode() != error || (message ? !actual || memcmp(actual, message, strlen(message)+1) : actual != NULL))
        return 1;
    if (expected_transfers == 0 && (allocs != 1 || alloc_bytes != strlen(body_error)+1) &&
        (kind == REMOVE_NULL || kind == REMOVE_EMPTY))
        return 1;
    printf("DIAG case=%s verbose=%d refused=%u return_error=%d transfers=%u verbose_options=%u"
           " reallocs=%zu requested_bytes=%zu strlen_calls=%zu strcpy_calls=%zu memcpy_calls=%zu\n",
           names[kind], requested_verbose, refuse, error, transfers, verbose_options,
           allocs, alloc_bytes, scans, copies, bounded_copies);
    return 0;
}

static int check_state(void)
{
    /* Public strict successes preserve existing error diagnostics on this SDK. */
    if (diagnostic(VALID, NULL, 1, 0) || !getRawResponse() || strcmp(getRawResponse(), success))
        return 1;
    refuse = 1;
    if (diagnostic(REMOVE_NULL, NULL, 0, ERR_PARAM)) return 1;
    refuse = 0;
    if (diagnostic(REMOVE_EMPTY, body_error, 0, ERR_PARAM)) return 1;
    refuse = 1;
    if (diagnostic(REMOVE_NULL, NULL, 0, ERR_PARAM)) return 1;
    refuse = 0;
    if (diagnostic(REMOVE_NULL, body_error, 0, ERR_PARAM) ||
        diagnostic(NOTE_PRECEDENCE, point_error, 0, ERR_PARAM) ||
        diagnostic(NOTE_DATA, data_error, 0, ERR_PARAM) ||
        !getRawResponse() || strcmp(getRawResponse(), success) || !getJSONResponse() ||
        diagnostic(MALFORMED, parse_error, 1, ERR_JSON) || getJSONResponse() ||
        !getRawResponse() || strcmp(getRawResponse(), invalid_json) ||
        diagnostic(EMPTY, empty_error, 1, ERR_CURL_EMPTY) ||
        diagnostic(VALID, empty_error, 1, ERR_CURL_EMPTY) || !getJSONResponse() ||
        !getRawResponse() || strcmp(getRawResponse(), success)) return 1;
    return 0;
}
#else
static int64_t now(clockid_t clock)
{
    struct timespec ts;
    if (clock_gettime(clock, &ts)) abort();
    return (int64_t)ts.tv_sec*INT64_C(1000000000)+ts.tv_nsec;
}
static int time_calls(enum workload kind, int verbose)
{
    unsigned count = kind == REMOVE_NULL || kind == REMOVE_EMPTY || kind == NOTE_PRECEDENCE ? 1000000 : 30000;
    int64_t wall = now(CLOCK_MONOTONIC), cpu = now(CLOCK_PROCESS_CPUTIME_ID);
    if (run_call(kind, 0)) return 1;
    int64_t first_cpu = now(CLOCK_PROCESS_CPUTIME_ID)-cpu, first_wall = now(CLOCK_MONOTONIC)-wall;
    for (unsigned i=0; i<100; ++i)
        if (run_call(kind,i)) return 1;
    wall = now(CLOCK_MONOTONIC);
    cpu = now(CLOCK_PROCESS_CPUTIME_ID);
    for (unsigned i=0; i<count; ++i)
        if (run_call(kind,i)) return 1;
    cpu = now(CLOCK_PROCESS_CPUTIME_ID)-cpu;
    wall = now(CLOCK_MONOTONIC)-wall;
    printf("TIME case=%s verbose=%d calls=%u first_cpu_ns=%" PRId64 " first_wall_ns=%" PRId64
           " cpu_ns=%.3f wall_ns=%.3f\n", names[kind], verbose,count,first_cpu,first_wall,
           (double)cpu/count,(double)wall/count);
    return 0;
}
#endif

int main(int argc, char **argv)
{
    if (argc != 3) return 1;
    int verbose = !strcmp(argv[2],"1");
    char key[] = "offline";
    init(key, verbose);
    int result = 1;
#ifdef COUNT_DIAG
    requested_verbose = verbose;
    if (!strcmp(argv[1],"count")) result = check_state();
#else
    for (size_t i=0; i<sizeof(names)/sizeof(names[0]); ++i)
        if (!strcmp(argv[1],names[i])) { result = time_calls((enum workload)i, verbose); break; }
#endif
    cleanUp();
    return result || getErrorCode() || getErrorMessage() || getRawResponse() || getJSONResponse();
}
