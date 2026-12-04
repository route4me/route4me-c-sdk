#define _POSIX_C_SOURCE 200809L
#include <curl/curl.h>
#include <route4me.h>
#include <inttypes.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

int cursor_study_make(char *url, size_t capacity, json_object *params);
#ifdef CURSOR_COUNTERS
void cursor_reset(void);
int cursor_report(const char *name, int calls, int fields);
#endif
enum shape { ZERO, ONE, THREE, SPARSE, FULL, TEXT, STRICT };
struct workload { const char *name, *endpoint, *query; int fields; };
#define WWW "https://www.route4me.com/"
#define GPS "route_id=R7&lat=12.5&lng=-45.25"
#define DEVICE "&device_type=iphone&device_guid=GPS7&device_timestamp=2014-06-14%2017%3A43%3A35"
static const struct workload workloads[] = {
    {"zero", WWW "api.v4/address_book.php", "", 0},
    {"one", WWW "api.v4/address_book.php", "?api_key=offline", 1},
    {"three", WWW "api.v4/route.php", "?api_key=offline&route_id=R7&route_path_output=Points", 3},
    {"gps-sparse", WWW "track/set.php", "?" GPS DEVICE "&api_key=offline", 7},
    {"gps-full", WWW "track/set.php", "?" GPS "&course=1&speed=12" DEVICE "&member_id=1&format=csv&api_key=offline", 11},
    {"text", WWW "api.v4/route.php", "?empty=&reserved=A%2FB%26D&quoted=R\\\"7&label=caf\xc3\xa9", 4},
    {"strict", "https://telematics.route4me.com/api/vendors.php", "?api_key=offline", 0}
};
static enum shape shape;
static char url_buffer[2048], expected[2048], key[]="offline";
static size_t prefix_bytes, transfers;
static json_object *fields;
static const char *wire_url, *wire_body, *reply;
static long post;
static int verify_wire;
static curl_write_callback writer;
static void *context;
#define CHECK(x) do { if(!(x)) { fprintf(stderr,"cursor %s line %d: %s\n",workloads[shape].name,__LINE__,#x); exit(1); } } while(0)

static void add(const char *name, json_object *value)
{
    CHECK(value && json_object_object_add(fields,name,value)==0);
}
static void configure(enum shape selected, int builder)
{
    shape=selected; fields=json_object_new_object(); CHECK(fields);
    const struct workload *w=&workloads[shape];
    prefix_bytes=strlen(w->endpoint);
    CHECK(snprintf(expected,sizeof(expected),"%s%s",w->endpoint,w->query)>0);
    if(shape==ONE || shape==THREE) add("api_key",json_object_new_string(key));
    if(shape==THREE) {
        add("route_id",json_object_new_string("R7"));
        add("route_path_output",json_object_new_string("Points"));
    }
    if(shape==SPARSE || shape==FULL) {
        add("route_id",json_object_new_string("R7"));
        add("lat",json_object_new_double(12.5));
        add("lng",json_object_new_double(-45.25));
        if(shape==FULL) {
            add("course",json_object_new_int(1)); add("speed",json_object_new_int(12));
        }
        add("device_type",json_object_new_string("iphone"));
        add("device_guid",json_object_new_string("GPS7"));
        add("device_timestamp",json_object_new_string("2014-06-14%2017%3A43%3A35"));
        if(shape==FULL) {
            add("member_id",json_object_new_int(1)); add("format",json_object_new_string("csv"));
        }
        if(builder) add("api_key",json_object_new_string(key));
    }
    if(shape==TEXT) {
        add("empty",json_object_new_string("")); add("reserved",json_object_new_string("A%2FB%26D"));
        add("quoted",json_object_new_string("R\"7")); add("label",json_object_new_string("caf\xc3\xa9"));
    }
}

CURLcode __wrap_curl_easy_setopt(CURL *handle, CURLoption opt, ...)
{
    (void)handle;
    va_list args; va_start(args,opt);
    switch(opt) {
        case CURLOPT_URL: wire_url=va_arg(args,const char *); break;
        case CURLOPT_POST: post=va_arg(args,long); break;
        case CURLOPT_POSTFIELDS: wire_body=va_arg(args,const char *); break;
        case CURLOPT_HTTPHEADER: CHECK(va_arg(args,struct curl_slist *)==NULL); break;
        case CURLOPT_CUSTOMREQUEST: case CURLOPT_MIMEPOST: CHECK(0); break;
        case CURLOPT_WRITEFUNCTION: writer=va_arg(args,curl_write_callback); break;
        case CURLOPT_WRITEDATA: context=va_arg(args,void *); break;
        default: break;
    }
    va_end(args); return CURLE_OK;
}
CURLcode __wrap_curl_easy_perform(CURL *handle)
{
    (void)handle; ++transfers;
    if(verify_wire) {
        CHECK(wire_url && !strcmp(wire_url,expected));
        if(shape==SPARSE || shape==FULL) CHECK(post==1 && wire_body && !strcmp(wire_body,"{}"));
        else CHECK(!post && !wire_body);
    }
    size_t size=strlen(reply); CHECK(writer && writer((char *)reply,1,size,context)==size);
    return CURLE_OK;
}

