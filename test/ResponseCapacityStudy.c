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

enum { KIB = 1024, MIB = 1024 * KIB };
struct Scenario {
    const char *name;
    bool put;
    size_t final_bytes, final_chunk, first_bytes, first_chunk;
};
static const struct Scenario cases[] = {
    {"small", false, 64, 64, 0, 0},
    {"one-16k", false, 16 * KIB, 16 * KIB, 0, 0},
    {"fragment-16k", false, 16 * KIB, 64, 0, 0},
    {"below-boundary", false, 262207, 4096, 0, 0},
    {"boundary", false, 262208, 4096, 0, 0},
    {"plain-put", true, 64, 64, 0, 0},
    {"redirect-small", true, 64, 64, MIB, 4096},
    {"redirect-equal", true, MIB, 4096, MIB, 4096},
    {"redirect-large", true, MIB, 4096, 64, 64},
    {"redirect-32k", true, 64, 64, 32 * KIB, 4096},
    {"redirect-half", true, MIB / 2, 4096, MIB, 4096},
#ifdef RESPONSE_COUNTERS
    {"redirect-copy-limit", true, 4095, 4095, MIB, 4096},
    {"redirect-over-copy-limit", true, 4096, 4096, MIB, 4096}
#endif
};
static const struct Scenario *scenario;
static char first[MIB + 1], final[MIB + 1], redirect_url[] = "https://offline.invalid/result";
static curl_write_callback writer;
static void *writer_data;
static const char *url, *method, *payload;
static unsigned leg;
static bool mismatch;

static void make_json(char *buffer, size_t length, int tag)
{
    int prefix = snprintf(buffer, length, "{\"tag\":%d,\"pad\":\"", tag);
    if (prefix < 0 || (size_t)prefix + 2 > length)
        abort();
    memset(buffer + prefix, 'x', length - (size_t)prefix - 2);
    memcpy(buffer + length - 2, "\"}", 3);
}

static void prepare(const struct Scenario *selected, int tag)
{
    scenario = selected;
    make_json(final, scenario->final_bytes, tag);
    if (scenario->first_bytes)
        make_json(first, scenario->first_bytes, 1);
}

static bool has_tag(json_object *object, int tag)
{
    json_object *value = NULL;
    return object && json_object_object_get_ex(object, "tag", &value) && json_object_get_int(value) == tag;
}

#ifdef RESPONSE_COUNTERS
enum Mode { NATIVE, MOVE, REFUSE };
enum Fault { NO_FAULT, FAIL_SECOND_GROWTH, INTERRUPT_SECOND };
static enum Mode mode;
static enum Fault fault;
static bool injected, in_write;
static unsigned completed;
static size_t next_id, incoming_capacity, leg_capacity[2];

/* Previous publication, incoming response, and exact-size replacement may overlap. */
static struct Allocation { void *ptr; size_t bytes, id; } slots[3], *incoming, *trim_copy;
static bool after_second;
static struct Stats {
    size_t live, peak, realloc_calls, growths, shrinks, refusals, modeled_copy, modeled_shrink_copy, modeled_peak, next_leg_peak[2];
    size_t native_shrink_moves, modeled_shrink_overlap;
    size_t trim_alloc_calls, explicit_copy_bytes, trim_overlap;
} stats;

static struct Allocation *find_ptr(const void *ptr)
{
    for (size_t i = 0; i < sizeof(slots)/sizeof(slots[0]); ++i)
        if (slots[i].ptr == ptr)
            return &slots[i];
    return NULL;
}

static bool still_live(size_t id)
{
    for (size_t i = 0; i < sizeof(slots)/sizeof(slots[0]); ++i)
        if (slots[i].ptr && slots[i].id == id)
            return true;
    return false;
}

void *__real_malloc(size_t);
void *__real_realloc(void *, size_t);
void __real_free(void *);

