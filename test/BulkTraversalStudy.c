#define _POSIX_C_SOURCE 200809L
#include <curl/curl.h>
#include <route4me.h>
#include <inttypes.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

enum family { IDS, ROUTE, RAW, GEOCODE, BYTES, FRAGMENTS };
static enum family family;
static const char *kind, *defect;
static size_t n, bad_index, response_bytes, chunk, sends, callbacks;
static json_object *items, *params;
static char *snapshot, *parameters_snapshot, *expected_body, *expected_url, *response, *geocodes;
static const char *wire_url, *wire_body, *method;
static struct curl_slist *headers;
static curl_write_callback writer;
static void *context;
static int checking, bad, expected_rc;
#define REQUIRE(condition) do { if (!(condition)) { fprintf(stderr, "Bulk %s %zu %s, line %d: %s\n", \
    kind ? kind : "setup", n, defect ? defect : "none", __LINE__, #condition); exit(1); } } while (0)

static uint64_t ns(clockid_t clock)
{
    struct timespec now;
    REQUIRE(clock_gettime(clock, &now) == 0);
    return (uint64_t)now.tv_sec * UINT64_C(1000000000) + (uint64_t)now.tv_nsec;
}

#ifdef BULK_COUNTS
static int active;
static size_t array_types, string_types, lengths, indexes, mallocs, callocs, reallocs, frees, serialized;
static uint64_t serializer_ns;
int __real_json_object_is_type(const json_object *, enum json_type);
int __wrap_json_object_is_type(const json_object *value, enum json_type type)
{
    if (active && type == json_type_array) ++array_types;
    if (active && type == json_type_string) ++string_types;
    return __real_json_object_is_type(value, type);
}
int __real_json_object_get_string_len(const json_object *);
int __wrap_json_object_get_string_len(const json_object *value)
{
    if (active) ++lengths;
    return __real_json_object_get_string_len(value);
}
json_object *__real_json_object_array_get_idx(const json_object *, size_t);
json_object *__wrap_json_object_array_get_idx(const json_object *obj, size_t index)
{
    if (active) ++indexes;
    return __real_json_object_array_get_idx(obj, index);
}
const char *__real_json_object_to_json_string(json_object *);
const char *__wrap_json_object_to_json_string(json_object *value)
{
    if (!active) return __real_json_object_to_json_string(value);
    uint64_t start = ns(CLOCK_MONOTONIC);
    const char *result = __real_json_object_to_json_string(value);
    serializer_ns += ns(CLOCK_MONOTONIC) - start;
    ++serialized;
    return result;
}
void *__real_malloc(size_t);
void *__real_calloc(size_t, size_t);
void *__real_realloc(void *, size_t);
void __real_free(void *);
void *__wrap_malloc(size_t size) { if (active) ++mallocs; return __real_malloc(size); }
void *__wrap_calloc(size_t count, size_t size) { if (active) ++callocs; return __real_calloc(count,size); }
void *__wrap_realloc(void *ptr, size_t size) { if (active) ++reallocs; return __real_realloc(ptr,size); }
void __wrap_free(void *ptr) { if (active) ++frees; __real_free(ptr); }
#endif

CURLcode __wrap_curl_easy_setopt(CURL *handle, CURLoption opt, ...)
{
    (void)handle;
    va_list args;
    va_start(args,opt);
    switch(opt) {
        case CURLOPT_URL: wire_url=va_arg(args,const char *); break;
        case CURLOPT_POST: if (va_arg(args,long)) method="POST"; break;
        case CURLOPT_CUSTOMREQUEST: method=va_arg(args,const char *); break;
        case CURLOPT_POSTFIELDS: wire_body=va_arg(args,const char *); break;
        case CURLOPT_HTTPHEADER: headers=va_arg(args,struct curl_slist *); break;
        case CURLOPT_WRITEFUNCTION: writer=va_arg(args,curl_write_callback); break;
        case CURLOPT_WRITEDATA: context=va_arg(args,void *); break;
        default: break;
    }
    va_end(args);
    return CURLE_OK;
}
CURLcode __wrap_curl_easy_perform(CURL *handle)
{
    (void)handle;
    ++sends;
    if (checking) {
        const char *verb = family==IDS ? "DELETE" : family==ROUTE || family==RAW || family==GEOCODE ? "POST" : "GET";
        REQUIRE(wire_url && !strcmp(wire_url, expected_url) && method && !strcmp(method,verb));
        REQUIRE(expected_body ? (wire_body && !strcmp(wire_body,expected_body)) : !wire_body);
        if (family==RAW) REQUIRE(wire_body==expected_body);
        if (family==IDS)
            REQUIRE(headers && headers->data && !headers->next && !strcmp(headers->data,"Content-Type: application/json"));
        else REQUIRE(!headers);
    }
    for (size_t offset=0; offset<response_bytes;) {
        size_t size = response_bytes-offset < chunk ? response_bytes-offset : chunk;
        REQUIRE(writer && writer(response+offset,1,size,context)==size);
        ++callbacks;
        offset+=size;
    }
    return CURLE_OK;
}

