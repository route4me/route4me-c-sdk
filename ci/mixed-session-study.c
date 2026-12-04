#define _POSIX_C_SOURCE 200809L
#include <curl/curl.h>
#include <inttypes.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

extern int mixed_active_operation, mixed_fast;
int mixed_start(int key_index);
int mixed_request(int op, const char *json_body);
int mixed_end(void);

static uint64_t clock_ns(clockid_t id)
{
    struct timespec value;
    if (clock_gettime(id, &value) != 0)
        abort();
    return (uint64_t)value.tv_sec * UINT64_C(1000000000) + (uint64_t)value.tv_nsec;
}

struct time_pair { uint64_t wall, cpu; };

static struct time_pair now(void)
{
    struct time_pair t;
    t.wall = clock_ns(CLOCK_MONOTONIC);
    t.cpu = clock_ns(CLOCK_PROCESS_CPUTIME_ID);
    return t;
}

static void add_time(struct time_pair *total, struct time_pair start)
{
    struct time_pair end = now();
    total->wall += end.wall - start.wall;
    total->cpu += end.cpu - start.cpu;
}

#ifdef MIXED_COUNTERS
static struct allocation { void *ptr; size_t bytes; struct allocation *next; } *active;
static struct counts {
    size_t mallocs, callocs, reallocs, frees, requested;
    size_t json_headers, accept_headers, forms, parts;
} by_op[5];
static size_t live, peak;

void *__real_malloc(size_t);
void *__real_calloc(size_t, size_t);
void *__real_realloc(void *, size_t);
void __real_free(void *);
struct curl_slist *__real_curl_slist_append(struct curl_slist *, const char *);
curl_mime *__real_curl_mime_init(CURL *);
curl_mimepart *__real_curl_mime_addpart(curl_mime *);

static struct allocation **lookup(void *ptr)
{
    struct allocation **slot = &active;
    while (*slot && (*slot)->ptr != ptr)
        slot = &(*slot)->next;
    return slot;
}

static void record(struct allocation *old, void *p, size_t n)
{
    if (!p) return;
    if (!old) {
        old = __real_malloc(sizeof(*old));
        if (!old) abort();
        old->next = active;
        active = old;
    } else {
        live -= old->bytes;
    }
    old->ptr = p;
    old->bytes = n;
    live += n;
    if (live > peak) peak = live;
    by_op[mixed_active_operation].requested += n;
}

void *__wrap_malloc(size_t n)
{
    void *p = __real_malloc(n);
    if (mixed_active_operation >= 0) {
        ++by_op[mixed_active_operation].mallocs;
        record(NULL, p, n);
    }
    return p;
}

void *__wrap_calloc(size_t n, size_t elem)
{
    void *p = __real_calloc(n, elem);
    if (mixed_active_operation >= 0) {
        ++by_op[mixed_active_operation].callocs;
        if (elem && n > SIZE_MAX / elem) abort();
        record(NULL, p, n * elem);
    }
    return p;
}

void *__wrap_realloc(void *ptr, size_t n)
{
    if (mixed_active_operation < 0) return __real_realloc(ptr, n);
    if (!n) abort();
    ++by_op[mixed_active_operation].reallocs;
    struct allocation *old = ptr ? *lookup(ptr) : NULL;
    void *p = __real_realloc(ptr, n);
    record(old, p, n);
    return p;
}

void __wrap_free(void *p)
{
    if (mixed_active_operation >= 0 && p) {
        ++by_op[mixed_active_operation].frees;
        struct allocation **slot = lookup(p);
        if (*slot) {
            struct allocation *old = *slot;
            *slot = old->next;
            live -= old->bytes;
            __real_free(old);
        }
    }
    __real_free(p);
}

struct curl_slist *__wrap_curl_slist_append(struct curl_slist *list, const char *line)
{
    if (mixed_active_operation >= 0) {
        struct counts *c = &by_op[mixed_active_operation];
        if (!strcmp(line, "Content-Type: application/json")) ++c->json_headers;
        if (!strcmp(line, "Accept: application/json")) ++c->accept_headers;
    }
    return __real_curl_slist_append(list, line);
}
curl_mime *__wrap_curl_mime_init(CURL *handle)
{
    if (mixed_active_operation >= 0) ++by_op[mixed_active_operation].forms;
    return __real_curl_mime_init(handle);
}
curl_mimepart *__wrap_curl_mime_addpart(curl_mime *mime)
{
    if (mixed_active_operation >= 0) ++by_op[mixed_active_operation].parts;
    return __real_curl_mime_addpart(mime);
}
#endif

