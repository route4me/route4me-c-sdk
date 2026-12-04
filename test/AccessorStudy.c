#define _POSIX_C_SOURCE 200809L
#include <route4me.h>
#include <curl/curl.h>
#include <inttypes.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define REQUIRE(expr) do { if (!(expr)) { fprintf(stderr, "%d: %s\n", __LINE__, #expr); exit(1); } } while (0)

#ifdef ACCESS_COUNTERS
void access_reset(void);
void access_payload_copy(size_t bytes);
int access_report(const char *, const char *, size_t);
#endif

static const char *wire;
static size_t wire_bytes, transfers;
static int legacy;
static const char *mode;
static curl_write_callback writer;
static void *writer_arg;
static volatile uintptr_t sink;
static struct response_data cached;

CURLcode __wrap_curl_easy_setopt(CURL *handle, CURLoption opt, ...)
{
    (void)handle;
    va_list ap;
    va_start(ap, opt);
    if (opt == CURLOPT_WRITEFUNCTION) writer = va_arg(ap, curl_write_callback);
    if (opt == CURLOPT_WRITEDATA) writer_arg = va_arg(ap, void *);
    va_end(ap);
    return CURLE_OK;
}

CURLcode __wrap_curl_easy_perform(CURL *handle)
{
    (void)handle;
    ++transfers;
    if (wire_bytes) {
        REQUIRE(writer && writer((char *)wire, 1, wire_bytes, writer_arg) == wire_bytes);
#ifdef ACCESS_COUNTERS
        access_payload_copy(wire_bytes);
#endif
    }
    return CURLE_OK;
}

static void set_wire(const char *bytes)
{
    wire = bytes;
    wire_bytes = strlen(bytes);
}

static int call(void)
{
    return legacy ? get_route_path_points("offline-route", "Points") : get_route_schedules();
}

static uintptr_t consume(struct response_data r)
{
    return (uintptr_t)r.m_raw_resp + 3 * (uintptr_t)r.m_json_resp +
           5 * (uintptr_t)r.m_err_msg + (unsigned)r.m_err_code;
}

static uint64_t walk(json_object *array, size_t n)
{
    uint64_t sum = 0;
    for (size_t i = 0; i < n; ++i) {
        json_object *item = json_object_array_get_idx(array, i), *id, *pos;
        REQUIRE(json_object_object_get_ex(item, "id", &id));
        REQUIRE(json_object_object_get_ex(item, "pos", &pos));
        int a = json_object_get_int(id), b = json_object_get_int(pos);
        REQUIRE(a == (int)(i / 2) && b == (int)i);
        sum += (uint64_t)a + (uint64_t)b + 1;
    }
    return sum;
}

static void check_view(void)
{
    struct response_data r = getCurrentResponse();
    REQUIRE(r.m_raw_resp == getRawResponse() && r.m_json_resp == getJSONResponse());
    REQUIRE(r.m_err_msg == getErrorMessage() && r.m_err_code == getErrorCode());
}

static char *make_array(size_t n)
{
    size_t capacity = 32 * (n + 1) + 8;
    char *out = malloc(capacity);
    REQUIRE(out);
    size_t used = 0;
    out[used++] = ' ';
    out[used++] = '[';
    for (size_t i = 0; i < n; ++i) {
        int k = snprintf(out + used, capacity - used, "%s{\"id\":%zu,\"pos\":%zu}",
                         i ? "," : "", i / 2, i);
        REQUIRE(k > 0 && (size_t)k < capacity - used);
        used += (size_t)k;
    }
    out[used++] = ']';
    out[used] = 0;
    return out;
}

static uint64_t ns(clockid_t clk)
{
    struct timespec t;
    REQUIRE(clock_gettime(clk, &t) == 0);
    return (uint64_t)t.tv_sec * 1000000000 + (uint64_t)t.tv_nsec;
}

enum op { PUBLISH, RAW, JSON, ERROR_CODE, MESSAGE, STRUCT, ALL, CACHED, WALK_GET, WALK_CACHED };
static const char *names[] = {"publish","raw","json","error","message","struct","getters","cached","walk-get","walk-cached"};

