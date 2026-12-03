#!/usr/bin/env bash
set -euo pipefail
prefix=${1:?dependency prefix}
export PATH="$prefix/bin:$PATH"
export PKG_CONFIG_PATH="$prefix/lib/pkgconfig${PKG_CONFIG_PATH:+:$PKG_CONFIG_PATH}"
scratch=$(mktemp -d)
baseline=db42807b5a81b6a022bb064f8c78018ce0eb6350
merged=639f46507d986891b9f8477c820c1b7ad686000f
printf 'LIFECYCLE_ENV baseline=%s merged=%s flags="-std=c23 -O3 -DNDEBUG" concurrency=1 cache=uncontrolled\n' "$baseline" "$merged"
uname -sm
gcc --version | head -n 1
getconf GNU_LIBC_VERSION
pkg-config --modversion libcurl json-c
flags=(-O3 -DNDEBUG -std=c23)
libs=($(pkg-config --libs libcurl json-c))
cflags=($(pkg-config --cflags libcurl json-c))
transport=-Wl,--wrap=curl_easy_setopt,--wrap=curl_easy_getinfo,--wrap=curl_easy_perform
counter_wrap=-Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc,--wrap=free,--wrap=curl_global_init,--wrap=curl_easy_init,--wrap=curl_easy_cleanup,--wrap=curl_global_cleanup
curl_stage_wrap=-Wl,--wrap=curl_global_init,--wrap=curl_easy_init,--wrap=curl_easy_cleanup,--wrap=curl_global_cleanup
gcc "${flags[@]}" ci/lifecycle-child.c -o "$scratch/launcher"
for variant in baseline merged; do
    revision=$baseline
    if [[ $variant == merged ]]; then revision=$merged; fi
    git -c safe.directory="$PWD" fetch --quiet --depth=1 origin "$revision"
    source="$scratch/$variant-source"
    mkdir "$source"
    git -c safe.directory="$PWD" archive "$revision" | tar -x -C "$source"
    cmake -S "$source" -B "$scratch/$variant-build" -G Ninja -DCMAKE_C_COMPILER=gcc \
        -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$prefix" -DBUILD_TESTING=OFF
    cmake --build "$scratch/$variant-build" --target route4me
done
for instrumentation in timing counters curlstages; do
    extra=()
    wrap=()
    if [[ $instrumentation == counters ]]; then
        extra=(-DLIFECYCLE_COUNTERS=1)
        wrap=("$counter_wrap")
    elif [[ $instrumentation == curlstages ]]; then
        extra=(-DLIFECYCLE_CURL_TIMES=1)
        wrap=("$curl_stage_wrap")
    fi
    gcc "${flags[@]}" "${extra[@]}" -I"$scratch/baseline-source/include" "${cflags[@]}" \
        -c test/LifecycleStudy.c -o "$scratch/$instrumentation.o"
    for variant in baseline merged; do
        gcc "$scratch/$instrumentation.o" "$scratch/$variant-build/lib/libroute4me.a" "$transport" \
            "${wrap[@]}" -Wl,-rpath,"$prefix/lib" "${libs[@]}" -o "$scratch/$variant-$instrumentation"
    done
done
ldd "$scratch/merged-timing"
for variant in baseline merged; do
    for work in small redirect; do
        for mode in once reuse cycles; do
            args=("--$mode" "$work")
            if [[ $mode != once ]]; then args+=(16); fi
            "$scratch/$variant-counters" "${args[@]}" | sed "s/^LIFECYCLE /LIFECYCLE_COUNTERS variant=$variant /"
        done
    done
done
collect() {
    local round=$1 variant=$2
    shift 2
    "$scratch/launcher" "$@" | awk -v r="$round" -v v="$variant" '
        $1=="LIFECYCLE"{sample=$0}
        $1=="OUTER" && sample {sub(/^OUTER /,"");print sample " " $0 " round=" r " variant=" v; seen=1}
        END{if(!seen)exit 1}' | tee -a "$scratch/pairs"
}
for round in {1..12}; do
    order="baseline merged"
    cases="load-none once-small once-redirect reuse-small cycles-small reuse-redirect cycles-redirect"
    if ((round % 2 == 0)); then
        order="merged baseline"
        cases="cycles-redirect reuse-redirect cycles-small reuse-small once-redirect once-small load-none"
    fi
    if ((round % 2 == 1)); then collect "$round" bare "$scratch/launcher" --empty; fi
    for item in $cases; do
        mode=${item%%-*}
        work=${item#*-}
        args=("--$mode")
        if [[ $mode != load ]]; then args+=("$work"); fi
        if [[ $mode == reuse || $mode == cycles ]]; then
            if [[ $work == small ]]; then args+=(64); else args+=(16); fi
        fi
        for variant in $order; do collect "$round" "$variant" "$scratch/$variant-timing" "${args[@]}"; done
    done
    if ((round % 2 == 0)); then collect "$round" bare "$scratch/launcher" --empty; fi
done
for round in {1..12}; do
    order="baseline merged"
    if ((round % 2 == 0)); then order="merged baseline"; fi
    for work in small redirect; do
        for variant in $order; do
            sample=$("$scratch/$variant-curlstages" --once "$work")
            printf '%s diagnostic=curl round=%s variant=%s\n' "$sample" "$round" "$variant" >> "$scratch/curl-stages"
        done
    done
done
perl ci/summarize-lifecycle.pl "$scratch/pairs" "$scratch/curl-stages"
