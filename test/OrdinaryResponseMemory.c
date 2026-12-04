#define _POSIX_C_SOURCE 200809L
#include <curl/curl.h>
#include <route4me.h>
#include <errno.h>
#include <inttypes.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef ORDINARY_RSS
#include <malloc.h>
#include <sys/resource.h>
#endif

enum { KIB=1024, MIB=1024*KIB, BIG=4195328 };
struct Scenario { const char *name; bool put; size_t final_bytes, final_chunk, first_bytes, first_chunk; };
static const struct Scenario cases[] = {
    {"small",false,64,64,0,0}, {"one-16k",false,16*KIB,16*KIB,0,0},
    {"fragment-16k",false,16*KIB,64,0,0}, {"below",false,262207,4096,0,0},
    {"boundary",false,262208,4096,0,0}, {"above",false,262209,4096,0,0},
    {"large-boundary",false,BIG,4096,0,0}, {"large-one",false,BIG,BIG,0,0},
    {"replace",false,BIG,4096,0,0}, {"redirect-large",true,MIB,4096,64,64},
    {"empty-body",false,0,1,0,0}, {"empty-array",false,2,2,0,0}, {"singleton",false,3,3,0,0},
    {"irregular",false,16*KIB,0,0,0}
};
static const struct Scenario *scenario;
static char *first, *final, *large_source, small_source[65], redirect_url[]="https://offline.invalid/result";
static size_t available;
static curl_write_callback writer;
static void *writer_data;
static const char *url,*method,*payload;
static unsigned leg;
static bool mismatch;
static const struct Scenario *by_name(const char *name)
{
    for(size_t i=0;i<sizeof(cases)/sizeof(cases[0]);++i) if(!strcmp(name,cases[i].name)) return &cases[i];
    return NULL;
}
#define REQUIRE(x) do { if (!(x)) { fprintf(stderr,"ordinary response (%s) line %d: %s\n",scenario?scenario->name:"setup",__LINE__,#x); abort(); } } while(0)
static void make_json(char *buffer, size_t length, int tag)
{
    int prefix = snprintf(buffer, length, "{\"tag\":%d,\"pad\":\"", tag);
    if (prefix < 0 || (size_t)prefix + 2 > length)
        abort();
    memset(buffer + prefix, 'x', length - (size_t)prefix - 2);
    memcpy(buffer + length - 2, "\"}", 3);
}

static void prepare(const struct Scenario *selected, int tag)
{
    scenario=selected;
    if(selected->final_bytes<=64) final=small_source;
    else {
        if(available<selected->final_bytes+1) {
            large_source=realloc(large_source,selected->final_bytes+1); REQUIRE(large_source);
            available=selected->final_bytes+1;
        }
        final=large_source;
    }
    if(!selected->final_bytes) final[0]='\0';
    else if(selected->final_bytes==2) strcpy(final,"[]");
    else if(selected->final_bytes==3) strcpy(final,"[1]");
    else make_json(final,selected->final_bytes,tag);
    if(selected->first_bytes) {
        if(!first) first=malloc(65);
        REQUIRE(first && selected->first_bytes==64);
        make_json(first,64,1);
    }
}
static void release_fixtures(void)
{
    free(large_source); free(first); available=0; large_source=first=final=NULL;
}

static bool has_tag(json_object *object, int tag)
{
    json_object *value = NULL;
    return object && json_object_object_get_ex(object, "tag", &value) &&
           json_object_get_int(value) == tag;
}
#ifdef ORDINARY_RSS
static bool snapshot_receipt;
static const char *rss_case;
static void observe(const char *phase)
{
    struct rusage usage;
    struct mallinfo2 info=mallinfo2();
    REQUIRE(getrusage(RUSAGE_SELF,&usage)==0);
    FILE *fp=fopen("/proc/self/smaps_rollup","r"); REQUIRE(fp);
    char line[256]; long rss=-1;
    while(fgets(line,sizeof(line),fp)) if(sscanf(line,"Rss: %ld kB",&rss)==1) break;
    REQUIRE(fclose(fp)==0 && rss>=0);
    printf("ORDINARY_RSS case=%s phase=%s rss_kib=%ld peak_rss_kib=%ld arena_inuse=%zu arena_free=%zu mmap_bytes=%zu\n",
        rss_case,phase,rss,usage.ru_maxrss,(size_t)info.uordblks,(size_t)info.fordblks,(size_t)info.hblkhd);
}
#endif

