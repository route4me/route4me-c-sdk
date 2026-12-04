#define _POSIX_C_SOURCE 200809L
#include <curl/curl.h>
#include <inttypes.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static uint64_t ns(clockid_t id)
{
    struct timespec t;
    if (clock_gettime(id, &t)) abort();
    return (uint64_t)t.tv_sec * UINT64_C(1000000000) + (uint64_t)t.tv_nsec;
}

int main(int argc, char **argv)
{
    if (argc != 2) return EXIT_FAILURE;
    bool reuse = !strcmp(argv[1],"reuse"), construct = !strcmp(argv[1],"construct");
    if (!reuse && !construct && strcmp(argv[1],"fresh")) return EXIT_FAILURE;
    if (curl_global_init(CURL_GLOBAL_ALL) != CURLE_OK) return EXIT_FAILURE;
    CURL *h = curl_easy_init();
    if (!h) return EXIT_FAILURE;
    const int iterations = 30000;
    const char *value = "Content-Type: application/json";
    for (int batch = 0; batch < 2; ++batch) {
        uint64_t wall=ns(CLOCK_MONOTONIC), cpu=ns(CLOCK_PROCESS_CPUTIME_ID);
        struct curl_slist *shared = reuse ? curl_slist_append(NULL,value) : NULL;
        for (int i = 0; i < iterations; ++i) {
            struct curl_slist *headers = reuse ? shared : curl_slist_append(NULL,value);
            if (!headers) abort();
            if (!construct && (curl_easy_setopt(h,CURLOPT_HTTPHEADER,headers) != CURLE_OK ||
                               curl_easy_setopt(h,CURLOPT_HTTPHEADER,(struct curl_slist *)NULL) != CURLE_OK))
                abort();
            if (!reuse) curl_slist_free_all(headers);
        }
        if (reuse) curl_slist_free_all(shared);
        uint64_t elapsed=ns(CLOCK_MONOTONIC)-wall, used=ns(CLOCK_PROCESS_CPUTIME_ID)-cpu;
        if (batch) printf("MIXED_HEADER mode=%s n=%d wall_ns=%" PRIu64 " cpu_ns=%" PRIu64 "\n",
                          argv[1],iterations,elapsed,used);
    }
    curl_easy_cleanup(h);
    curl_global_cleanup();
    return EXIT_SUCCESS;
}
