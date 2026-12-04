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

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "failed at %d: %s\n", __LINE__, #x); exit(1); } } while (0)
static curl_write_callback callback;
static void *callback_data;
static unsigned calls;

static uint64_t now(clockid_t clock)
{
    struct timespec t;
    CHECK(clock_gettime(clock, &t) == 0);
    return (uint64_t)t.tv_sec * 1000000000 + (uint64_t)t.tv_nsec;
}

CURLcode __real_curl_easy_setopt(CURL *, CURLoption, ...);
CURLcode __wrap_curl_easy_setopt(CURL *handle, CURLoption option, ...)
{
    va_list args;
    va_start(args, option);
    CURLcode result;
    switch (option) {
        case CURLOPT_WRITEFUNCTION:
            callback = va_arg(args, curl_write_callback);
            result = __real_curl_easy_setopt(handle, option, callback);
            break;
        case CURLOPT_WRITEDATA:
            callback_data = va_arg(args, void *);
            result = __real_curl_easy_setopt(handle, option, callback_data);
            break;
        case CURLOPT_URL: case CURLOPT_USERAGENT:
            result = __real_curl_easy_setopt(handle, option, va_arg(args, const char *));
            break;
        case CURLOPT_POST:
            result = __real_curl_easy_setopt(handle, option, va_arg(args, long));
            break;
        case CURLOPT_MIMEPOST:
            result = __real_curl_easy_setopt(handle, option, va_arg(args, curl_mime *));
            break;
        default: abort();
    }
    va_end(args);
    return result;
}

CURLcode __wrap_curl_easy_perform(CURL *handle)
{
    (void)handle;
    char reply[] = "{\"ok\":true}\n";
    ++calls;
    CHECK(callback && callback(reply, 1, sizeof(reply) - 1, callback_data) == sizeof(reply) - 1);
    return CURLE_OK;
}

#ifdef ATTRIBUTION
enum stage { PARSE, RENDER, MIME, STAGES };
static uint64_t elapsed[STAGES], invoked[STAGES], part_bytes, rendered_bytes, scans, scan_bytes;
static uint64_t allocs, requested;
static const char *last_rendered;
static void record(enum stage stage, uint64_t time) {
    elapsed[stage] += now(CLOCK_MONOTONIC) - time;
    ++invoked[stage];
}
json_object *__real_json_tokener_parse_ex(struct json_tokener *, const char *, int);
json_object *__wrap_json_tokener_parse_ex(struct json_tokener *tok, const char *s, int n) {
    uint64_t t = now(CLOCK_MONOTONIC);
    json_object *out = __real_json_tokener_parse_ex(tok,s,n);
    record(PARSE, t);
    return out;
}
const char *__real_json_object_to_json_string_ext(json_object *, int);
const char *__wrap_json_object_to_json_string_ext(json_object *value, int flags) {
    uint64_t t = now(CLOCK_MONOTONIC);
    const char *s = __real_json_object_to_json_string_ext(value, flags);
    record(RENDER,t);
    last_rendered = s;
    return s;
}
const char *__real_json_object_to_json_string_length(json_object *, int, size_t *);
const char *__wrap_json_object_to_json_string_length(json_object *value, int flags, size_t *length) {
    uint64_t t = now(CLOCK_MONOTONIC);
    const char *s = __real_json_object_to_json_string_length(value, flags, length);
    record(RENDER,t);
    last_rendered = s;
    return s;
}
size_t __real_strlen(const char *);
size_t __wrap_strlen(const char *s) {
    size_t n = __real_strlen(s);
    if (s == last_rendered && last_rendered) {
        ++scans;
        scan_bytes += n;
    }
    return n;
}
CURLcode __real_curl_mime_data(curl_mimepart *, const char *, size_t);
CURLcode __wrap_curl_mime_data(curl_mimepart *part, const char *s, size_t n) {
    CHECK(n != CURL_ZERO_TERMINATED);
    uint64_t t = now(CLOCK_MONOTONIC);
    CURLcode ret = __real_curl_mime_data(part, s, n);
    record(MIME,t);
    part_bytes += n;
    if (last_rendered && s == last_rendered) rendered_bytes += n;
    last_rendered = NULL;
    return ret;
}
void *__real_malloc(size_t);
void *__wrap_malloc(size_t size) { ++allocs; requested += size; return __real_malloc(size); }
void *__real_calloc(size_t, size_t);
void *__wrap_calloc(size_t count, size_t size) { ++allocs; requested += count * size; return __real_calloc(count,size); }
void *__real_realloc(void *, size_t);
void *__wrap_realloc(void *ptr, size_t size) { ++allocs; requested += size; return __real_realloc(ptr,size); }
#endif