#ifdef RESPONSE_COUNTERS
enum Mode { NATIVE, MOVE, REFUSE };
enum Fault { NO_FAULT, FAIL_SECOND_GROWTH, INTERRUPT_SECOND };
static enum Mode mode;
static enum Fault fault;
static bool injected,in_write;
static unsigned completed;
static size_t next_id,incoming_capacity,leg_capacity[2];
static struct Allocation { void *ptr; size_t bytes,id; } slots[3], *incoming;
static struct Stats { size_t live,peak,realloc_calls,growths,shrinks,refusals,modeled_copy,modeled_shrink_copy,modeled_peak,next_leg_peak[2],native_shrink_moves,modeled_shrink_overlap; } stats;
static struct Allocation *find_ptr(const void *ptr)
{
    for (size_t i = 0; i < sizeof(slots)/sizeof(slots[0]); ++i)
        if (slots[i].ptr == ptr)
            return &slots[i];
    return NULL;
}

static bool still_live(size_t id)
{
    for (size_t i = 0; i < sizeof(slots)/sizeof(slots[0]); ++i)
        if (slots[i].ptr && slots[i].id == id)
            return true;
    return false;
}

void *__real_realloc(void *,size_t);
void __real_free(void *);
void *__wrap_realloc(void *ptr, size_t bytes)
{
    struct Allocation *old = ptr ? find_ptr(ptr) : NULL;
    if (!old && !(in_write && !ptr))
        return __real_realloc(ptr, bytes);

    struct Allocation *slot = old ? old : find_ptr(NULL);
    if (!slot || bytes == 0)
        abort();
    size_t previous = slot->bytes;
    bool shrink = bytes < previous;
    ++stats.realloc_calls;
    if (shrink) ++stats.shrinks;
    else ++stats.growths;
    if ((shrink && mode == REFUSE) ||
        (in_write && leg == 2 && completed && fault == FAIL_SECOND_GROWTH && bytes > previous)) {
        ++stats.refusals;
        injected = true;
        return NULL;
    }

    uintptr_t previous_address = (uintptr_t)ptr;
    void *replacement;
    if (mode == MOVE) {
        replacement = malloc(bytes);
        if (replacement) {
            size_t transient = stats.live + bytes;
            if (transient > stats.modeled_peak)
                stats.modeled_peak = transient;
            if (shrink && transient > stats.modeled_shrink_overlap)
                stats.modeled_shrink_overlap = transient;
            if (old) {
                size_t copied = previous < bytes ? previous : bytes;
                memcpy(replacement, ptr, copied);
                stats.modeled_copy += copied;
                if (shrink)
                    stats.modeled_shrink_copy += copied;
                __real_free(ptr);
            }
        }
    } else {
        replacement = __real_realloc(ptr, bytes);
    }
    if (replacement) {
        if (mode == NATIVE && shrink && (uintptr_t)replacement != previous_address)
            ++stats.native_shrink_moves;
        if (!old)
            slot->id = ++next_id;
        slot->ptr = replacement;
        slot->bytes = bytes;
        stats.live = stats.live - previous + bytes;
        if (stats.live > stats.peak)
            stats.peak = stats.live;
        if (leg && leg <= 2 && stats.live > stats.next_leg_peak[leg - 1])
            stats.next_leg_peak[leg - 1] = stats.live;
        if (in_write) {
            incoming_capacity = bytes;
            incoming = slot;
        }
    }
    return replacement;
}

void __wrap_free(void *ptr)
{
    struct Allocation *slot=ptr?find_ptr(ptr):NULL;
    if(slot) {
        if(slot==incoming) incoming=NULL;
        stats.live-=slot->bytes;
        *slot=(struct Allocation){0};
    }
    __real_free(ptr);
}
#endif

CURLcode __wrap_curl_easy_setopt(CURL *handle, CURLoption option, ...)
{
    (void)handle;
    va_list args;
    va_start(args, option);
    switch (option) {
        case CURLOPT_URL: url = va_arg(args, const char *); break;
        case CURLOPT_CUSTOMREQUEST: method = va_arg(args, const char *); break;
        case CURLOPT_POSTFIELDS: payload = va_arg(args, const char *); break;
        case CURLOPT_WRITEFUNCTION: writer = va_arg(args, curl_write_callback); break;
        case CURLOPT_WRITEDATA: writer_data = va_arg(args, void *); break;
        default: break;
    }
    va_end(args);
    return CURLE_OK;
}

