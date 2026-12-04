#define _POSIX_C_SOURCE 200809L
#include <curl/curl.h>
#include <route4me.h>
#include <inttypes.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static const char *family, *label, *base, *wire_url, *wire_body, *note_text;
static size_t n, split, offset, chunk, tail, slot, calls, sent_body, sent_url, returned, callbacks;
static size_t input_bytes, note_length, accepted_space, parse_end, indexed, mime_bytes;
static int checking, post, is_note, is_route, invalid;
static json_object *records, *params, **groups;
static char **gold, *origin, *input, *records_snapshot;
static curl_write_callback writer;
static curl_mime *form;
static void *context;
#define CHECK(x) do { if (!(x)) { fprintf(stderr,"control %s line %d: %s\n",label?label:"setup",__LINE__,#x); exit(1); } } while(0)

static uint64_t ns(clockid_t id)
{
    struct timespec t;
    CHECK(clock_gettime(id,&t)==0);
    return (uint64_t)t.tv_sec*UINT64_C(1000000000)+(uint64_t)t.tv_nsec;
}

#ifdef CONTROL_COUNTS
static int active;
static struct allocated { void *p; size_t bytes; } ledger[32];
static size_t live, peak, mallocs, callocs, resizes, releases, requested;
static struct allocated *find(void *p)
{
    for(size_t i=0;i<32;++i) if(ledger[i].p==p) return &ledger[i];
    return NULL;
}
static void record(struct allocated *old,void *p,size_t bytes)
{
    if(!p) return;
    if(!old) old=find(NULL);
    CHECK(old); live-=old->bytes; old->p=p; old->bytes=bytes; live+=bytes;
    if(live>peak) peak=live;
}
void *__real_malloc(size_t); void *__real_calloc(size_t,size_t); void *__real_realloc(void *,size_t); void __real_free(void *);
void *__wrap_malloc(size_t size) {
    void *p=__real_malloc(size);
    if(active){++mallocs; requested+=size; record(NULL,p,size);}
    return p;
}
void *__wrap_calloc(size_t num,size_t size) {
    void *p=__real_calloc(num,size);
    if(active){++callocs; requested+=num*size; record(NULL,p,num*size);}
    return p;
}
void *__wrap_realloc(void *ptr,size_t bytes) {
    struct allocated *old=ptr?find(ptr):NULL;
    void *p=__real_realloc(ptr,bytes);
    if(active || old){ ++resizes; requested+=bytes; record(old,p,bytes); }
    return p;
}
void __wrap_free(void *p) {
    struct allocated *old=p?find(p):NULL;
    if(active) ++releases;
    if(old){ live-=old->bytes; *old=(struct allocated){0}; }
    __real_free(p);
}
size_t __real_json_tokener_get_parse_end(json_tokener *);
size_t __wrap_json_tokener_get_parse_end(json_tokener *tok)
{
    size_t end=__real_json_tokener_get_parse_end(tok);
    if(active && is_note) {
        parse_end=end;
        size_t i=end;
        while(i<input_bytes && (input[i]==' ' || input[i]=='\t' || input[i]=='\r' || input[i]=='\n')) ++i;
        accepted_space+=i-end;
    }
    return end;
}
json_object *__real_json_object_array_get_idx(const json_object *,size_t);
json_object *__wrap_json_object_array_get_idx(const json_object *o,size_t i)
{
    if(active) ++indexed;
    return __real_json_object_array_get_idx(o,i);
}
CURLcode __real_curl_mime_data(curl_mimepart *,const char *,size_t);
CURLcode __wrap_curl_mime_data(curl_mimepart *part,const char *data,size_t length)
{
    if(active && is_note) {
        CHECK(length==note_length && !memcmp(data,note_text,note_length)); mime_bytes+=length;
    }
    return __real_curl_mime_data(part,data,length);
}
#endif

CURLcode __wrap_curl_easy_setopt(CURL *handle,CURLoption opt,...)
{
    (void)handle; va_list a; va_start(a,opt);
    switch(opt) {
        case CURLOPT_URL: wire_url=va_arg(a,const char *);break;
        case CURLOPT_POSTFIELDS: wire_body=va_arg(a,const char *);break;
        case CURLOPT_POST: post=(int)va_arg(a,long);break;
        case CURLOPT_MIMEPOST: form=va_arg(a,curl_mime *);break;
        case CURLOPT_HTTPHEADER: CHECK(!va_arg(a,struct curl_slist *));break;
        case CURLOPT_WRITEFUNCTION: writer=va_arg(a,curl_write_callback);break;
        case CURLOPT_WRITEDATA: context=va_arg(a,void *);break;
        case CURLOPT_CUSTOMREQUEST: CHECK(0);break;
        default: break;
    }
    va_end(a); return CURLE_OK;
}
CURLcode __wrap_curl_easy_perform(CURL *handle)
{
    (void)handle;
    if(checking) {
        CHECK(wire_url && !strcmp(wire_url,base));
        if(is_route) CHECK(post==1 && wire_body && !strcmp(wire_body,gold[slot]) && !form);
        else if(is_note) CHECK(post==1 && form && !wire_body);
        else CHECK(!post && !form && !wire_body);
        sent_url+=strlen(wire_url);
        if(wire_body) sent_body+=strlen(wire_body);
    }
    const char *bytes=(is_note||is_route)?"{\"ok\":true}":input;
    size_t size=(is_note||is_route)?11:input_bytes;
    for(size_t pos=0;pos<size;) {
        size_t take=chunk && chunk<size-pos?chunk:size-pos;
        CHECK(writer && writer((char *)bytes+pos,1,take,context)==take);
        ++callbacks; pos+=take;
    }
    ++calls; returned+=size; return CURLE_OK;
}

