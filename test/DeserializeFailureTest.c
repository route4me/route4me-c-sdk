#define _POSIX_C_SOURCE 200809L
#include <route4me.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#ifdef __GLIBC__
#include <stdio_ext.h>
#endif

extern bool deserialize_unbuffered;

enum Fault { NONE, SEEK_END_FAILURE, TELL_FAILURE, REWIND_FAILURE, ALLOC_FAILURE, SHORT_READ };
enum Outcome { RETURNS_BYTES, CLEARS_OUTPUT, KEEPS_SENTINEL, NULL_OUTPUT };

static enum Fault fault;
static bool recording, injected;
static struct {
    size_t alloc_calls, alloc_bytes, free_calls, live, peak;
    size_t seeks, tells, reads, read_bytes, closes;
    size_t stdio_buffer_bytes;
    bool stdio_buffer_observed;
} stats;

/* Track allocations made during deserialize, including the buffer later freed
 * by the caller. Bookkeeping uses real malloc/free outside the counters. */
struct Allocation {
    void *ptr;
    size_t size;
    struct Allocation *next;
};
static struct Allocation *allocations;

void *__real_malloc(size_t);
void __real_free(void *);
int __real_fseek(FILE *, long, int);
long __real_ftell(FILE *);
size_t __real_fread(void *, size_t, size_t, FILE *);
int __real_fclose(FILE *);

void *__wrap_malloc(size_t size)
{
    if (!recording)
        return __real_malloc(size);
    ++stats.alloc_calls;
    if (fault == ALLOC_FAILURE && !injected) {
        injected = true;
        return NULL;
    }
    void *ptr = __real_malloc(size);
    if (ptr) {
        struct Allocation *allocation = __real_malloc(sizeof(*allocation));
        if (!allocation)
            abort();
        *allocation = (struct Allocation){ptr, size, allocations};
        allocations = allocation;
        stats.alloc_bytes += size;
        stats.live += size;
        if (stats.live > stats.peak)
            stats.peak = stats.live;
    }
    return ptr;
}

void __wrap_free(void *ptr)
{
    for (struct Allocation **link = &allocations; *link; link = &(*link)->next) {
        struct Allocation *allocation = *link;
        if (allocation->ptr == ptr) {
            *link = allocation->next;
            stats.live -= allocation->size;
            if (recording)
                ++stats.free_calls;
            __real_free(allocation);
            break;
        }
    }
    __real_free(ptr);
}

int __wrap_fseek(FILE *stream, long offset, int origin)
{
    if (recording) {
        ++stats.seeks;
        if ((fault == SEEK_END_FAILURE && origin == SEEK_END) || (fault == REWIND_FAILURE && origin == SEEK_SET)) {
            injected = true;
            return -1;
        }
    }
    return __real_fseek(stream, offset, origin);
}

long __wrap_ftell(FILE *stream)
{
    if (recording) {
        ++stats.tells;
        if (fault == TELL_FAILURE) {
            injected = true;
            return -1;
        }
    }
    return __real_ftell(stream);
}

size_t __wrap_fread(void *ptr, size_t size, size_t count, FILE *stream)
{
    if (recording && fault == SHORT_READ && size && count) {
        injected = true;
        --count;
    }
    size_t items = __real_fread(ptr, size, count, stream);
    if (recording) {
        ++stats.reads;
        stats.read_bytes += items * size;
    }
    return items;
}

int __wrap_fclose(FILE *stream)
{
    if (recording) {
        ++stats.closes;
#ifdef __GLIBC__
        stats.stdio_buffer_bytes = __fbufsize(stream);
        stats.stdio_buffer_observed = true;
#endif
    }
    return __real_fclose(stream);
}

static size_t tracked_size(const void *ptr)
{
    for (const struct Allocation *a = allocations; a; a = a->next) {
        if (a->ptr == ptr)
            return a->size;
    }
    return 0;
}