void *__wrap_malloc(size_t bytes)
{
    if (!after_second || !incoming || !incoming->ptr || bytes != scenario->final_bytes + 1)
        return __real_malloc(bytes);
    after_second = false;
    ++stats.trim_alloc_calls;
    if (mode == REFUSE) {
        ++stats.refusals;
        injected = true;
        return NULL;
    }
    void *copy = __real_malloc(bytes);
    if (copy) {
        trim_copy = find_ptr(NULL);
        if (!trim_copy)
            abort();
        *trim_copy = (struct Allocation){copy, bytes, ++next_id};
        stats.live += bytes;
        stats.trim_overlap = stats.live;
        if (stats.live > stats.peak)
            stats.peak = stats.live;
        if (stats.live > stats.next_leg_peak[1])
            stats.next_leg_peak[1] = stats.live;
        if (mode == MOVE && stats.live > stats.modeled_peak)
            stats.modeled_peak = stats.live;
    }
    return copy;
}

void *__wrap_realloc(void *ptr, size_t bytes)
{
    struct Allocation *old = ptr ? find_ptr(ptr) : NULL;
    if (!old && !(in_write && !ptr))
        return __real_realloc(ptr, bytes);

    struct Allocation *slot = old ? old : find_ptr(NULL);
    if (!slot || bytes == 0)
        abort();
    size_t previous = slot->bytes;
    bool shrink = bytes < previous;
    ++stats.realloc_calls;
    if (shrink) ++stats.shrinks;
    else ++stats.growths;
    if ((shrink && mode == REFUSE) ||
        (in_write && leg == 2 && completed && fault == FAIL_SECOND_GROWTH && bytes > previous)) {
        ++stats.refusals;
        injected = true;
        return NULL;
    }

    uintptr_t previous_address = (uintptr_t)ptr;
    void *replacement;
    if (mode == MOVE) {
        replacement = __real_malloc(bytes);
        if (replacement) {
            size_t transient = stats.live + bytes;
            if (transient > stats.modeled_peak)
                stats.modeled_peak = transient;
            if (shrink && transient > stats.modeled_shrink_overlap)
                stats.modeled_shrink_overlap = transient;
            if (old) {
                size_t copied = previous < bytes ? previous : bytes;
                memcpy(replacement, ptr, copied);
                stats.modeled_copy += copied;
                if (shrink)
                    stats.modeled_shrink_copy += copied;
                __real_free(ptr);
            }
        }
    } else {
        replacement = __real_realloc(ptr, bytes);
    }
    if (replacement) {
        if (mode == NATIVE && shrink && (uintptr_t)replacement != previous_address)
            ++stats.native_shrink_moves;
        if (!old)
            slot->id = ++next_id;
        slot->ptr = replacement;
        slot->bytes = bytes;
        stats.live = stats.live - previous + bytes;
        if (stats.live > stats.peak)
            stats.peak = stats.live;
        if (leg && leg <= 2 && stats.live > stats.next_leg_peak[leg - 1])
            stats.next_leg_peak[leg - 1] = stats.live;
        if (in_write) {
            incoming_capacity = bytes;
            incoming = slot;
        }
    }
    return replacement;
}

void __wrap_free(void *ptr)
{
    struct Allocation *slot = ptr ? find_ptr(ptr) : NULL;
    if (slot) {
        if (slot == incoming) {
            after_second = false;
            if (trim_copy) {
                if (!trim_copy->ptr || trim_copy->bytes > slot->bytes ||
                    memcmp(trim_copy->ptr, ptr, trim_copy->bytes))
                    abort();
                stats.explicit_copy_bytes += trim_copy->bytes;
            }
            incoming = NULL;
        }
        if (slot == trim_copy)
            trim_copy = NULL;
        stats.live -= slot->bytes;
        *slot = (struct Allocation){0};
    }
    __real_free(ptr);
}
#endif