static void member(json_object *parent,const char *key,json_object *value)
{
    CHECK(value && !json_object_object_add(parent,key,value));
}
static void prepare_route(int nested)
{
    CHECK(split && n%split==0 && split<=128);
    base="https://www.route4me.com/api.v4/optimization_problem.php?api_key=offline";
    records=json_object_new_array(); params=json_object_new_object(); CHECK(records && params);
    member(params,"route_name",json_object_new_string("Offline comparison"));
    for(size_t i=0;i<n;++i) {
        char name[32]; snprintf(name,sizeof(name),"Stop %zu",i/2);
        json_object *point=json_object_new_object(); CHECK(point);
        member(point,"address",json_object_new_string(name));
        member(point,"lat",json_object_new_double(40.25)); member(point,"lng",json_object_new_double(-73.75));
        if(nested) {
            json_object *custom=json_object_new_object(); CHECK(custom);
            member(custom,"pair",json_object_new_int64((int64_t)(i/2)));
            member(custom,"zone",json_object_new_string("north"));
            member(point,"custom_data",custom);
        }
        CHECK(!json_object_array_add(records,point));
    }
    groups=calloc(split,sizeof(*groups)); gold=calloc(split,sizeof(*gold)); CHECK(groups && gold);
    records_snapshot=strdup(json_object_to_json_string(records)); CHECK(records_snapshot);
    for(size_t j=0;j<split;++j) {
        groups[j]=json_object_new_array(); CHECK(groups[j]);
        for(size_t i=0;i<n/split;++i) CHECK(!json_object_array_add(groups[j],
            json_object_get(json_object_array_get_idx(records,j*(n/split)+i))));
        json_object *envelope=json_object_new_object(); CHECK(envelope);
        member(envelope,"addresses",json_object_get(groups[j])); member(envelope,"parameters",json_object_get(params));
        gold[j]=strdup(json_object_to_json_string(envelope)); CHECK(gold[j]);
        input_bytes+=strlen(gold[j]); json_object_put(envelope);
    }
}
static void prepare_bytes(void)
{
    static const char head[]="{\"pad\":\"";
    const size_t prefix=sizeof(head)-1; CHECK(n>=prefix+2 && offset<64);
    void *aligned=NULL; CHECK(!posix_memalign(&aligned,64,n+offset+1));
    origin=aligned; input=origin+offset; CHECK((uintptr_t)input%64==offset);
    memcpy(input,head,prefix); memset(input+prefix,'x',n-prefix-2); memcpy(input+n-2,"\"}",3);
    input_bytes=n; base="https://telematics.route4me.com/api/vendors.php?api_key=offline";
}
static void prepare_note(int pattern)
{
    const char *head="{\"strNoteContents\":\""; size_t prefix=strlen(head);
    input_bytes=prefix+n+2+tail+(size_t)invalid;
    void *aligned=NULL; CHECK(offset<64 && !posix_memalign(&aligned,64,input_bytes+offset+1));
    origin=aligned; input=origin+offset; CHECK((uintptr_t)input%64==offset);
    memcpy(input,head,prefix); note_text=input+prefix; note_length=n; memset(input+prefix,'x',n);
    memcpy(input+prefix+n,"\"}",2);
    for(size_t i=0;i<tail;++i) input[prefix+n+2+i]=pattern?" \t\r\n"[i%4]:' ';
    if(invalid) input[input_bytes-1]='!';
    input[input_bytes]=0;
    base="https://www.route4me.com/actions/addRouteNotes.php?api_key=offline&route_id=route&address_id=destination&dev_lat=40.25&dev_lng=-73.75&device_type=web";
}
static void invoke(void)
{
    struct MapPoint point={40.25,-73.75};
    for(slot=0;slot<(is_route?split:1);++slot) {
        post=0; wire_url=wire_body=NULL; form=NULL; writer=NULL; context=NULL;
        int rc=is_route?run_optimization(groups[slot],params):is_note?
            add_route_notes("route","destination",NULL,"web",&point,input):get_telematics_vendors(NULL);
        CHECK(rc==(invalid?ERR_PARAM:0));
    }
}
static void verify(void)
{
    checking=1; calls=callbacks=returned=sent_body=sent_url=0;
    invoke();
    CHECK(calls==(invalid?0:is_route?split:1));
    if(!invalid) {
        CHECK(getRawResponse() && !strcmp(getRawResponse(),is_note||is_route?"{\"ok\":true}":input));
        CHECK(json_object_is_type(getJSONResponse(),json_type_object));
    }
    if(is_route) {
        CHECK(sent_body==input_bytes && json_object_array_length(records)==n &&
              !strcmp(records_snapshot,json_object_to_json_string(records)));
        for(size_t j=0;j<split;++j) for(size_t i=0;i<n/split;++i)
            CHECK(json_object_array_get_idx(groups[j],i)==json_object_array_get_idx(records,j*(n/split)+i));
    }
    checking=0;
}
int main(int argc,char **argv)
{
    CHECK(argc==11); family=argv[2]; label=argv[3];
    n=strtoul(argv[4],NULL,10); split=strtoul(argv[5],NULL,10); offset=strtoul(argv[6],NULL,10);
    chunk=strtoul(argv[7],NULL,10); tail=strtoul(argv[8],NULL,10); int pattern=atoi(argv[9]);
    size_t repeats=strtoul(argv[10],NULL,10); CHECK(n<=65537 && tail<=4096 && repeats);
    is_route=!strcmp(family,"route"); is_note=!strcmp(family,"note");
    invalid=is_note && strstr(label,"invalid")!=NULL;
    uint64_t setup=ns(CLOCK_MONOTONIC);
    if(is_route) prepare_route(pattern); else if(is_note) prepare_note(pattern); else { CHECK(!strcmp(family,"bytes")); prepare_bytes(); }
    setup=ns(CLOCK_MONOTONIC)-setup;
    char key[]="offline"; init(key,0);
#ifdef CONTROL_COUNTS
    CHECK(!strcmp(argv[1],"--counts"));
    checking=1; active=1; invoke(); active=0; checking=0;
    CHECK(calls==(invalid?0:is_route?split:1));
    printf("CONTROL_COUNT case=%s family=%s n=%zu calls=%zu url_bytes=%zu request_body_bytes=%zu response_copy_bytes=%zu "
           "callbacks=%zu input_bytes=%zu input_mod64=%zu published_mod64=%zu note_tail=%zu parse_end=%zu sdk_space_span=%zu mime_bytes=%zu "
           "sdk_indexes=%zu mallocs=%zu callocs=%zu reallocs=%zu free_calls=%zu requested_bytes=%zu peak_direct_bytes=%zu published_direct_bytes=%zu\n",
           label,family,n,calls,sent_url,sent_body,returned,callbacks,input_bytes,input?(size_t)((uintptr_t)input%64):0,
           getRawResponse()?(size_t)((uintptr_t)getRawResponse()%64):0,tail,parse_end,accepted_space,mime_bytes,indexed,mallocs,callocs,resizes,releases,requested,peak,live);
#else
    CHECK(!strcmp(argv[1],"--timing"));
    uint64_t cpu=ns(CLOCK_PROCESS_CPUTIME_ID),start=ns(CLOCK_MONOTONIC);
    invoke();
    uint64_t first=ns(CLOCK_MONOTONIC)-start,first_cpu=ns(CLOCK_PROCESS_CPUTIME_ID)-cpu;
    cpu=ns(CLOCK_PROCESS_CPUTIME_ID); start=ns(CLOCK_MONOTONIC);
    for(size_t i=0;i<repeats;++i) invoke();
    uint64_t wall=ns(CLOCK_MONOTONIC)-start, used=ns(CLOCK_PROCESS_CPUTIME_ID)-cpu;
    printf("CONTROL_TIMING case=%s family=%s n=%zu iterations=%zu input_bytes=%zu setup_ns=%" PRIu64 " first_ns=%" PRIu64
           " first_cpu_ns=%" PRIu64 " elapsed_ns=%" PRIu64 " cpu_ns=%" PRIu64 "\n",
           label,family,n,repeats,input_bytes,setup,first,first_cpu,wall,used);
#endif
    verify();
    json_object *held=json_object_get(getJSONResponse());
    cleanUp(); CHECK(!getRawResponse() && !getJSONResponse());
    if(!invalid) CHECK(json_object_is_type(held,json_type_object));
    json_object_put(held);
#ifdef CONTROL_COUNTS
    CHECK(!live);
#endif
    if(is_route) {
        for(size_t j=0;j<split;++j){json_object_put(groups[j]);free(gold[j]);}
        free(groups);free(gold);json_object_put(records);json_object_put(params);
    }
    free(records_snapshot); free(origin); return 0;
}
