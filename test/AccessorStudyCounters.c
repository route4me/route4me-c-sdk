#define _POSIX_C_SOURCE 200809L
#include <json-c/json.h>
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static int measuring;
static struct access_counts {
    size_t mallocs, callocs, reallocs, frees, requested, append_bytes, appends;
    size_t parse_ex, parse, get_string, indexes, lookups, integers, lengths, compares;
    uint64_t parse_ex_ns, parse_ns, get_string_ns;
} counts;

static uint64_t monotonic_ns(void)
{
    struct timespec t;
    if (clock_gettime(CLOCK_MONOTONIC, &t))
        abort();
    return (uint64_t)t.tv_sec * UINT64_C(1000000000) + (uint64_t)t.tv_nsec;
}

void access_reset(void)
{
    counts = (struct access_counts){0};
    measuring = 1;
}

/* The mock calls this only after the SDK callback accepts the supplied bytes. */
void access_payload_copy(size_t bytes)
{
    if (measuring) {
        ++counts.appends;
        counts.append_bytes += bytes;
    }
}

void *__real_malloc(size_t);
void *__real_calloc(size_t, size_t);
void *__real_realloc(void *, size_t);
void __real_free(void *);

void *__wrap_malloc(size_t size)
{
    if (measuring) {
        ++counts.mallocs;
        counts.requested += size;
    }
    return __real_malloc(size);
}

void *__wrap_calloc(size_t n, size_t size)
{
    if (measuring) {
        ++counts.callocs;
        if (n && size > SIZE_MAX / n)
            abort();
        counts.requested += n * size;
    }
    return __real_calloc(n, size);
}

void *__wrap_realloc(void *ptr, size_t size)
{
    if (measuring) {
        ++counts.reallocs;
        counts.requested += size;
    }
    return __real_realloc(ptr, size);
}

void __wrap_free(void *ptr)
{
    if (measuring) ++counts.frees;
    __real_free(ptr);
}

json_object *__real_json_tokener_parse_ex(json_tokener *, const char *, int);
json_object *__wrap_json_tokener_parse_ex(json_tokener *tokener, const char *str, int size)
{
    if (!measuring) return __real_json_tokener_parse_ex(tokener, str, size);
    ++counts.parse_ex;
    uint64_t start = monotonic_ns();
    json_object *result = __real_json_tokener_parse_ex(tokener, str, size);
    counts.parse_ex_ns += monotonic_ns() - start;
    return result;
}

json_object *__real_json_tokener_parse(const char *);
json_object *__wrap_json_tokener_parse(const char *str)
{
    if (!measuring) return __real_json_tokener_parse(str);
    ++counts.parse;
    uint64_t start = monotonic_ns();
    json_object *result = __real_json_tokener_parse(str);
    counts.parse_ns += monotonic_ns() - start;
    return result;
}

const char *__real_json_object_get_string(json_object *);
const char *__wrap_json_object_get_string(json_object *obj)
{
    if (!measuring) return __real_json_object_get_string(obj);
    ++counts.get_string;
    uint64_t start = monotonic_ns();
    const char *result = __real_json_object_get_string(obj);
    counts.get_string_ns += monotonic_ns() - start;
    return result;
}

json_object *__real_json_object_array_get_idx(const json_object *, size_t);
json_object *__wrap_json_object_array_get_idx(const json_object *obj, size_t index)
{
    if (measuring) ++counts.indexes;
    return __real_json_object_array_get_idx(obj, index);
}

json_bool __real_json_object_object_get_ex(const json_object *, const char *, json_object **);
json_bool __wrap_json_object_object_get_ex(const json_object *obj, const char *key, json_object **value)
{
    if (measuring) ++counts.lookups;
    return __real_json_object_object_get_ex(obj, key, value);
}

int32_t __real_json_object_get_int(const json_object *);
int32_t __wrap_json_object_get_int(const json_object *obj)
{
    if (measuring) ++counts.integers;
    return __real_json_object_get_int(obj);
}

size_t __real_strlen(const char *);
size_t __wrap_strlen(const char *str)
{
    if (measuring) ++counts.lengths;
    return __real_strlen(str);
}

int __real_strcmp(const char *, const char *);
int __wrap_strcmp(const char *left, const char *right)
{
    if (measuring) ++counts.compares;
    return __real_strcmp(left, right);
}

int access_report(const char *phase, const char *mode, size_t n)
{
    measuring = 0;
    printf("ACCESS_COUNTS phase=%s mode=%s n=%zu mallocs=%zu callocs=%zu reallocs=%zu frees=%zu "
           "requested_bytes=%zu appends=%zu append_bytes=%zu parse_ex=%zu parse=%zu get_string=%zu "
           "parse_ex_ns=%" PRIu64 " parse_ns=%" PRIu64 " get_string_ns=%" PRIu64
           " indexes=%zu lookups=%zu integers=%zu strlen_calls=%zu strcmp_calls=%zu\n",
           phase, mode, n, counts.mallocs, counts.callocs, counts.reallocs, counts.frees, counts.requested,
           counts.appends, counts.append_bytes, counts.parse_ex, counts.parse, counts.get_string,
           counts.parse_ex_ns, counts.parse_ns, counts.get_string_ns, counts.indexes, counts.lookups,
           counts.integers, counts.lengths, counts.compares);
    if (!strcmp(phase, "getters")) {
        return counts.mallocs || counts.callocs || counts.reallocs || counts.frees || counts.appends ||
               counts.parse_ex || counts.parse || counts.get_string || counts.indexes || counts.lookups || counts.integers;
    }
    if (!strcmp(phase, "publish")) {
        int legacy = !strcmp(mode, "legacy-get");
        return counts.parse != (size_t)legacy || counts.parse_ex != (size_t)!legacy ||
               counts.get_string != (size_t)legacy;
    }
    if (!strcmp(phase, "walk"))
        return counts.indexes != n || counts.lookups != 2*n || counts.integers != 2*n;
    return 0;
}
