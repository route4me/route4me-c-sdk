#define _POSIX_C_SOURCE 200809L
#include <route4me.h>
#include <curl/curl.h>
#include <inttypes.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define CHECK(test) do { if (!(test)) { fprintf(stderr, "Benchmark check failed at line %d: %s\n", __LINE__, #test); exit(1); } } while (0)

enum workload { CONTROL, SMALL_GET, JSON_PATCH, MULTIPART, FRAGMENTED, WORKLOADS };
static const char *const names[] = {"control", "get", "json-patch", "multipart", "fragmented-get"};
static const char vehicle_body[] = "{\"vehicle_name\":\"unit-1\"}";
static const char success_body[] = "{\"ok\":true}\n";
static char large_body[16385];
static enum workload selected;
static const char *body;
static size_t body_size, piece, transfers;
static int checking;
static int mime_names, mime_data;
static volatile int noop;
#ifdef SDK_BENCHMARK_ALLOCATIONS
void benchmark_reset_counts(void);
void benchmark_print_counts(const char *);
#endif
static struct {
    const char *url, *verb, *payload;
    struct curl_slist *headers;
    curl_mime *mime;
    long post;
    curl_write_callback write;
    void *data;
} wire;

static uint64_t nanoseconds(clockid_t clock) {
    struct timespec t;
    CHECK(clock_gettime(clock, &t) == 0);
    return (uint64_t)t.tv_sec * UINT64_C(1000000000) + (uint64_t)t.tv_nsec;
}

void __real_curl_easy_reset(CURL *);
void __wrap_curl_easy_reset(CURL *handle) {
    __real_curl_easy_reset(handle);
    memset(&wire, 0, sizeof(wire));
}

CURLcode __real_curl_easy_setopt(CURL *, CURLoption, ...);
CURLcode __wrap_curl_easy_setopt(CURL *handle, CURLoption option, ...) {
    va_list args;
    va_start(args, option);
    CURLcode rc;
#define SET(field,type) do { wire.field = va_arg(args,type); rc = __real_curl_easy_setopt(handle,option,wire.field); } while (0)
    switch (option) {
        case CURLOPT_URL: SET(url,const char *); break;
        case CURLOPT_CUSTOMREQUEST: SET(verb,const char *); break;
        case CURLOPT_POSTFIELDS: SET(payload,const char *); break;
        case CURLOPT_HTTPHEADER: SET(headers,struct curl_slist *); break;
        case CURLOPT_MIMEPOST: SET(mime,curl_mime *); break;
        case CURLOPT_WRITEFUNCTION: SET(write,curl_write_callback); break;
        case CURLOPT_WRITEDATA: SET(data,void *); break;
        case CURLOPT_POST: SET(post,long); break;
        case CURLOPT_USERAGENT: rc = __real_curl_easy_setopt(handle,option,va_arg(args,const char *)); break;
        default: fprintf(stderr, "Unexpected option %d\n", (int)option); exit(1);
    }
#undef SET
    va_end(args);
    return rc;
}

CURLcode __real_curl_mime_name(curl_mimepart *, const char *);
CURLcode __wrap_curl_mime_name(curl_mimepart *part, const char *name) {
    if (checking) {
        CHECK(selected == MULTIPART && !strcmp(name, "recipient_email"));
        ++mime_names;
    }
    return __real_curl_mime_name(part, name);
}

CURLcode __real_curl_mime_data(curl_mimepart *, const char *, size_t);
CURLcode __wrap_curl_mime_data(curl_mimepart *part, const char *value, size_t length) {
    if (checking) {
        const char email[] = "team@example.invalid";
        size_t bytes = length == CURL_ZERO_TERMINATED ? strlen(value) : length;
        CHECK(selected == MULTIPART && bytes == sizeof(email)-1 && !memcmp(value, email, bytes));
        ++mime_data;
    }
    return __real_curl_mime_data(part, value, length);
}

CURLcode __wrap_curl_easy_perform(CURL *handle) {
    (void)handle;
    ++transfers;
    if (checking) {
        if (selected == JSON_PATCH) {
            CHECK(!strcmp(wire.url, "https://wh.route4me.com/modules/api/v5.0/vehicles/unit?api_key=offline"));
            CHECK(wire.verb && !strcmp(wire.verb,"PATCH") && wire.payload && !strcmp(wire.payload,vehicle_body));
            CHECK(wire.headers && !strcmp(wire.headers->data,"Content-Type: application/json"));
        } else if (selected == MULTIPART) {
            CHECK(!strcmp(wire.url, "https://www.route4me.com/actions/route/share_route.php?api_key=offline&route_id=route&format=json"));
            CHECK(wire.post && wire.mime && !wire.payload);
        } else {
            CHECK(!strcmp(wire.url, "https://oa.route4me.com/api/v1/vendors?api_key=offline"));
            CHECK(!wire.verb && !wire.post && !wire.mime && !wire.payload);
            CHECK(wire.headers && !wire.headers->next && !strcmp(wire.headers->data, "Accept: application/json"));
        }
    }
    for (size_t offset = 0; offset < body_size; ) {
        size_t n = body_size - offset;
        if (n > piece) n = piece;
        CHECK(wire.write((char *)body + offset, 1, n, wire.data) == n);
        offset += n;
    }
    return CURLE_OK;
}