CURLcode __wrap_curl_easy_setopt(CURL *handle, CURLoption option, ...)
{
    (void)handle;
    va_list args;
    va_start(args, option);
    switch (option) {
        case CURLOPT_URL: url = va_arg(args, const char *); break;
        case CURLOPT_CUSTOMREQUEST: method = va_arg(args, const char *); break;
        case CURLOPT_POSTFIELDS: payload = va_arg(args, const char *); break;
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
    if (info == CURLINFO_REDIRECT_URL)
        *va_arg(args, char **) = scenario->first_bytes && leg == 1 ? redirect_url : NULL;
    else if (info == CURLINFO_RESPONSE_CODE)
        *va_arg(args, long *) = scenario->first_bytes && leg == 1 ? 303L : 200L;
    va_end(args);
    return CURLE_OK;
}

CURLcode __wrap_curl_easy_perform(CURL *handle)
{
    (void)handle;
    ++leg;
    bool first_leg = scenario->first_bytes && leg == 1;
    size_t bytes = first_leg ? scenario->first_bytes : scenario->final_bytes;
    size_t chunk = first_leg ? scenario->first_chunk : scenario->final_chunk;
    char *source = first_leg ? first : final;
    if (leg > (scenario->first_bytes ? 2u : 1u) || !writer || !writer_data || !url)
        abort();
    if (leg == 1) {
        const char *expected = scenario->put ?
            "https://api.route4me.com/api.v4/address.php?route_destination_id=17&route_id=offline-id&api_key=offline" :
            "https://telematics.route4me.com/api/vendors.php?api_key=offline";
        if (strcmp(url, expected) || (scenario->put ? !method || strcmp(method, "PUT") ||
            !payload || strcmp(payload, "{}") : method || payload))
            mismatch = true;
    } else if (strcmp(url, redirect_url) || method) {
        mismatch = true;
    }
#ifdef RESPONSE_COUNTERS
    completed = 0;
    if (stats.live > stats.next_leg_peak[leg - 1])
        stats.next_leg_peak[leg - 1] = stats.live;
#endif
    for (size_t offset = 0; offset < bytes;) {
        size_t n = bytes - offset < chunk ? bytes - offset : chunk;
#ifdef RESPONSE_COUNTERS
        if (leg == 2 && completed && fault == INTERRUPT_SECOND) {
            injected = true;
            return CURLE_PARTIAL_FILE;
        }
        in_write = true;
#endif
        size_t accepted = writer(source + offset, 1, n, writer_data);
#ifdef RESPONSE_COUNTERS
        in_write = false;
#endif
        if (accepted != n) {
#ifdef RESPONSE_COUNTERS
            if (leg == 2 && completed && injected && fault == FAIL_SECOND_GROWTH)
                return CURLE_WRITE_ERROR;
#endif
            abort();
        }
        offset += n;
#ifdef RESPONSE_COUNTERS
        ++completed;
#endif
    }
#ifdef RESPONSE_COUNTERS
    leg_capacity[leg - 1] = incoming_capacity;
    after_second = leg == 2;
#endif
    return CURLE_OK;
}

static int request(void)
{
    leg = 0;
    url = method = payload = NULL;
    writer = NULL;
    writer_data = NULL;
    mismatch = false;
#ifdef RESPONSE_COUNTERS
    incoming_capacity = 0;
    incoming = trim_copy = NULL;
    after_second = false;
    leg_capacity[0] = leg_capacity[1] = 0;
#endif
    int result = scenario->put ? update_route_destination_address("offline-id", 17, "{}") : get_telematics_vendors(NULL);
#ifdef RESPONSE_COUNTERS
    after_second = false;
#endif
    return result;
}

static bool raw_matches(void)
{
    const char *raw = getRawResponse();
    return !mismatch && raw && leg == (scenario->first_bytes ? 2u : 1u) &&
           !strcmp(raw, final);
}

#ifdef RESPONSE_COUNTERS
#define REQUIRE(condition) do { if (!(condition)) { \
    fprintf(stderr, "capacity check failed at line %d (%s): %s\n", __LINE__, scenario->name, #condition); \
    abort(); \
} } while (0)

static void reset_stats(void)
{
    size_t existing = stats.live;
    stats = (struct Stats){.live = existing, .peak = existing};
}

