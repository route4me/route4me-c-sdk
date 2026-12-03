#!/usr/bin/env bash
set -euo pipefail
prefix=$1
candidate_build=$2
scratch=$(mktemp -d)
baseline=3cf784d5d4501ff7b5691c91c74076a9c66822f0
git -c safe.directory="$PWD" fetch --quiet --depth=1 origin "$baseline"
mkdir "$scratch/source"
git -c safe.directory="$PWD" archive "$baseline" | tar -x -C "$scratch/source"
cmake -S "$scratch/source" -B "$scratch/baseline" -G Ninja -DCMAKE_C_COMPILER=gcc \
    -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$prefix" -DBUILD_TESTING=OFF
cmake --build "$scratch/baseline" --target route4me
cat > "$scratch/sample.c" <<'EOF'
#include <curl/curl.h>
#include <route4me.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

static curl_write_callback writer;
static void *context;
static char reply[] = "{\"data\":[]}";

CURLcode __wrap_curl_easy_setopt(CURL *handle, CURLoption opt, ...)
{
    (void)handle;
    va_list args;
    va_start(args, opt);
    if (opt == CURLOPT_WRITEFUNCTION) writer = va_arg(args, curl_write_callback);
    if (opt == CURLOPT_WRITEDATA) context = va_arg(args, void *);
    va_end(args);
    return CURLE_OK;
}

CURLcode __wrap_curl_easy_perform(CURL *handle)
{
    (void)handle;
    return writer && writer(reply, 1, sizeof(reply) - 1, context) == sizeof(reply) - 1 ?
           CURLE_OK : CURLE_WRITE_ERROR;
}

int main(int argc, char **argv)
{
    if (argc != 2) return EXIT_FAILURE;
    const int sizes[] = {0, 1, 4, 16, 64, 257};
    const int iterations[] = {4000, 4000, 2000, 1000, 512, 128};
    const char *values[] = {"", "North & East/%", "42", "caf\xc3\xa9"};
    char key[] = "offline";
    init(key, 0);
    for (size_t s = 0; s < sizeof(sizes) / sizeof(sizes[0]); ++s) {
        json_object *query = json_object_new_object();
        for (int i = 0; i < sizes[s]; ++i) {
            char name[24];
            snprintf(name, sizeof(name), "field_%d", i);
            json_object_object_add(query, name, json_object_new_string(values[i % 4]));
        }
        for (int warmup = 0; warmup < 8; ++warmup)
            if (get_route_data_table_page(ROUTE_DATA_TABLE_DEFAULT, query)) return EXIT_FAILURE;
        clock_t started = clock();
        for (int i = 0; i < iterations[s]; ++i)
            if (get_route_data_table_page(ROUTE_DATA_TABLE_DEFAULT, query)) return EXIT_FAILURE;
        clock_t stopped = clock();
        if (started == (clock_t)-1 || stopped == (clock_t)-1 || stopped <= started) return EXIT_FAILURE;
        printf("%s %d %.1f\n", argv[1], sizes[s],
               1e9 * (double)(stopped - started) / CLOCKS_PER_SEC / iterations[s]);
        json_object_put(query);
    }
    cleanUp();
    return EXIT_SUCCESS;
}
EOF
for variant in baseline candidate; do
    library="$candidate_build/lib/libroute4me.a"
    if [[ $variant == baseline ]]; then library="$scratch/baseline/lib/libroute4me.a"; fi
    gcc -std=c23 -O3 -DNDEBUG -Iinclude $(pkg-config --cflags libcurl json-c) "$scratch/sample.c" \
        "$library" -Wl,-rpath,"$prefix/lib" -Wl,--wrap=curl_easy_setopt,--wrap=curl_easy_perform $(pkg-config --libs libcurl json-c) \
        -o "$scratch/$variant-sample"
done
for sample in {1..9}; do
    order='baseline candidate'
    if ((sample % 2 == 0)); then order='candidate baseline'; fi
    for variant in $order; do "$scratch/$variant-sample" "$variant" >> "$scratch/results"; done
done
LC_ALL=C sort -k1,1 -k2,2n -k3,3n "$scratch/results" | awk '
{
    n = ++count[$1,$2]
    if (n == 1) lo[$1,$2]=$3
    if (n == 5) mid[$1,$2]=$3
    if (n == 9) hi[$1,$2]=$3
}
END {
    split("0 1 4 16 64 257", sizes, " ")
    for (i=1; i<=6; i++) {
        f=sizes[i]
        if (count["baseline",f] != 9 || count["candidate",f] != 9) exit 1
        printf "route_cpu fields=%d samples=9 baseline_ns_median=%.1f candidate_ns_median=%.1f baseline_range=%.1f..%.1f candidate_range=%.1f..%.1f\n", f,mid["baseline",f],mid["candidate",f],lo["baseline",f],hi["baseline",f],lo["candidate",f],hi["candidate",f]
    }
}'
