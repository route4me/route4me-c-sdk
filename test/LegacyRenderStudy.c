#define _POSIX_C_SOURCE 200809L
#include <curl/curl.h>
#include <route4me.h>
#include <inttypes.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static const char *kind, *wire, *url;
static size_t size, sends;
static bool strict, check_wire;
static curl_write_callback writer;
static void *context;
#define CHECK(x) do { if (!(x)) { fprintf(stderr,"legacy render (%s) line %d: %s\n",kind?kind:"setup",__LINE__,#x); exit(1); } } while(0)
static uint64_t ns(clockid_t clock)
{
    struct timespec t;
    CHECK(clock_gettime(clock,&t)==0);
    return (uint64_t)t.tv_sec*UINT64_C(1000000000)+(uint64_t)t.tv_nsec;
}
#ifdef RENDER_COUNTS
static bool active, publication;
static size_t parses, renders, rendered_bytes, mallocs, callocs, reallocs, frees;
static uint64_t parse_ns, render_ns;
json_object *__real_json_tokener_parse(const char *);
json_object *__wrap_json_tokener_parse(const char *s)
{
    if(!publication) return __real_json_tokener_parse(s);
    uint64_t start=ns(CLOCK_MONOTONIC);
    json_object *obj=__real_json_tokener_parse(s);
    parse_ns+=ns(CLOCK_MONOTONIC)-start; ++parses;
    return obj;
}
const char *__real_json_object_get_string(json_object *);
const char *__wrap_json_object_get_string(json_object *obj)
{
    if(!publication) return __real_json_object_get_string(obj);
    uint64_t start=ns(CLOCK_MONOTONIC);
    const char *out=__real_json_object_get_string(obj);
    render_ns+=ns(CLOCK_MONOTONIC)-start; ++renders;
    if(out) rendered_bytes+=strlen(out);
    return out;
}
void *__real_malloc(size_t);
void *__real_calloc(size_t,size_t);
void *__real_realloc(void *,size_t);
void __real_free(void *);
void *__wrap_malloc(size_t n) { if(active) ++mallocs; return __real_malloc(n); }
void *__wrap_calloc(size_t n,size_t k) { if(active) ++callocs; return __real_calloc(n,k); }
void *__wrap_realloc(void *p,size_t n) { if(active) ++reallocs; return __real_realloc(p,n); }
void __wrap_free(void *p) { if(active) ++frees; __real_free(p); }
#endif
CURLcode __wrap_curl_easy_setopt(CURL *handle,CURLoption opt,...)
{
    (void)handle;
    va_list args; va_start(args,opt);
    if(opt==CURLOPT_URL) url=va_arg(args,const char *);
    if(opt==CURLOPT_WRITEFUNCTION) writer=va_arg(args,curl_write_callback);
    if(opt==CURLOPT_WRITEDATA) context=va_arg(args,void *);
    if(opt==CURLOPT_CUSTOMREQUEST || opt==CURLOPT_POSTFIELDS || opt==CURLOPT_MIMEPOST || opt==CURLOPT_POST) CHECK(0);
    va_end(args);
    return CURLE_OK;
}
CURLcode __wrap_curl_easy_perform(CURL *handle)
{
    (void)handle;
    ++sends;
    if(check_wire) CHECK(url && !strcmp(url,strict?"https://telematics.route4me.com/api/vendors.php?api_key=offline":
        "https://www.route4me.com/api.v4/route.php?api_key=offline&route_id=offline-route&route_path_output=Points"));
    if(size) CHECK(writer && writer((char *)wire,1,size,context)==size);
#ifdef RENDER_COUNTS
    publication=active;
#endif
    return CURLE_OK;
}
static int request(void)
{
    int result=strict?get_telematics_vendors(NULL):get_route_path_points("offline-route","Points");
#ifdef RENDER_COUNTS
    publication=false;
#endif
    return result;
}
static void use(const char *body) { wire=body; size=strlen(body); }
static int expected(const char *body,json_object *parsed)
{
    if(!*body) return ERR_CURL_EMPTY;
    if(strict) return parsed?0:ERR_JSON;
    return !parsed || !strcmp(body,json_object_get_string(parsed))?ERR_JSON:0;
}
static void view(void)
{
    struct response_data r=getCurrentResponse();
    CHECK(r.m_raw_resp==getRawResponse() && r.m_json_resp==getJSONResponse());
    CHECK(r.m_err_code==getErrorCode() && r.m_err_msg==getErrorMessage());
}
static void verify(int result,json_object *reference)
{
    view(); CHECK(result==expected(wire,reference));
    if(size) {
        CHECK(getRawResponse() && !strcmp(getRawResponse(),wire));
        CHECK(reference?getJSONResponse() && json_object_equal(reference,getJSONResponse()):!getJSONResponse());
    }
    if(result) CHECK(getErrorCode()==result && getErrorMessage());
}
static char *make_wire(const char *shape,size_t n)
{
    if(!strcmp(shape,"string")) return strdup("\"value\"");
    if(!strcmp(shape,"leading-integer")) return strdup(" 42");
    if(!strcmp(shape,"null")) return strdup("null");
    if(!strcmp(shape,"malformed")) return strdup("broken");
    json_object *array=json_object_new_array(); CHECK(array);
    for(size_t i=0;i<n;++i) {
        json_object *row=json_object_new_object(); CHECK(row);
        CHECK(!json_object_object_add(row,"id",json_object_new_int64((int64_t)(i/2))) &&
              !json_object_object_add(row,"pos",json_object_new_int64((int64_t)i)) && !json_object_array_add(array,row));
    }
    json_object *root=array;
    if(strstr(shape,"object")) {
        root=json_object_new_object(); CHECK(root && !json_object_object_add(root,"results",array));
    }
    const char *text=strstr(shape,"exact")?json_object_to_json_string(root):json_object_to_json_string_ext(root,JSON_C_TO_STRING_PLAIN);
    bool prefixed=strstr(shape,"leading")!=NULL;
    char *out=malloc(strlen(text)+2); CHECK(out);
    if(prefixed) out[0]=' ';
    strcpy(out+prefixed,text); json_object_put(root); return out;
}
static void agreement(void)
{
    const char *cases[]={"[]","{}"," [ ]","\t{}","\r[2]","\n{\"v\":2}",
        "{\"v\":1}", "{ \"v\": 1 }", "[ 1, 2 ]", " 42","42","true"," null","null",
        "\"two words\""," \"spaced\"","\"A\\u0000B\""," 1.50", "/*note*/[1]", " /*note*/[1]",
        "['x',]", " [1]trailing", "/*[*/ true", "broken","\tbroken",""};
    check_wire=true;
    use(" [7]"); CHECK(request()==0);
    json_object *held=json_object_get(getJSONResponse());
    CHECK(held && json_object_get_int(json_object_array_get_idx(held,0))==7);
    for(size_t i=0;i<sizeof(cases)/sizeof(cases[0]);++i) {
        use(cases[i]); json_object *ref=json_tokener_parse(wire);
        const char *previous=getRawResponse(); json_object *before=getJSONResponse();
        int result=request(); verify(result,ref);
        if(!size) CHECK(getRawResponse()==previous && getJSONResponse()==before);
        printf("RENDER_OBS case=%zu rc=%d raw_bytes=%zu type=%d code=%d message=%s\n",i,result,
               getRawResponse()?strlen(getRawResponse()):0,(int)json_object_get_type(getJSONResponse()),getErrorCode(),
               getErrorMessage()?getErrorMessage():"none");
        json_object_put(ref);
    }
    cleanUp(); view(); CHECK(!getRawResponse() && !getJSONResponse() && !getErrorCode() && !getErrorMessage());
    CHECK(json_object_get_int(json_object_array_get_idx(held,0))==7); json_object_put(held);
}