/* The matching compiler barrier holds the cached control to one load per iteration. */
static uintptr_t step(enum op op, size_t n)
{
    __asm__ __volatile__("" ::: "memory");
    switch (op) {
    case PUBLISH: REQUIRE(call() == 0); return 0;
    case RAW: return (uintptr_t)getRawResponse();
    case JSON: return (uintptr_t)getJSONResponse();
    case ERROR_CODE: return (unsigned)getErrorCode();
    case MESSAGE: return (uintptr_t)getErrorMessage();
    case STRUCT: return consume(getCurrentResponse());
    case ALL: return consume(getCurrentResponse()) + (uintptr_t)getRawResponse() +
                     (uintptr_t)getJSONResponse() + (uintptr_t)getErrorMessage() + (unsigned)getErrorCode();
    case CACHED: return consume(cached) + (uintptr_t)cached.m_raw_resp +
                     (uintptr_t)cached.m_json_resp + (uintptr_t)cached.m_err_msg + (unsigned)cached.m_err_code;
    case WALK_GET: return walk(getJSONResponse(), n);
    case WALK_CACHED: return walk(cached.m_json_resp, n);
    }
    abort();
}

#ifndef ACCESS_COUNTERS
static void timed(enum op op, size_t n, size_t count, const char *state)
{
    uintptr_t sum = 0;
    uint64_t cpu = ns(CLOCK_PROCESS_CPUTIME_ID), wall = ns(CLOCK_MONOTONIC);
    for (size_t i = 0; i < count; ++i)
        sum += step(op, n);
    uint64_t elapsed = ns(CLOCK_MONOTONIC) - wall, used = ns(CLOCK_PROCESS_CPUTIME_ID) - cpu;
    sink += sum;
    printf("ACCESS_TIME mode=%s n=%zu phase=%s state=%s count=%zu wall=%" PRIu64 " cpu=%" PRIu64 "\n",
           mode, n, names[op], state, count, elapsed, used);
}
#endif

static void compatibility(size_t n)
{
    check_view();
    REQUIRE(getRawResponse() && !strcmp(getRawResponse(),wire));
    json_object *held = json_object_get(getJSONResponse());
    REQUIRE(held && json_object_array_length(held) == n);
    walk(held, n);
    /* The legacy comparison can reject an object identical to its default rendering. */
    json_object *example = json_tokener_parse("{\"v\":1}");
    REQUIRE(example);
    const char *canonical = json_object_get_string(example);
    set_wire(canonical);
    REQUIRE(call() == (legacy ? ERR_JSON : 0));
    REQUIRE(!strcmp(getRawResponse(), canonical) && getJSONResponse());
    check_view();
    json_object_put(example);
    set_wire("broken");
    REQUIRE(call() == ERR_JSON && !strcmp(getRawResponse(), wire) && !getJSONResponse());
    REQUIRE(getErrorCode() == ERR_JSON && getErrorMessage());
    check_view();
    set_wire("");
    REQUIRE(call() == ERR_CURL_EMPTY && getErrorCode() == ERR_CURL_EMPTY);
    check_view();
    set_wire(" [3]");
    REQUIRE(call() == 0 && json_object_array_length(getJSONResponse()) == 1);
    cleanUp();
    REQUIRE(!getRawResponse() && !getJSONResponse() && !getErrorMessage() && getErrorCode() == 0);
    check_view();
    REQUIRE(json_object_array_length(held) == n);
    walk(held, n);
    json_object_put(held);
}

int main(int argc, char **argv)
{
    REQUIRE(argc == 4);
    size_t n = (size_t)strtoul(argv[2], NULL, 10);
    REQUIRE(n == 0 || n == 1 || n == 16 || n == 256 || n == 4096);
    mode = argv[1];
    legacy = !strcmp(mode, "legacy-get");
    REQUIRE(legacy || !strcmp(mode, "strict-get"));
    char *array = make_array(n);
    set_wire(array);
    init("offline", 0);
#ifdef ACCESS_COUNTERS
    access_reset();
    REQUIRE(call() == 0);
    REQUIRE(access_report("publish", mode, n) == 0);
    cached = getCurrentResponse();
    access_reset();
    for (int i = 0; i < 256; ++i) sink += step(ALL, n);
    REQUIRE(access_report("getters", mode, n) == 0);
    REQUIRE(transfers == 1);
    access_reset();
    walk(getJSONResponse(), n);
    REQUIRE(access_report("walk", mode, n) == 0);
#else
    int reverse = atoi(argv[3]) & 1;
    timed(PUBLISH, n, 1, "first");
    cached = getCurrentResponse();
    for (int j = RAW; j <= WALK_CACHED; ++j) {
        enum op op = reverse ? (enum op)(WALK_CACHED + RAW - j) : (enum op)j;
        timed(op, n, 1, "first-access");
        size_t reps = op >= WALK_GET ? 65536 / (n + 1) + 4 : 160000;
        timed(op, n, reps, "warm");
    }
    size_t old_count = transfers;
    REQUIRE(old_count == 1);
    timed(PUBLISH, n, 8000 / (n + 1) + 4, "warm");
#endif
    compatibility(n);
    free(array);
    return 0;
}