static char *copy_json(json_object *object)
{
    char *copy=strdup(json_object_to_json_string(object));
    REQUIRE(copy);
    return copy;
}

static json_object *id_at(size_t i)
{
    if (bad && i==bad_index) {
        if (!strncmp(defect,"null-",5)) return NULL;
        if (!strncmp(defect,"empty-",6)) return json_object_new_string("");
        if (!strncmp(defect,"int-",4)) return json_object_new_int(7);
        if (!strncmp(defect,"object-",7)) return json_object_new_object();
        REQUIRE(0);
    }
    switch(i%4) {
        case 0: case 3: return json_object_new_string("north");
        case 1: return json_object_new_string("A\" / M\xc3\xbcnchen");
        default: return json_object_new_string_len("A\0B",3);
    }
}

static void make_fixture(void)
{
    response=strdup("{\"ok\":true}");
    REQUIRE(response);
    chunk=SIZE_MAX;
    if (family==IDS || family==ROUTE || family==RAW) {
        items=json_object_new_array();
        params=json_object_new_object();
        REQUIRE(items && params);
        for(size_t i=0;i<n;++i) {
            json_object *item;
            if (family==IDS) item=id_at(i);
            else {
                item=json_object_new_object();
                REQUIRE(item && !json_object_object_add(item,"address",json_object_new_string(i%2?"Main":"Oak")) &&
                    !json_object_object_add(item,"sequence",json_object_new_int((int)i)));
            }
            REQUIRE(!json_object_array_add(items,item));
        }
        json_object *envelope=json_object_new_object();
        REQUIRE(envelope && !json_object_object_add(envelope,family==IDS?"address_ids":"addresses",json_object_get(items)));
        if(family!=IDS) REQUIRE(!json_object_object_add(envelope,"parameters",json_object_get(params)));
        expected_body=copy_json(envelope); json_object_put(envelope);
        snapshot=copy_json(items); parameters_snapshot=copy_json(params);
        expected_url=strdup(family==IDS ? "https://api.route4me.com/api.v4/address_book.php?api_key=offline" :
                              "https://www.route4me.com/api.v4/optimization_problem.php?api_key=offline");
        if(family==IDS && (!n || bad)) expected_rc=ERR_PARAM;
    } else if (family==GEOCODE) {
        REQUIRE(n<=64);
        geocodes=calloc(n*16+1,1); REQUIRE(geocodes);
        for(size_t i=0;i<n;++i) strcat(geocodes,i ? "%7COak%20St" : "Oak%20St");
        const char *prefix="https://www.route4me.com/api/geocoder.php?api_key=offline&addresses=";
        expected_url=malloc(strlen(prefix)+strlen(geocodes)+16); REQUIRE(expected_url);
        sprintf(expected_url,"%s%s&format=json",prefix,geocodes);
        expected_body=strdup("{}");
    } else {
        free(response);
        response=malloc(n+9); REQUIRE(response);
        memcpy(response,"{\"x\":\"",6); memset(response+6,'x',n); memcpy(response+6+n,"\"}",3);
        expected_url=strdup("https://telematics.route4me.com/api/vendors.php?api_key=offline");
        if (family==FRAGMENTS) chunk=4096;
    }
    REQUIRE(expected_url);
    response_bytes=strlen(response);
}

static int request(void)
{
    method="GET"; wire_url=wire_body=NULL; headers=NULL; writer=NULL; context=NULL;
    if (family==IDS) return remove_address_book_contacts_v4(items);
    if (family==ROUTE) return run_optimization(items,params);
    if (family==RAW) return add_optimization(expected_body);
    if (family==GEOCODE) return batch_geocoding(geocodes,"json");
    return get_telematics_vendors(NULL);
}

