#!/usr/bin/env bash
set -euo pipefail
prefix=${1:?dependency prefix}
candidate_build=${2:?candidate Release build}
export PATH="$prefix/bin:$PATH"
export PKG_CONFIG_PATH="$prefix/lib/pkgconfig${PKG_CONFIG_PATH:+:$PKG_CONFIG_PATH}"
baseline=4ccf026d6f5f79217eb57fd9f97b3197f5690549
scratch=$(mktemp -d)
git -c safe.directory="$PWD" fetch --quiet --depth=1 origin "$baseline"
mkdir "$scratch/source"
git -c safe.directory="$PWD" archive "$baseline" | tar -x -C "$scratch/source"
cmake -S "$scratch/source" -B "$scratch/baseline" -G Ninja -DCMAKE_C_COMPILER=gcc \
    -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$prefix" -DBUILD_TESTING=OFF
cmake --build "$scratch/baseline" --target route4me
printf 'VENDOR_ENV baseline=%s candidate=%s flags="-std=c23 -O3 -DNDEBUG" concurrency=1\n' \
    "$baseline" "$(git -c safe.directory="$PWD" rev-parse HEAD)"
uname -sm
gcc --version | head -n 1
getconf GNU_LIBC_VERSION
pkg-config --modversion libcurl json-c

# Compile the same downstream caller once, against the baseline public header.
gcc -std=c23 -O3 -DNDEBUG -I"$scratch/source/include" $(pkg-config --cflags libcurl json-c) \
    -c test/TelematicsVendorsTest.c -o "$scratch/caller.o"
for variant in baseline candidate; do
    library="$candidate_build/lib/libroute4me.a"
    if [[ $variant == baseline ]]; then library="$scratch/baseline/lib/libroute4me.a"; fi
    gcc "$scratch/caller.o" "$library" -Wl,-rpath,"$prefix/lib" \
        -Wl,--wrap=curl_easy_setopt,--wrap=curl_easy_perform,--wrap=curl_slist_free_all \
        $(pkg-config --libs libcurl json-c) -o "$scratch/$variant-sample"
done

for round in {1..12}; do
    order="baseline candidate"
    if ((round % 2 == 0)); then order="candidate baseline"; fi
    for workload in zero empty singleton two-short nine-short nine-long; do
        case $workload in
            nine-short) iterations=1800 ;;
            nine-long) iterations=160 ;;
            *) iterations=4500 ;;
        esac
        for variant in $order; do
            sample=$("$scratch/$variant-sample" --timing "$workload" "$iterations")
            printf '%s round=%s variant=%s\n' "$sample" "$round" "$variant" | tee -a "$scratch/pairs"
        done
    done
done
awk '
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
function summarize(work, phase,    r,a,b,ratio) {
    for (r=1; r<=12; ++r) {
        a[r]=times[work,phase,"baseline",r]; b[r]=times[work,phase,"candidate",r];
        if (!a[r] || !b[r]) exit 1;
        ratio[r]=b[r]/a[r];
    }
    order(a,12); order(b,12); order(ratio,12);
    printf "VENDOR_SUMMARY case=%s state=%s baseline_ns=%.1f candidate_ns=%.1f paired_ratio=%.3f q1=%.3f q3=%.3f\n", \
        work,phase,median(a,1,12),median(b,1,12),median(ratio,1,12),median(ratio,1,6),median(ratio,7,12);
}
$1=="VENDOR_TIMING" {
    for(i=2;i<=NF;++i) {split($i,kv,"="); field[kv[1]]=kv[2]}
    work=field["case"]; variant=field["variant"]; round=field["round"];
    times[work,"first-after-init",variant,round]=field["first_ns"]+0;
    times[work,"warm",variant,round]=field["elapsed_ns"]/field["iterations"];
}
END {
    n=split("zero empty singleton two-short nine-short nine-long", cases, " ");
    for(i=1;i<=n;++i) {summarize(cases[i],"first-after-init"); summarize(cases[i],"warm")}
}' "$scratch/pairs"