static size_t prepared;
static void prepare(char buffer[64], size_t id)
{
    int length = snprintf(buffer, 64, "{\"vehicle_name\":\"unit-%zu\"}", id);
    if (length <= 0 || length >= 64) abort();
    ++prepared;
}

static void run(const char *order, const char *policy, size_t n)
{
    bool grouped = !strcmp(order,"grouped"), reuse = !strcmp(policy,"reuse");
    bool patch_only = !strcmp(order, "patch");
    if ((!grouped && !patch_only && strcmp(order,"alternating")) || (!reuse && strcmp(policy,"rebuild"))) abort();
    size_t iterations = patch_only ? n : 4 * n;
    struct time_pair total = {0,0};
    for (int session = 0; session < 2; ++session) {
        if (mixed_start(session)) abort();
#ifndef MIXED_COUNTERS
        if (n > 1) {
            for (int op = 0; op < 4; ++op)
                if (mixed_request(op, "{\"vehicle_name\":\"unit-0\"}")) abort();
        }
        mixed_fast = 1;
#endif
        char cache[2][64], scratch[64];
        struct time_pair start = now();
        if (reuse) for (size_t id = 0; id < (n == 1 ? 1u : 2u); ++id) prepare(cache[id], id);
        for (size_t i = 0; i < iterations; ++i) {
            int op = patch_only ? 2 : grouped ? (int)(i / n) : (int)(i % 4);
            size_t ordinal = patch_only || grouped ? i % n : i / 4;
            const char *body = NULL;
            if (op == 2) {
                if (!reuse) prepare(scratch, ordinal % 2);
                body = reuse ? cache[ordinal % 2] : scratch;
            }
            if (mixed_request(op, body)) abort();
        }
        add_time(&total, start);
        mixed_fast = 0;
        if (mixed_end()) abort();
#ifdef MIXED_COUNTERS
        if (live || active) abort();
#endif
    }
#ifdef MIXED_COUNTERS
    const char *names[] = {"share","oa","patch","plain","cleanup"};
    for (int i = 0; i < 5; ++i) {
        const struct counts *c=&by_op[i];
        printf("MIXED_COUNTS op=%s order=%s policy=%s n=%zu json_headers=%zu accept_headers=%zu forms=%zu parts=%zu "
               "mallocs=%zu callocs=%zu reallocs=%zu frees=%zu requested=%zu\n",
               names[i],order,policy,n,c->json_headers,c->accept_headers,c->forms,c->parts,
               c->mallocs,c->callocs,c->reallocs,c->frees,c->requested);
    }
    printf("MIXED_MEMORY order=%s policy=%s n=%zu caller_formats=%zu peak_live=%zu live_after_cleanup=%zu\n",
           order,policy,n,prepared,peak,live);
#else
    printf("MIXED_TIME order=%s policy=%s n=%zu requests=%zu caller_formats=%zu wall_ns=%" PRIu64 " cpu_ns=%" PRIu64 "\n",
           order,policy,n,2*iterations,prepared,total.wall,total.cpu);
#endif
}

static void preparation(const char *policy, size_t n)
{
    bool reuse = !strcmp(policy, "reuse");
    char cache[2][64], scratch[64];
    unsigned checksum = 0;
    struct time_pair total = {0,0}, start = now();
    if (reuse) for (size_t i = 0; i < 2; ++i) prepare(cache[i], i);
    for (size_t i = 0; i < n; ++i) {
        if (!reuse) prepare(scratch, i % 2);
        const char *body = reuse ? cache[i % 2] : scratch;
        checksum += (unsigned char)body[strlen(body)-3];
    }
    add_time(&total, start);
    printf("MIXED_PREP policy=%s n=%zu checksum=%u formats=%zu wall_ns=%" PRIu64 " cpu_ns=%" PRIu64 "\n",
           policy,n,checksum,prepared,total.wall,total.cpu);
}

int main(int argc, char **argv)
{
    if (argc != 4) return EXIT_FAILURE;
    char *end = NULL;
    unsigned long n=strtoul(argv[3],&end,10);
    if (*end || n < 1 || n > 100000) return EXIT_FAILURE;
    if (!strcmp(argv[1],"--prepare")) preparation(argv[2],n);
    else run(argv[1],argv[2],n);
    return EXIT_SUCCESS;
}