static void study(const struct Scenario *selected, bool candidate, enum Mode selected_mode)
{
    char key[] = "offline";
    mode = selected_mode;
    fault = NO_FAULT;
    injected = false;
    init(key, 0);
    prepare(&cases[0], 7);
    REQUIRE(request() == 0 && raw_matches() && has_tag(getJSONResponse(), 7));
    struct Allocation *previous = find_ptr(getRawResponse());
    REQUIRE(previous && previous->bytes >= 65);
    size_t previous_id = previous->id, previous_bytes = previous->bytes;
    reset_stats();

    prepare(selected, 2);
    REQUIRE(request() == 0 && raw_matches() && has_tag(getJSONResponse(), 2));
    REQUIRE(!still_live(previous_id));
    size_t first_leg = selected->first_bytes ? leg_capacity[0] : 0;
    size_t final_leg = leg_capacity[leg - 1];
    struct Allocation *published = find_ptr(getRawResponse());
    REQUIRE(published && published->bytes >= selected->final_bytes + 1);
    size_t publication = published->bytes, publication_id = published->id;
    bool eligible = candidate && (!strcmp(selected->name, "redirect-small") ||
                                  !strcmp(selected->name, "redirect-copy-limit"));
    REQUIRE(stats.shrinks == 0 && stats.trim_alloc_calls == (size_t)eligible);
    REQUIRE(stats.explicit_copy_bytes == (eligible && mode != REFUSE ? selected->final_bytes + 1 : 0));
    if (eligible && mode != REFUSE)
        REQUIRE(stats.trim_overlap == previous_bytes + final_leg + selected->final_bytes + 1);
    if (eligible && mode != REFUSE)
        REQUIRE(publication == selected->final_bytes + 1);
    else
        REQUIRE(publication == final_leg);
    REQUIRE(stats.refusals == (size_t)(eligible && mode == REFUSE));

    json_object *retained = json_object_get(getJSONResponse());
    REQUIRE(raw_matches() && has_tag(retained, 2));
    size_t idle = stats.live;
    REQUIRE(idle == publication);
    struct Stats target = stats;

    prepare(&cases[0], 3);
    REQUIRE(request() == 0 && raw_matches() && has_tag(getJSONResponse(), 3));
    REQUIRE(has_tag(retained, 2) && !still_live(publication_id));
    struct Allocation *replacement = find_ptr(getRawResponse());
    REQUIRE(replacement && stats.live == replacement->bytes);
    size_t after_replace = stats.live, including_replace = stats.peak;
    cleanUp();
    REQUIRE(!getRawResponse() && !getJSONResponse() && !slots[0].ptr && !slots[1].ptr && !slots[2].ptr && !stats.live);
    REQUIRE(has_tag(retained, 2));
    json_object_put(retained);
    printf("RESPONSE_CAPACITY case=%s mode=%s delivered_first=%zu delivered_final=%zu "
           "first_leg_capacity=%zu final_leg_capacity=%zu publication=%zu idle=%zu replacement=%zu "
           "after_cleanup=%zu peak_live=%zu peak_with_replacement=%zu first_leg_peak=%zu final_leg_peak=%zu "
           "realloc_calls=%zu growths=%zu shrinks=%zu refusals=%zu native_shrink_moves=%zu "
           "forced_copy_bytes=%zu forced_shrink_copy=%zu forced_shrink_overlap=%zu forced_peak=%zu "
           "trim_alloc_calls=%zu explicit_copy_bytes=%zu trim_overlap=%zu\n",
           selected->name, mode == NATIVE ? "native" : mode == MOVE ? "move" : "refuse",
           selected->first_bytes, selected->final_bytes, first_leg, final_leg, publication, idle,
           after_replace, stats.live, target.peak, including_replace,
           selected->first_bytes ? target.next_leg_peak[0] : 0, target.next_leg_peak[selected->first_bytes ? 1 : 0],
           target.realloc_calls, target.growths, target.shrinks, target.refusals, target.native_shrink_moves,
           target.modeled_copy, target.modeled_shrink_copy, target.modeled_shrink_overlap, target.modeled_peak,
           target.trim_alloc_calls, target.explicit_copy_bytes, target.trim_overlap);
}

static const struct Scenario *by_name(const char *name)
{
    for (size_t i = 0; i < sizeof(cases)/sizeof(cases[0]); ++i)
        if (!strcmp(cases[i].name, name))
            return &cases[i];
    return NULL;
}