CURLcode __wrap_curl_easy_getinfo(CURL *handle, CURLINFO info, ...)
{
    (void)handle;
    va_list args;
    va_start(args, info);
    if (info == CURLINFO_REDIRECT_URL)
        *va_arg(args, char **) = scenario->first_bytes && leg == 1 ? redirect_url : NULL;
    else if (info == CURLINFO_RESPONSE_CODE)
        *va_arg(args, long *) = scenario->first_bytes && leg == 1 ? 303L : 200L;
    va_end(args);
    return CURLE_OK;
}

CURLcode __wrap_curl_easy_perform(CURL *handle)
{
    (void)handle;
    ++leg;
    bool first_leg = scenario->first_bytes && leg == 1;
    size_t bytes = first_leg ? scenario->first_bytes : scenario->final_bytes;
    size_t chunk = first_leg ? scenario->first_chunk : scenario->final_chunk;
    char *source = first_leg ? first : final;
    if (leg > (scenario->first_bytes ? 2u : 1u) || !writer || !writer_data || !url)
        abort();
    if (leg == 1) {
        const char *expected = scenario->put ?
            "https://api.route4me.com/api.v4/address.php?route_destination_id=17&route_id=offline-id&api_key=offline" :
            "https://telematics.route4me.com/api/vendors.php?api_key=offline";
        if (strcmp(url, expected) || (scenario->put ? !method || strcmp(method, "PUT") ||
            !payload || strcmp(payload, "{}") : method || payload))
            mismatch = true;
    } else if (strcmp(url, redirect_url) || method) {
        mismatch = true;
    }
#ifdef RESPONSE_COUNTERS
    completed = 0;
    if (stats.live > stats.next_leg_peak[leg - 1])
        stats.next_leg_peak[leg - 1] = stats.live;
#endif
    size_t block = 0;
    const size_t irregular[] = {7, 1024, 31, 4096};
    for (size_t offset = 0; offset < bytes;) {
        size_t step = chunk ? chunk : irregular[block++ % 4];
        size_t n = bytes - offset < step ? bytes - offset : step;
#ifdef RESPONSE_COUNTERS
        if (leg == 2 && completed && fault == INTERRUPT_SECOND) {
            injected = true;
            return CURLE_PARTIAL_FILE;
        }
        in_write = true;
#endif
        size_t accepted = writer(source + offset, 1, n, writer_data);
#ifdef RESPONSE_COUNTERS
        in_write = false;
#endif
        if (accepted != n) {
#ifdef RESPONSE_COUNTERS
            if (leg == 2 && completed && injected && fault == FAIL_SECOND_GROWTH)
                return CURLE_WRITE_ERROR;
#endif
            abort();
        }
        offset += n;
#ifdef RESPONSE_COUNTERS
        ++completed;
#endif
    }
#ifdef RESPONSE_COUNTERS
    leg_capacity[leg - 1] = incoming_capacity;

#endif
#ifdef ORDINARY_RSS
    if(snapshot_receipt) { snapshot_receipt=false; observe("receipt"); }
#endif
    return CURLE_OK;
}

static int request(void)
{
    leg = 0;
    url = method = payload = NULL;
    writer = NULL;
    writer_data = NULL;
    mismatch = false;
#ifdef RESPONSE_COUNTERS
    incoming_capacity = 0;
    incoming = NULL;
    leg_capacity[0] = leg_capacity[1] = 0;
#endif
    int result = scenario->put ? update_route_destination_address("offline-id", 17, "{}") : get_telematics_vendors(NULL);
    return result;
}

static bool raw_matches(void)
{
    const char *raw = getRawResponse();
    return !mismatch && raw && leg == (scenario->first_bytes ? 2u : 1u) &&
           !strcmp(raw, final);
}

#ifdef RESPONSE_COUNTERS
static void reset_stats(void)
{
    size_t existing = stats.live;
    stats = (struct Stats){.live = existing, .peak = existing};
}

