#!/usr/bin/env bash
set -euo pipefail
prefix=${1:?dependency prefix}
candidate_build=${2:?candidate Release build}
export PATH="$prefix/bin:$PATH"
export PKG_CONFIG_PATH="$prefix/lib/pkgconfig${PKG_CONFIG_PATH:+:$PKG_CONFIG_PATH}"
baseline=dcac4046ac3315d0a9ce86de1b0a7f7f4154ad97
scratch=$(mktemp -d)
git -c safe.directory="$PWD" fetch --quiet --depth=1 origin "$baseline"
mkdir "$scratch/source"
git -c safe.directory="$PWD" archive "$baseline" | tar -x -C "$scratch/source"
cmake -S "$scratch/source" -B "$scratch/baseline" -G Ninja -DCMAKE_C_COMPILER=gcc \
    -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$prefix" -DBUILD_TESTING=OFF
cmake --build "$scratch/baseline" --target route4me
printf 'PAGINATION_ENV baseline=%s candidate=%s flags="-std=c23 -O3 -DNDEBUG" concurrency=1\n' \
    "$baseline" "$(git -c safe.directory="$PWD" rev-parse HEAD)"
uname -sm
gcc --version | head -n 1
getconf GNU_LIBC_VERSION
pkg-config --modversion libcurl json-c

# Compile the same downstream caller once, against the baseline public header.
gcc -std=c23 -O3 -DNDEBUG -I"$scratch/source/include" $(pkg-config --cflags libcurl json-c) \
    -c test/TelematicsVendorsTest.c -o "$scratch/caller.o"
gcc -std=c23 -O3 -DNDEBUG -DVENDOR_COUNTERS -DPAGINATION_COUNTERS -I"$scratch/source/include" \
    $(pkg-config --cflags libcurl json-c) -c test/TelematicsVendorsTest.c -o "$scratch/counters.o"
for variant in baseline candidate; do
    library="$candidate_build/lib/libroute4me.a"
    if [[ $variant == baseline ]]; then library="$scratch/baseline/lib/libroute4me.a"; fi
    gcc "$scratch/caller.o" "$library" -Wl,-rpath,"$prefix/lib" \
        -Wl,--wrap=curl_easy_setopt,--wrap=curl_easy_perform,--wrap=curl_slist_free_all \
        $(pkg-config --libs libcurl json-c) -o "$scratch/$variant-sample"
    gcc "$scratch/counters.o" "$library" -Wl,-rpath,"$prefix/lib" \
        -Wl,--wrap=curl_easy_setopt,--wrap=curl_easy_perform,--wrap=curl_slist_free_all \
        -Wl,--wrap=curl_maprintf,--wrap=curl_easy_escape,--wrap=snprintf \
        -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc,--wrap=free \
        $(pkg-config --libs libcurl json-c) -o "$scratch/$variant-counts"
    for verbose in 0 1; do
        VENDOR_VERBOSE=$verbose "$scratch/$variant-counts" "--pagination-$variant" | tee -a "$scratch/counts"
    done
done

# Direct SDK allocator calls and transfer counts must match across the same case and verbosity.
awk '
$1=="PAGINATION_COUNTERS" {
    for (i=2;i<=NF;i++) {split($i,kv,"="); field[kv[1]]=kv[2]}
    key=field["case"] ":" field["verbose"];
    value=field["mallocs"] ":" field["callocs"] ":" field["reallocs"] ":" field["frees"] ":" field["transfers"];
    if (field["variant"]=="baseline") base[key]=value;
    else if (!(key in base) || base[key]!=value) bad=1;
    else seen[key]=1;
}
END {for (key in base) if (!(key in seen)) bad=1; if (length(base)<20 || bad) exit 1; }
' "$scratch/counts"

workloads="zero empty singleton page-only per-page-only both-pages nine-short nine-long invalid-page invalid-flag"


for round in {1..12}; do
    order="baseline candidate"
    if ((round % 2 == 0)); then order="candidate baseline"; fi
    for workload in $workloads; do
        case $workload in
            invalid-*) iterations=1500000 ;;
            nine-short) iterations=4500 ;;
            nine-long) iterations=320 ;;
            *) iterations=16000 ;;
        esac
        for verbose in 0 1; do
            for variant in $order; do
                sample=$(VENDOR_VERBOSE=$verbose "$scratch/$variant-sample" --timing "$workload" "$iterations")
                printf '%s round=%s variant=%s\n' "$sample" "$round" "$variant" | tee -a "$scratch/pairs"
            done
        done
    done
done
awk -v workloads="$workloads" '
function order(arr, count,    i,j,v) {
    for (i=2; i<=count; ++i) {
        v=arr[i];
        for (j=i; j>1 && arr[j-1]>v; --j) arr[j]=arr[j-1];
        arr[j]=v;
    }
}
function median(arr, first, last) {
    return (arr[int((first+last)/2)]+arr[int((first+last+1)/2)])/2
}
function summarize(work, phase, v,    r,a,b,ratio) {
    for (r=1; r<=12; ++r) {
        a[r]=times[work,phase,v,"baseline",r]; b[r]=times[work,phase,v,"candidate",r];
        if (!a[r] || !b[r]) exit 1;
        ratio[r]=b[r]/a[r];
    }
    order(a,12); order(b,12); order(ratio,12);
    printf "PAGINATION_SUMMARY case=%s state=%s verbose=%d baseline_ns=%.1f candidate_ns=%.1f paired_ratio=%.3f q1=%.3f q3=%.3f\n", \
        work,phase,v,median(a,1,12),median(b,1,12),median(ratio,1,12),median(ratio,1,6),median(ratio,7,12);
}
$1=="VENDOR_TIMING" {
    for(i=2;i<=NF;++i) {split($i,kv,"="); field[kv[1]]=kv[2]}
    work=field["case"]; variant=field["variant"]; round=field["round"];
    v=field["verbose"]+0;
    times[work,"first-wall",v,variant,round]=field["first_ns"]+0;
    times[work,"first-cpu",v,variant,round]=field["first_cpu_ns"]+0;
    times[work,"warm-wall",v,variant,round]=field["elapsed_ns"]/field["iterations"];
    times[work,"warm-cpu",v,variant,round]=field["elapsed_cpu_ns"]/field["iterations"];
}
END {
    n=split(workloads, cases, " ");
    for(i=1;i<=n;++i) for(v=0;v<=1;++v) {
        summarize(cases[i],"first-wall",v); summarize(cases[i],"first-cpu",v);
        summarize(cases[i],"warm-wall",v); summarize(cases[i],"warm-cpu",v);
    }
}' "$scratch/pairs"