static void verify(void)
{
    checking=1;
    sends=callbacks=0;
    const char *old_raw=getRawResponse(); json_object *old_json=getJSONResponse();
    REQUIRE(request()==expected_rc && sends==(size_t)!expected_rc && !headers);
    if (expected_rc) REQUIRE(getRawResponse()==old_raw && getJSONResponse()==old_json);
    else REQUIRE(getRawResponse() && !strcmp(getRawResponse(),response) && getJSONResponse() &&
                 json_object_is_type(getJSONResponse(),json_type_object));
    if(items) REQUIRE(json_object_array_length(items)==n && !strcmp(json_object_to_json_string(items),snapshot) &&
                      !strcmp(json_object_to_json_string(params),parameters_snapshot));
    checking=0;
}

int main(int argc,char **argv)
{
    REQUIRE(argc==6);
    kind=argv[2]; n=strtoul(argv[3],NULL,10); size_t iterations=strtoul(argv[4],NULL,10); defect=argv[5];
    REQUIRE(n<=1048576 && iterations);
    if (!strcmp(kind,"ids")) family=IDS;
    else if(!strcmp(kind,"route")) family=ROUTE;
    else if(!strcmp(kind,"raw")) family=RAW;
    else if(!strcmp(kind,"geo")) family=GEOCODE;
    else if(!strcmp(kind,"bytes")) family=BYTES;
    else if(!strcmp(kind,"fragment")) family=FRAGMENTS;
    else REQUIRE(0);
    bad=strcmp(defect,"valid")!=0;
    if(bad) {
        REQUIRE(family==IDS && n>0);
        const char *pos=strchr(defect,'-'); REQUIRE(pos);
        bad_index=!strcmp(pos,"-first")?0:!strcmp(pos,"-middle")?n/2:n-1;
    }
    make_fixture();
    char key[]="offline"; init(key,0);
#ifdef BULK_COUNTS
    int baseline=!strcmp(argv[1],"--baseline");
    REQUIRE(baseline || !strcmp(argv[1],"--candidate"));
    checking=1; active=1;
    REQUIRE(request()==expected_rc);
    active=0; checking=0;
    size_t visited=family==IDS?(bad?bad_index+1:n):0;
    size_t old_lengths=visited-(bad && strncmp(defect,"empty-",6)!=0);
    if(family==IDS) {
        REQUIRE(array_types==1 && indexes==visited && string_types==(baseline?visited:0));
        REQUIRE(lengths==(baseline?old_lengths:visited));
    }
    printf("BULK_COUNT case=%s n=%zu defect=%s calls=%zu array_checks=%zu string_checks=%zu lengths=%zu indexes=%zu ",
           kind,n,defect,sends,array_types,string_types,lengths,indexes);
    printf("mallocs=%zu callocs=%zu reallocs=%zu frees=%zu json_writes=%zu json_write_ns=%" PRIu64
           " request_body_bytes=%zu url_bytes=%zu response_copy_bytes=%zu callbacks=%zu\n",mallocs,callocs,reallocs,frees,
           serialized,serializer_ns,sends && expected_body?strlen(expected_body):0,sends?strlen(expected_url):0,
           sends?response_bytes:0,callbacks);
    if (!expected_rc) {
        uint64_t start = ns(CLOCK_MONOTONIC);
        serializer_ns = 0;
        active = 1;
        for (int i=0;i<32;++i) REQUIRE(request()==0);
        active = 0;
        printf("BULK_PROFILE case=%s n=%zu calls=32 wall_ns=%" PRIu64 " json_wall_ns=%" PRIu64 "\n",
               kind,n,ns(CLOCK_MONOTONIC)-start,serializer_ns);
    }
#else
    REQUIRE(!strcmp(argv[1],"--timing"));
    uint64_t first=ns(CLOCK_MONOTONIC); REQUIRE(request()==expected_rc); first=ns(CLOCK_MONOTONIC)-first;
    uint64_t cpu=ns(CLOCK_PROCESS_CPUTIME_ID), start=ns(CLOCK_MONOTONIC);
    for(size_t i=0;i<iterations;++i) REQUIRE(request()==expected_rc);
    uint64_t elapsed=ns(CLOCK_MONOTONIC)-start; cpu=ns(CLOCK_PROCESS_CPUTIME_ID)-cpu;
    printf("BULK_TIMING case=%s n=%zu defect=%s iterations=%zu first_ns=%" PRIu64 " elapsed_ns=%" PRIu64 " cpu_ns=%" PRIu64 "\n",
           kind,n,defect,iterations,first,elapsed,cpu);
#endif
    verify();
    cleanUp();
    json_object_put(items); json_object_put(params);
    free(snapshot); free(parameters_snapshot); free(expected_body); free(expected_url); free(response); free(geocodes);
    return 0;
}
