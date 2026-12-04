#include <json-c/json.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

size_t __real_strlen(const char *);
char *__real_strcat(char *, const char *);
char *__real_strncat(char *, const char *, size_t);
void *__real_malloc(size_t);
void *__real_calloc(size_t, size_t);
void *__real_realloc(void *, size_t);
void __real_free(void *);
const char *__real_json_object_to_json_string(json_object *);

static char *active;
static size_t calls, fields, scans, appended, allocations, frees;
void cursor_reset(void)
{
    active = NULL;
    calls = fields = scans = appended = allocations = frees = 0;
}
static size_t prefix;
void cursor_enter(char *url)
{
    active = url;
    prefix = __real_strlen(url);
    ++calls;
}
void cursor_leave(char *url)
{
    active = NULL;
    appended += __real_strlen(url) - prefix;
}
char *__wrap_strcat(char *dst, const char *src)
{
    if (active && dst == active)
        scans += __real_strlen(dst);
    return __real_strcat(dst, src);
}
char *__wrap_strncat(char *dst, const char *src, size_t n)
{
    if (active && dst == active)
        scans += __real_strlen(dst);
    return __real_strncat(dst, src, n);
}
size_t __wrap_strlen(const char *s)
{
    size_t n = __real_strlen(s);
    if (active && s == active) scans += n;
    return n;
}
const char *__wrap_json_object_to_json_string(json_object *v)
{
    if (active) ++fields;
    return __real_json_object_to_json_string(v);
}
void *__wrap_malloc(size_t n)
{
    if (active) ++allocations;
    return __real_malloc(n);
}
void *__wrap_calloc(size_t n, size_t m)
{
    if (active) ++allocations;
    return __real_calloc(n, m);
}
void *__wrap_realloc(void *p, size_t n)
{
    if (active) ++allocations;
    return __real_realloc(p, n);
}
void __wrap_free(void *p)
{
    if (active) ++frees;
    __real_free(p);
}
int cursor_report(const char *name, int expected_calls, int expected_fields)
{
    printf("CURSOR_COUNTS case=%s calls=%zu fields=%zu existing_prefix_bytes_examined=%zu "
           "existing_prefix_bytes_copied=0 appended_bytes=%zu direct_allocations=%zu direct_frees=%zu\n",
           name, calls, fields, scans, appended, allocations, frees);
    return calls != (size_t)expected_calls || fields != (size_t)expected_fields ||
           allocations || frees || (expected_fields == 0 && (scans || appended));
}