static bool run_case(const char *name, const char *path, const unsigned char *bytes, size_t length,
                     enum Fault failure, enum Outcome outcome, size_t expected_closes)
{
    char sentinel = '!';
    char *output = &sentinel;
    memset(&stats, 0, sizeof(stats));
    fault = failure;
    injected = false;
    recording = true;
    int status = deserialize(path, outcome == NULL_OUTPUT ? NULL : &output);
    recording = false;
    size_t live_after_call = stats.live;
    bool ok = (failure == NONE || injected) && stats.closes == expected_closes;
    if (outcome == RETURNS_BYTES) {
        ok = ok && status == 0 && tracked_size(output) >= length + 1 &&
             (!length || memcmp(output, bytes, length) == 0) && output[length] == '\0';
        if (ok)
            output[0] = 'X';
    } else {
        ok = ok && status == -1 && output == (outcome == CLEARS_OUTPUT ? NULL : &sentinel);
    }
    if (tracked_size(output))
        free(output);
    printf("DESERIALIZE_COUNTERS case=%s mode=%s alloc_calls=%zu alloc_bytes=%zu peak_live=%zu "
           "live_after_call=%zu live_after_free=%zu sdk_free_calls=%zu seek_calls=%zu tell_calls=%zu "
           "read_calls=%zu read_bytes=%zu close_calls=%zu stdio_buffer_observed=%d stdio_buffer_bytes=%zu\n",
           name, deserialize_unbuffered ? "unbuffered" : "buffered", stats.alloc_calls, stats.alloc_bytes,
           stats.peak, live_after_call, stats.live, stats.free_calls, stats.seeks, stats.tells,
           stats.reads, stats.read_bytes, stats.closes, stats.stdio_buffer_observed, stats.stdio_buffer_bytes);
    if (!ok || allocations) {
        fprintf(stderr, "deserialize case %s failed (status=%d, injected=%d)\n", name, status, injected);
        return false;
    }
    return true;
}

static bool make_file(char *path, const unsigned char *bytes, size_t length)
{
    int fd = mkstemp(path);
    if (fd == -1)
        return false;
    FILE *stream = fdopen(fd, "wb");
    if (!stream) {
        close(fd);
        unlink(path);
        return false;
    }
    bool written = !length || fwrite(bytes, 1, length, stream) == length;
    if (fclose(stream) != 0 || !written) {
        unlink(path);
        return false;
    }
    return true;
}

static bool measure_sizes(void)
{
    const size_t sizes[] = {32, 4095, 4096, 4097,
#if BUFSIZ != 4096
        BUFSIZ - 1, BUFSIZ, BUFSIZ + 1,
#endif
        1048576};
    for (size_t i = 0; i < sizeof(sizes) / sizeof(sizes[0]); ++i) {
        size_t length = sizes[i];
        unsigned char *bytes = malloc(length);
        if (!bytes)
            return false;
        for (size_t j = 0; j < length; ++j)
            bytes[j] = j == 1 ? 0xff : (unsigned char)(j * 37u);
        char path[] = "deserialize-size-XXXXXX";
        bool ok = make_file(path, bytes, length);
        if (ok) {
            for (int mode = 0; mode < 2 && ok; ++mode) {
                deserialize_unbuffered = mode != 0;
                ok = run_case("size", path, bytes, length, NONE, RETURNS_BYTES, 1);
            }
            unlink(path);
        }
        free(bytes);
        if (!ok)
            return false;
    }
    return true;
}

int main(void)
{
    const unsigned char bytes[] = {'{', '"', 'k', '"', ':', 0, 0xff, '}', '\r', '\n'};
    char binary[] = "deserialize-bytes-XXXXXX", empty[] = "deserialize-empty-XXXXXX";
    if (!make_file(binary, bytes, sizeof(bytes)))
        return EXIT_FAILURE;
    if (!make_file(empty, NULL, 0)) {
        unlink(binary);
        return EXIT_FAILURE;
    }
    /* A regular file cannot contain a directory entry. */
    char missing[sizeof(binary) + sizeof("/missing")];
    snprintf(missing, sizeof(missing), "%s/missing", binary);
    const struct { const char *name; enum Fault fault; } failures[] = {
        {"seek_end", SEEK_END_FAILURE}, {"tell", TELL_FAILURE}, {"rewind", REWIND_FAILURE},
        {"allocation", ALLOC_FAILURE}, {"short_read", SHORT_READ}
    };
    bool ok = true;
    for (int mode = 0; mode < 2 && ok; ++mode) {
        deserialize_unbuffered = mode != 0;
        ok = run_case("binary", binary, bytes, sizeof(bytes), NONE, RETURNS_BYTES, 1) &&
             run_case("empty", empty, NULL, 0, NONE, RETURNS_BYTES, 1) &&
             run_case("null_filename", NULL, NULL, 0, NONE, KEEPS_SENTINEL, 0) &&
             run_case("null_output", binary, NULL, 0, NONE, NULL_OUTPUT, 0) &&
             run_case("missing", missing, NULL, 0, NONE, CLEARS_OUTPUT, 0);
        for (size_t i = 0; ok && i < sizeof(failures) / sizeof(failures[0]); ++i)
            ok = run_case(failures[i].name, binary, NULL, 0, failures[i].fault, CLEARS_OUTPUT, 1);
        if (ok)
            ok = run_case("reuse", binary, bytes, sizeof(bytes), NONE, RETURNS_BYTES, 1);
    }
    unlink(binary);
    unlink(empty);
    return ok && measure_sizes() ? EXIT_SUCCESS : EXIT_FAILURE;
}