static void recovery(enum Fault kind)
{
    char key[] = "offline";
    mode = NATIVE;
    fault = NO_FAULT;
    injected = false;
    init(key, 0);
    prepare(&cases[0], 7);
    REQUIRE(request() == 0 && raw_matches() && has_tag(getJSONResponse(), 7));
    char *original = getRawResponse();
    size_t prior_live = stats.live;
    reset_stats();
    prepare(by_name("redirect-large"), 2);
    fault = kind;
    REQUIRE(request() == ERR_CURL_RESP && injected && !mismatch && leg == 2 && completed > 0);
    REQUIRE(getRawResponse() == original && has_tag(getJSONResponse(), 7) && stats.live == prior_live);
    fault = NO_FAULT;
    REQUIRE(request() == 0 && raw_matches() && has_tag(getJSONResponse(), 2));
    cleanUp();
    REQUIRE(stats.live == 0);
    printf("RESPONSE_RECOVERY case=redirect-large fault=%s after_cleanup=%zu\n",
           kind == FAIL_SECOND_GROWTH ? "second-growth" : "second-interrupt", stats.live);
}

static void malformed(bool candidate)
{
    char key[] = "offline";
    mode = NATIVE;
    fault = NO_FAULT;
    init(key, 0);
    reset_stats();
    prepare(by_name("redirect-small"), 2);
    final[scenario->final_bytes - 1] = '!';
    REQUIRE(request() == ERR_JSON && raw_matches() && !getJSONResponse());
    REQUIRE(!stats.shrinks && stats.trim_alloc_calls == (size_t)candidate);
    REQUIRE(stats.explicit_copy_bytes == (candidate ? scenario->final_bytes + 1 : 0));
    cleanUp();
    REQUIRE(!stats.live);
    printf("RESPONSE_RECOVERY case=redirect-small fault=malformed-final after_cleanup=%zu\n", stats.live);
}

int main(int argc, char **argv)
{
    if (argc != 2 || (strcmp(argv[1], "--baseline") && strcmp(argv[1], "--candidate")))
        return EXIT_FAILURE;
    bool candidate = !strcmp(argv[1], "--candidate");
    for (size_t i = 0; i < sizeof(cases)/sizeof(cases[0]); ++i) {
        study(&cases[i], candidate, NATIVE);
        study(&cases[i], candidate, MOVE);
    }
    if (candidate)
        study(by_name("redirect-small"), true, REFUSE);
    recovery(FAIL_SECOND_GROWTH);
    recovery(INTERRUPT_SECOND);
    malformed(candidate);
    return EXIT_SUCCESS;
}
#else
static uint64_t now_ns(void)
{
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0)
        abort();
    return (uint64_t)ts.tv_sec * UINT64_C(1000000000) + (uint64_t)ts.tv_nsec;
}

int main(int argc, char **argv)
{
    if (argc != 4 || strcmp(argv[1], "--timing"))
        return EXIT_FAILURE;
    char *end;
    errno = 0;
    unsigned long n = strtoul(argv[3], &end, 10);
    if (*argv[3] < '0' || *argv[3] > '9' || *end || errno == ERANGE || n == 0)
        return EXIT_FAILURE;
    const struct Scenario *selected = NULL;
    for (size_t i = 0; i < sizeof(cases)/sizeof(cases[0]); ++i)
        if (!strcmp(cases[i].name, argv[2]))
            selected = &cases[i];
    if (!selected)
        return EXIT_FAILURE;
    prepare(selected, 2);
    char key[] = "offline";
    init(key, 0);
    uint64_t start = now_ns();
    if (request() != 0)
        abort();
    uint64_t first_ns = now_ns() - start;
    if (!raw_matches() || !has_tag(getJSONResponse(), 2))
        abort();
    start = now_ns();
    for (unsigned long i = 0; i < n; ++i) {
        if (request() != 0 || mismatch)
            abort();
    }
    uint64_t elapsed = now_ns() - start;
    if (!raw_matches() || !has_tag(getJSONResponse(), 2))
        abort();
    cleanUp();
    printf("RESPONSE_TIMING case=%s iterations=%lu first_ns=%" PRIu64 " elapsed_ns=%" PRIu64 "\n",
           selected->name, n, first_ns, elapsed);
    return EXIT_SUCCESS;
}
#endif