static char *make_data(const char *name) {
    if (!strcmp(name, "empty")) return strdup("{}");
    if (!strcmp(name, "text")) return strdup("{\"strNoteContents\":\"delivered \\u0000OK\"}");
    if (!strcmp(name, "scalars")) return strdup("{\"flag\":false,\"qty\":18446744073709551615,\"missing\":null,\"amount\":-0.0625}");
    size_t count = !strcmp(name, "nested-1k") ? 1024 : 65536;
    CHECK(count == 1024 || !strcmp(name,"nested-64k"));
    char *out = malloc(count + 160);
    CHECK(out);
    const char prefix[] = "{\"nested\":{\"id\":5,\"tags\":[\"";
    memcpy(out, prefix, sizeof(prefix) - 1);
    memset(out + sizeof(prefix) - 1, 'a', count);
    strcpy(out + sizeof(prefix) - 1 + count, "\",\"café\",\"x\\u0000y\",false]}}");
    return out;
}

int main(int argc, char **argv) {
    CHECK(argc == 3);
    unsigned repeat = (unsigned)strtoul(argv[2], NULL, 10);
    CHECK(repeat > 0);
    const char *name = argv[1];
    char *data = make_data(name);
    CHECK(data);
    const struct MapPoint point = {40.25,-73.75};
    init("offline",0);
    uint64_t wall = now(CLOCK_MONOTONIC);
    CHECK(add_route_notes("route","dest",NULL,"web",&point,data) == 0);
    uint64_t first = now(CLOCK_MONOTONIC) - wall;
    uint64_t cpu = now(CLOCK_PROCESS_CPUTIME_ID);
    wall = now(CLOCK_MONOTONIC);
    for (unsigned i = 0; i < repeat; ++i)
        CHECK(add_route_notes("route","dest",NULL,"web",&point,data) == 0);
    uint64_t used = now(CLOCK_MONOTONIC) - wall;
    uint64_t work = now(CLOCK_PROCESS_CPUTIME_ID) - cpu;
    CHECK(calls == repeat + 1 && getJSONResponse() && !strcmp(getRawResponse(),"{\"ok\":true}\n"));
#ifdef ATTRIBUTION
    printf("STAGES workload=%s calls=%u parse=%" PRIu64 "/%" PRIu64 " render=%" PRIu64 "/%" PRIu64
           " mime=%" PRIu64 "/%" PRIu64 " field_bytes=%" PRIu64 " rendered=%" PRIu64 " scans=%" PRIu64
           " scan_bytes=%" PRIu64 " allocations=%" PRIu64 " requested=%" PRIu64 "\n",
           name,calls,invoked[PARSE],elapsed[PARSE],invoked[RENDER],elapsed[RENDER],invoked[MIME],elapsed[MIME],
           part_bytes,rendered_bytes,scans,scan_bytes,allocs,requested);
#else
    printf("%s %u %" PRIu64 " %.2f %.2f\n",name,repeat,first,(double)used/repeat,(double)work/repeat);
#endif
    cleanUp();
    free(data);
    return 0;
}
