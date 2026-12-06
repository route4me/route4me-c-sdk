#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

/* Counts allocation calls made directly by the statically linked SDK. */
static struct record {
    void *pointer;
    size_t bytes;
} live[128];
static size_t count, active, peak, total;
static int fail_next_realloc;

static struct record *find(void *pointer)
{
    for (size_t i = 0; i < sizeof(live)/sizeof(live[0]); ++i) {
        if (live[i].pointer == pointer)
            return &live[i];
    }
    return NULL;
}

static void remember(void *pointer, size_t bytes)
{
    ++count;
    total += bytes;
    if (!pointer)
        return;
    struct record *slot = find(NULL);
    if (!slot)
        abort();
    slot->pointer = pointer;
    slot->bytes = bytes;
    active += bytes;
    if (active > peak)
        peak = active;
}

static void forget(struct record *slot)
{
    if (slot) {
        active -= slot->bytes;
        *slot = (struct record){0};
    }
}

void *__real_malloc(size_t);
void *__wrap_malloc(size_t size)
{
    void *ptr = __real_malloc(size);
    remember(ptr, size);
    return ptr;
}

void *__real_calloc(size_t, size_t);
void *__wrap_calloc(size_t n, size_t size)
{
    void *ptr = __real_calloc(n, size);
    remember(ptr, n * size);
    return ptr;
}

void *__real_realloc(void *, size_t);
void *__wrap_realloc(void *old, size_t size)
{
    if (fail_next_realloc) {
        fail_next_realloc = 0;
        return NULL;
    }
    struct record *slot = old ? find(old) : NULL;
    void *ptr = __real_realloc(old, size);
    if (ptr || !size)
        forget(slot);
    remember(ptr, size);
    return ptr;
}

void __real_free(void *);
void __wrap_free(void *ptr)
{
    if (ptr)
        forget(find(ptr));
    __real_free(ptr);
}

void benchmark_reset_counts(void)
{
    if (active)
        abort();
    count = peak = total = 0;
    fail_next_realloc = 0;
}

size_t benchmark_live_bytes(void)
{
    return active;
}

void benchmark_fail_next_realloc(void)
{
    fail_next_realloc = 1;
}

void benchmark_print_counts(const char *name)
{
    printf("%s allocations=%zu requested=%zu peak_live=%zu after_cleanup=%zu\n",
           name, count, total, peak, active);
    if (active)
        abort();
}