static int execute(int builder)
{
    if(builder) {
        memcpy(url_buffer,workloads[shape].endpoint,prefix_bytes+1);
        return cursor_study_make(url_buffer,sizeof(url_buffer),fields);
    }
    post=0; wire_url=wire_body=NULL;
    switch(shape) {
        case ONE: return get_all_address_book_contacts(NULL);
        case THREE: return get_route_path_points("R7","Points");
        case SPARSE: case FULL: return set_gps(fields);
        case STRICT: return get_telematics_vendors(NULL);
        default: abort();
    }
}

static int flag(json_object *obj)
{
    json_object *v=NULL; CHECK(obj && json_object_object_get_ex(obj,"ok",&v));
    return json_object_get_boolean(v);
}
static void verify(int builder)
{
    verify_wire=1; transfers=0; reply="{\"ok\":true}";
    CHECK(execute(builder)==0);
    if(builder) {
        CHECK(!transfers && !strcmp(url_buffer,expected));
    } else {
        CHECK(transfers==1 && getRawResponse() && !strcmp(getRawResponse(),reply) && flag(getJSONResponse()));
        json_object *held=json_object_get(getJSONResponse());
        reply="{\"ok\":false}"; CHECK(execute(0)==0 && transfers==2);
        CHECK(!strcmp(getRawResponse(),reply) && !flag(getJSONResponse()) && flag(held));
        json_object_put(held);
        if(shape==SPARSE || shape==FULL) {
            json_object *id=NULL, *api=NULL;
            CHECK(json_object_object_get_ex(fields,"route_id",&id) && !strcmp(json_object_get_string(id),"R7"));
            CHECK(json_object_object_get_ex(fields,"api_key",&api) && !strcmp(json_object_get_string(api),key));
            CHECK(json_object_object_length(fields)==workloads[shape].fields);
        }
    }
    verify_wire=0; reply="{\"ok\":true}";
}

#ifdef CURSOR_COUNTERS
static void counted(enum shape selected, int builder)
{
    configure(selected,builder);
    verify_wire=0; reply="{\"ok\":true}";
    char label[64];
    snprintf(label,sizeof(label),"%s-%s",builder?"builder":"request",workloads[shape].name);
    cursor_reset();
    int result=execute(builder);
    int metrics=cursor_report(label,shape==STRICT?0:1,workloads[shape].fields);
    CHECK(result==0 && metrics==0);
    verify(builder);
    json_object_put(fields);
}
#else
static uint64_t ns(clockid_t clock)
{
    struct timespec t; CHECK(clock_gettime(clock,&t)==0);
    return (uint64_t)t.tv_sec*UINT64_C(1000000000)+(uint64_t)t.tv_nsec;
}
#endif

int main(int argc,char **argv)
{
    init(key,0);
#ifdef CURSOR_COUNTERS
    CHECK(argc==2 && !strcmp(argv[1],"--counts"));
    for(int op=ZERO;op<=STRICT;++op) {
        if(op!=ZERO && op!=TEXT) counted((enum shape)op,0);
        if(op!=STRICT) counted((enum shape)op,1);
    }
#else
    CHECK(argc==4);
    int builder=!strcmp(argv[1],"--builder"); CHECK(builder || !strcmp(argv[1],"--timing"));
    int op=0; while(op<=STRICT && strcmp(argv[2],workloads[op].name)) ++op;
    CHECK(op<=STRICT && (builder?op!=STRICT:(op!=ZERO && op!=TEXT)));
    char *end; unsigned long iterations=strtoul(argv[3],&end,10); CHECK(*argv[3] && !*end && iterations>0);
    configure((enum shape)op,builder); reply="{\"ok\":true}";
    uint64_t cpu=ns(CLOCK_PROCESS_CPUTIME_ID),start=ns(CLOCK_MONOTONIC);
    CHECK(execute(builder)==0);
    uint64_t first=ns(CLOCK_MONOTONIC)-start,first_cpu=ns(CLOCK_PROCESS_CPUTIME_ID)-cpu;
    cpu=ns(CLOCK_PROCESS_CPUTIME_ID); start=ns(CLOCK_MONOTONIC);
    for(unsigned long i=0;i<iterations;++i) CHECK(execute(builder)==0);
    uint64_t elapsed=ns(CLOCK_MONOTONIC)-start,elapsed_cpu=ns(CLOCK_PROCESS_CPUTIME_ID)-cpu;
    verify(builder); json_object_put(fields);
    printf("CURSOR_TIMING case=%s scope=%s iterations=%lu first_ns=%" PRIu64 " first_cpu_ns=%" PRIu64
           " elapsed_ns=%" PRIu64 " elapsed_cpu_ns=%" PRIu64 "\n",workloads[shape].name,
           builder?"builder":"request",iterations,first,first_cpu,elapsed,elapsed_cpu);
#endif
    cleanUp(); CHECK(!getRawResponse() && !getJSONResponse());
    return 0;
}