static void study(const struct Scenario *selected,bool candidate,enum Mode selected_mode)
{
    char key[]="offline";
    mode=selected_mode; fault=NO_FAULT; injected=false;
    init(key,0);
    prepare(&cases[0],7);
    REQUIRE(request()==0 && raw_matches() && has_tag(getJSONResponse(),7));
    struct Allocation *old=find_ptr(getRawResponse()); REQUIRE(old);
    size_t prior=old->id;
    reset_stats(); prepare(selected,2);
    REQUIRE(request()==0 && raw_matches() && has_tag(getJSONResponse(),2) && !still_live(prior));
    size_t capacity=leg_capacity[leg-1],used=selected->final_bytes+1;
    REQUIRE(capacity>=used);
    bool eligible=candidate && !selected->put && capacity-used>=65536 && capacity-used>=used/2+used%2;
    REQUIRE(stats.shrinks==(size_t)eligible && stats.refusals==(size_t)(eligible&&mode==REFUSE));
    struct Allocation *published=find_ptr(getRawResponse()); REQUIRE(published);
    size_t cap=published->bytes,id=published->id;
    REQUIRE(cap==(eligible&&mode!=REFUSE?used:capacity) && cap==stats.live);
    struct Stats saved=stats;
    json_object *held=json_object_get(getJSONResponse()); REQUIRE(has_tag(held,2));
    prepare(&cases[0],3);
    size_t replaced=0;
    for(int i=0;i<16;++i) {
        REQUIRE(request()==0 && raw_matches() && has_tag(getJSONResponse(),3) && has_tag(held,2));
        if(i==0) replaced=stats.live;
    }
    REQUIRE(!still_live(id) && replaced==65 && stats.live==65);
    cleanUp(); REQUIRE(!stats.live && !getRawResponse() && !getJSONResponse() && has_tag(held,2));
    json_object_put(held);
    printf("ORDINARY_CAPACITY case=%s mode=%s size=%zu receipt=%zu publication=%zu idle=%zu replacement=%zu "
           "after16=65 after_cleanup=%zu peak_live=%zu growths=%zu shrinks=%zu refusals=%zu native_shrink_moves=%zu "
           "forced_copy_bytes=%zu forced_shrink_copy=%zu forced_shrink_overlap=%zu modeled_peak=%zu\n",
        selected->name,mode==NATIVE?"native":mode==MOVE?"move":"refuse",selected->final_bytes,capacity,cap,cap,replaced,
        stats.live,saved.peak,saved.growths,saved.shrinks,saved.refusals,saved.native_shrink_moves,
        saved.modeled_copy,saved.modeled_shrink_copy,saved.modeled_shrink_overlap,saved.modeled_peak);
}
static void recovery(enum Fault kind)
{
    char key[] = "offline";
    mode = NATIVE;
    fault = NO_FAULT;
    injected = false;
    init(key, 0);
    prepare(&cases[0], 7);
    REQUIRE(request() == 0 && raw_matches() && has_tag(getJSONResponse(), 7));
    char *original = getRawResponse();
    size_t prior_live = stats.live;
    reset_stats();
    prepare(by_name("redirect-large"), 2);
    fault = kind;
    REQUIRE(request() == ERR_CURL_RESP && injected && !mismatch && leg == 2 && completed > 0);
    REQUIRE(getRawResponse() == original && has_tag(getJSONResponse(), 7) && stats.live == prior_live);
    fault = NO_FAULT;
    REQUIRE(request() == 0 && raw_matches() && has_tag(getJSONResponse(), 2));
    cleanUp();
    REQUIRE(stats.live == 0);
    printf("RESPONSE_RECOVERY case=redirect-large fault=%s after_cleanup=%zu\n",
           kind == FAIL_SECOND_GROWTH ? "second-growth" : "second-interrupt", stats.live);
}