int main(int argc,char **argv)
{
    CHECK(argc==5); kind=argv[2];
    size_t n=strtoul(argv[3],NULL,10), count=strtoul(argv[4],NULL,10); CHECK(n<=4096 && count>0);
    char key[]="offline"; init(key,0);
    if(!strcmp(kind,"agreement")) { agreement(); return 0; }
    strict=!strcmp(kind,"strict-leading-array");
    char *body=make_wire(kind,n); use(body);
    json_object *ref=json_tokener_parse(wire);
    int want=expected(wire,ref);
#ifdef RENDER_COUNTS
    bool candidate=!strcmp(argv[1],"--candidate");
    CHECK(candidate || !strcmp(argv[1],"--baseline"));
    active=check_wire=true;
    int result=request(); active=false;
    verify(result,ref);
    bool container=json_object_is_type(ref,json_type_array) || json_object_is_type(ref,json_type_object);
    size_t expect_render=!strict && ref && !(candidate && container && wire[0]==' ');
    CHECK(parses==(size_t)!strict && renders==expect_render && sends==1);
    printf("RENDER_COUNT case=%s n=%zu rc=%d wire_bytes=%zu parses=%zu renders=%zu rendered_bytes=%zu "
           "parse_ns=%" PRIu64 " render_ns=%" PRIu64 " mallocs=%zu callocs=%zu reallocs=%zu frees=%zu\n",
           kind,n,result,size,parses,renders,rendered_bytes,parse_ns,render_ns,mallocs,callocs,reallocs,frees);
#else
    CHECK(!strcmp(argv[1],"--timing"));
    uint64_t cpu=ns(CLOCK_PROCESS_CPUTIME_ID),start=ns(CLOCK_MONOTONIC);
    int result=request();
    uint64_t first=ns(CLOCK_MONOTONIC)-start, first_cpu=ns(CLOCK_PROCESS_CPUTIME_ID)-cpu;
    verify(result,ref);
    cpu=ns(CLOCK_PROCESS_CPUTIME_ID); start=ns(CLOCK_MONOTONIC);
    for(size_t i=0;i<count;++i) CHECK(request()==want);
    uint64_t elapsed=ns(CLOCK_MONOTONIC)-start, elapsed_cpu=ns(CLOCK_PROCESS_CPUTIME_ID)-cpu;
    CHECK(sends==count+1); check_wire=true; verify(request(),ref);
    printf("RENDER_TIMING case=%s n=%zu defect=valid iterations=%zu first_ns=%" PRIu64 " first_cpu_ns=%" PRIu64
           " elapsed_ns=%" PRIu64 " cpu_ns=%" PRIu64 "\n",kind,n,count,first,first_cpu,elapsed,elapsed_cpu);
#endif
    json_object *held=json_object_get(getJSONResponse());
    cleanUp(); CHECK(ref ? held && json_object_equal(held,ref) : !held);
    json_object_put(held); json_object_put(ref); free(body); return 0;
}
