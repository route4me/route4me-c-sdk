#!/usr/bin/env bash
set -euo pipefail
prefix=$(cd "${1:?pinned dependencies}" && pwd)
export PATH="$prefix/bin:$PATH" PKG_CONFIG_PATH="$prefix/lib/pkgconfig" LD_LIBRARY_PATH="$prefix/lib"
scratch=$(mktemp -d "${RUNNER_TEMP:?}/note-comparison.XXXXXX")
baseline=26cda47497a7f8069ab99743687a37431d998c77
src=$(pwd -P)
git -c safe.directory="$src" -c credential.helper= fetch --depth=1 --no-tags origin "$baseline"
mkdir "$scratch/old"
git -c safe.directory="$src" archive "$baseline" | tar -x -C "$scratch/old"
printf 'baseline %s; candidate %s; one request at a time\n' "$baseline" "$(git -c safe.directory="$src" rev-parse HEAD)"
gcc --version | head -1
getconf GNU_LIBC_VERSION
uname -sm
pkg-config --modversion libcurl json-c
common=(-std=c11 -O3 -DNDEBUG -fno-lto "-I$scratch/old/include" "-I$prefix/include")
wrap=(-Wl,--wrap=curl_easy_setopt,--wrap=curl_easy_perform)
gcc "${common[@]}" -c test/MultipartLengthStudy.c -o "$scratch/caller.o"
gcc "${common[@]}" -DATTRIBUTION -c test/MultipartLengthStudy.c -o "$scratch/counters.o"
gcc "${common[@]}" -c test/NoteRequestTest.c -o "$scratch/wire.o"
extra=(-Wl,--wrap=json_tokener_parse_ex,--wrap=json_object_to_json_string_ext,--wrap=json_object_to_json_string_length,--wrap=strlen,--wrap=curl_mime_data,--wrap=malloc,--wrap=calloc,--wrap=realloc)
wire=(-Wl,--wrap=curl_mime_name,--wrap=curl_mime_data,--wrap=curl_mime_free,--wrap=curl_mime_filedata)
for variant in old new; do
    source_root="$src"
    if [[ $variant == old ]]; then source_root="$scratch/old"; fi
    build="$scratch/build-$variant"
    cmake -S "$source_root" -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=gcc -DCMAKE_PREFIX_PATH="$prefix" -DBUILD_TESTING=OFF
    cmake --build "$build" --target route4me
    library="$build/lib/libroute4me.a"
    for target in caller counters wire; do
        flags=()
        if [[ $target == counters ]]; then flags=("${extra[@]}"); fi
        if [[ $target == wire ]]; then flags=("${wire[@]}"); fi
        gcc "$scratch/$target.o" "$library" "${wrap[@]}" "${flags[@]}" $(pkg-config --libs libcurl json-c) -o "$scratch/$variant-$target"
    done
    "$scratch/$variant-wire"
    for shape in empty text scalars nested-1k nested-64k; do
        printf '%s ' "$variant"
        "$scratch/$variant-counters" "$shape" 63
    done
done
for round in {1..12}; do
    pair=(old new)
    if ((round % 2 == 0)); then pair=(new old); fi
    for shape in empty text scalars nested-1k nested-64k; do
        count=1800
        if [[ $shape == nested-64k ]]; then count=100; fi
        for variant in "${pair[@]}"; do
            printf '%s %s %s\n' "$round" "$variant" "$("$scratch/$variant-caller" "$shape" "$count")" >> "$scratch/timings"
        done
    done
done
python3 - "$scratch/timings" <<'PY'
import sys, statistics
from collections import defaultdict
rows=defaultdict(dict)
for line in open(sys.argv[1]):
    r, v, s, n, first, wall, cpu = line.split()
    rows[s][int(r),v] = list(map(float,(first,wall,cpu)))
for shape, values in rows.items():
    for col, clock in enumerate(("first","wall","cpu")):
        a=[values[i,"old"][col] for i in range(1,13)]
        b=[values[i,"new"][col] for i in range(1,13)]
        pairs=[y/x for x,y in zip(a,b)]
        lo, median, hi=statistics.quantiles(pairs, n=4, method="inclusive")
        print(f"TIMING {shape} {clock} ns old={statistics.median(a):.1f} new={statistics.median(b):.1f} ratio={median:.4f} q1={lo:.4f} q3={hi:.4f}")
PY