static void edge_cases(void)
{
    char key[]="offline"; mode=NATIVE; fault=NO_FAULT; init(key,0);
    prepare(by_name("empty-body"),0); REQUIRE(request()==ERR_CURL_EMPTY && !getRawResponse());
    prepare(by_name("empty-array"),0); REQUIRE(request()==0 && raw_matches() && json_object_array_length(getJSONResponse())==0);
    prepare(by_name("singleton"),0); REQUIRE(request()==0 && raw_matches() && json_object_array_length(getJSONResponse())==1);
    reset_stats(); prepare(by_name("boundary"),0); final[scenario->final_bytes-1]='!';
    REQUIRE(request()==ERR_JSON && raw_matches() && !getJSONResponse() && !stats.shrinks);
    prepare(&cases[0],4); REQUIRE(request()==0 && has_tag(getJSONResponse(),4));
    cleanUp(); REQUIRE(!stats.live);
    puts("ORDINARY_EDGES empty=ok empty_array=ok singleton=ok malformed=ok reuse=ok");
}
int main(int argc,char **argv)
{
    REQUIRE(argc==2 && (!strcmp(argv[1],"--baseline") || !strcmp(argv[1],"--candidate")));
    bool candidate=!strcmp(argv[1],"--candidate");
    for(size_t i=0;i<9;++i) { study(&cases[i],candidate,NATIVE); study(&cases[i],candidate,MOVE); }
    study(by_name("irregular"),candidate,NATIVE);
    study(by_name("irregular"),candidate,MOVE);
    if(candidate) study(by_name("large-boundary"),true,REFUSE);
    edge_cases(); recovery(FAIL_SECOND_GROWTH); recovery(INTERRUPT_SECOND);
    release_fixtures(); return 0;
}
#else
#ifdef ORDINARY_RSS
int main(int argc,char **argv)
{
    REQUIRE(argc==3 && !strcmp(argv[1],"--rss"));
    const struct Scenario *selected=by_name(argv[2]); REQUIRE(selected && selected->final_bytes>=64 && !selected->put);
    rss_case=selected->name;
    char key[]="offline"; init(key,0); observe("init");
    prepare(selected,2); observe("fixture"); snapshot_receipt=true;
    REQUIRE(request()==0 && raw_matches() && has_tag(getJSONResponse(),2)); observe("publication");
    json_object *held=json_object_get(getJSONResponse());
    const struct timespec pause={0,100000000};
    REQUIRE(nanosleep(&pause,NULL)==0); observe("idle");
    prepare(&cases[0],3);
    for(int i=0;i<16;++i) {
        REQUIRE(request()==0 && raw_matches() && has_tag(getJSONResponse(),3) && has_tag(held,2));
        if(i==0) observe("replacement");
    }
    observe("after16");
    cleanUp(); REQUIRE(!getRawResponse() && !getJSONResponse() && has_tag(held,2)); observe("cleanup");
    json_object_put(held); release_fixtures(); observe("release");
    malloc_trim(0); observe("diagnostic-trim");
    return 0;
}
#else
static uint64_t now_ns(clockid_t clock)
{
    struct timespec time; REQUIRE(clock_gettime(clock,&time)==0);
    return (uint64_t)time.tv_sec*UINT64_C(1000000000)+(uint64_t)time.tv_nsec;
}
static void batch(const struct Scenario *selected,bool replace)
{
    scenario=selected; final=selected->final_bytes<=64?small_source:large_source;
    REQUIRE(request()==0 && !mismatch);
    if(replace) {
        scenario=&cases[0]; final=small_source;
        for(unsigned i=0;i<16;++i) REQUIRE(request()==0 && !mismatch);
    }
}
int main(int argc,char **argv)
{
    REQUIRE(argc==4 && !strcmp(argv[1],"--timing"));
    const struct Scenario *selected=by_name(argv[2]); REQUIRE(selected && selected->final_bytes>=64 && !selected->put);
    char *end; errno=0; unsigned long n=strtoul(argv[3],&end,10);
    REQUIRE(*argv[3]>='0' && *argv[3]<='9' && !*end && errno!=ERANGE && n>0);
    prepare(&cases[0],3); prepare(selected,2);
    bool replace=!strcmp(selected->name,"replace");
    char key[]="offline"; init(key,0);
    uint64_t cpu=now_ns(CLOCK_PROCESS_CPUTIME_ID),start=now_ns(CLOCK_MONOTONIC);
    batch(selected,replace);
    uint64_t first_ns=now_ns(CLOCK_MONOTONIC)-start,first_cpu=now_ns(CLOCK_PROCESS_CPUTIME_ID)-cpu;
    REQUIRE(raw_matches() && has_tag(getJSONResponse(),replace?3:2));
    cpu=now_ns(CLOCK_PROCESS_CPUTIME_ID); start=now_ns(CLOCK_MONOTONIC);
    for(unsigned long i=0;i<n;++i) batch(selected,replace);
    uint64_t elapsed=now_ns(CLOCK_MONOTONIC)-start,elapsed_cpu=now_ns(CLOCK_PROCESS_CPUTIME_ID)-cpu;
    REQUIRE(raw_matches() && has_tag(getJSONResponse(),replace?3:2)); cleanUp(); release_fixtures();
    printf("ORDINARY_TIMING case=%s iterations=%lu first_ns=%" PRIu64 " elapsed_ns=%" PRIu64
           " first_cpu_ns=%" PRIu64 " elapsed_cpu_ns=%" PRIu64 "\n",selected->name,n,first_ns,elapsed,first_cpu,elapsed_cpu);
    return 0;
}
#endif
#endif