static int call(void) {
    switch (selected) {
        case CONTROL: return noop;
        case SMALL_GET: case FRAGMENTED: return get_oa_vendors();
        case JSON_PATCH: return update_vehicle_v5("unit",vehicle_body);
        case MULTIPART: return share_routes("route","team@example.invalid","json");
        default: abort();
    }
}

static void check_view(void) {
    struct response_data r = getCurrentResponse();
    CHECK(r.m_raw_resp == getRawResponse() && r.m_json_resp == getJSONResponse());
    CHECK(r.m_err_code == getErrorCode() && r.m_err_msg == getErrorMessage());
    if (selected == CONTROL) {
        CHECK(!r.m_raw_resp && !r.m_json_resp);
        return;
    }
    CHECK(!r.m_err_code && !r.m_err_msg && r.m_raw_resp && !memcmp(r.m_raw_resp,body,body_size+1));
    json_object *value;
    CHECK(r.m_json_resp && json_object_object_get_ex(r.m_json_resp, "ok", &value) && json_object_get_boolean(value));
}

int main(int argc, char **argv) {
    CHECK(argc <= 2);
    checking = argc == 2 && !strcmp(argv[1],"--check");
    CHECK(argc == 1 || checking);
    const char prefix[] = "{\"ok\":true,\"pad\":\"";
    memcpy(large_body,prefix,sizeof(prefix)-1);
    memset(large_body+sizeof(prefix)-1,'x',sizeof(large_body)-sizeof(prefix)-2);
    memcpy(large_body+sizeof(large_body)-3,"\"}",3);

    for (selected = CONTROL; selected < WORKLOADS; ++selected) {
        body = selected == FRAGMENTED ? large_body : success_body;
        body_size = strlen(body);
        piece = selected == FRAGMENTED ? 257 : body_size;
        transfers = 0;
        mime_names = mime_data = 0;
        int count = checking ? 1 : selected == FRAGMENTED ? 128 : 2048;
#ifdef SDK_BENCHMARK_ALLOCATIONS
        benchmark_reset_counts();
#endif
        init("offline",0);
        uint64_t wall = nanoseconds(CLOCK_MONOTONIC);
        CHECK(call() == 0);
        uint64_t first = nanoseconds(CLOCK_MONOTONIC) - wall;
        check_view();
        json_object *held = json_object_get(getJSONResponse());
        wall = nanoseconds(CLOCK_MONOTONIC);
        uint64_t cpu = nanoseconds(CLOCK_PROCESS_CPUTIME_ID);
        for (int i = 0; i < count; ++i) CHECK(call() == 0);
        uint64_t used = nanoseconds(CLOCK_PROCESS_CPUTIME_ID) - cpu;
        uint64_t elapsed = nanoseconds(CLOCK_MONOTONIC) - wall;
        check_view();
        CHECK(transfers == (selected == CONTROL ? 0u : (size_t)count+1));
        if (checking && selected == MULTIPART)
            CHECK(mime_names == count + 1 && mime_data == count + 1);
        cleanUp();
        CHECK(!getRawResponse() && !getJSONResponse() && !getErrorMessage() && getErrorCode()==0);
        if (held) {
            json_object *ok;
            CHECK(json_object_object_get_ex(held,"ok",&ok) && json_object_get_boolean(ok));
            json_object_put(held);
        }
#ifdef SDK_BENCHMARK_ALLOCATIONS
        benchmark_print_counts(names[selected]);
#endif
        if (!checking)
            printf("%s %d %" PRIu64 " %.2f %.2f\n",names[selected],count,first,(double)elapsed/count,(double)used/count);
    }
    if (checking) {
        selected = SMALL_GET;
        transfers = 0;
        init("offline", 0);
        CHECK(update_vehicle_v5(NULL, "{}") == ERR_PARAM && transfers == 0);
        body = "malformed";
        body_size = piece = strlen(body);
        CHECK(call() == ERR_JSON && transfers == 1);
        CHECK(getErrorCode() == ERR_JSON && getErrorMessage() && !strcmp(getRawResponse(), body));
        CHECK(!getJSONResponse());
        cleanUp();
    }
    return 0;
}
