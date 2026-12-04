#!/usr/bin/env bash
# Compare a fixed downstream caller against the C SDK before and after a change.
set -euo pipefail
prefix=${1:?usage: compare-sdk-requests.sh DEPENDENCY_PREFIX RELEASE_BUILD}
build=${2:?usage: compare-sdk-requests.sh DEPENDENCY_PREFIX RELEASE_BUILD}
export PATH="$prefix/bin:$PATH" PKG_CONFIG_PATH="$prefix/lib/pkgconfig" LD_LIBRARY_PATH="$prefix/lib"
export LC_ALL=C
root=$(pwd -P)
baseline=26cda47497a7f8069ab99743687a37431d998c77
scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT
git_here=(git -c safe.directory="$root")
if ! "${git_here[@]}" cat-file -e "$baseline^{commit}" 2>/dev/null; then
    "${git_here[@]}" -c credential.helper= fetch --quiet --no-tags --depth=1 origin "$baseline"
fi
mkdir "$scratch/source"
"${git_here[@]}" archive "$baseline" | tar -x -C "$scratch/source"
cmake -S "$scratch/source" -B "$scratch/base" -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_C_COMPILER=gcc -DCMAKE_PREFIX_PATH="$prefix" -DBUILD_TESTING=OFF
cmake --build "$scratch/base" --target route4me
cmake --build "$build" --target SdkRequestBenchmark
"$build/test/SdkRequestBenchmark" --check

common=(-std=c11 -O3 -DNDEBUG -fno-lto)
read -r -a deps <<< "$(pkg-config --cflags libcurl json-c)"
read -r -a libs <<< "$(pkg-config --libs libcurl json-c)"
wrap=(-Wl,--wrap=curl_easy_reset,--wrap=curl_easy_setopt,--wrap=curl_easy_perform,--wrap=curl_mime_name,--wrap=curl_mime_data)
printf 'baseline=%s candidate=%s caller="%s"\n' "$baseline" "$("${git_here[@]}" rev-parse HEAD)" "${common[*]}"
grep '^CMAKE_C_FLAGS_RELEASE:' "$build/CMakeCache.txt"
uname -sm
gcc --version | head -n 1
getconf GNU_LIBC_VERSION
pkg-config --modversion libcurl json-c

# Compile each caller once with the baseline SDK header. Link those same objects twice.
for mode in native tracked; do
    flags=()
    if [[ $mode == tracked ]]; then flags=(-DSDK_BENCHMARK_ALLOCATIONS); fi
    gcc "${common[@]}" "${deps[@]}" -I"$scratch/source/include" "${flags[@]}" \
        -c test/SdkRequestBenchmark.c -o "$scratch/$mode.o"
done
gcc "${common[@]}" -c test/SdkRequestAllocations.c -o "$scratch/alloc.o"
for version in baseline candidate; do
    archive="$build/lib/libroute4me.a"
    header=include
    if [[ $version == baseline ]]; then
        archive="$scratch/base/lib/libroute4me.a"
        header="$scratch/source/include"
    fi
    gcc "${common[@]}" -I"$header" "${deps[@]}" ci/sdk-layout.c -o "$scratch/layout"
    "$scratch/layout" > "$scratch/$version.layout"
    nm -g --defined-only --format=posix "$archive" | awk '$2 ~ /^[[:alpha:]]$/ {print $1, $2}' | sort -u > "$scratch/$version.symbols"
    test -s "$scratch/$version.symbols"
    gcc "$scratch/native.o" "$archive" "${wrap[@]}" "${libs[@]}" -o "$scratch/$version"
    gcc "$scratch/tracked.o" "$scratch/alloc.o" "$archive" "${wrap[@]}" \
        -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc,--wrap=free "${libs[@]}" -o "$scratch/$version-tracked"
    "$scratch/$version" --check
    printf '%s direct SDK allocation counts, two calls followed by cleanup\n' "$version"
    "$scratch/$version-tracked" --check
done
diff -u "$scratch/baseline.layout" "$scratch/candidate.layout"
comm -23 "$scratch/baseline.symbols" "$scratch/candidate.symbols" > "$scratch/missing-symbols"
if [[ -s $scratch/missing-symbols ]]; then
    cat "$scratch/missing-symbols" >&2
    exit 1
fi
printf 'Matched %s baseline symbols and %s layout entries\n' "$(wc -l < "$scratch/baseline.symbols")" "$(wc -l < "$scratch/baseline.layout")"

# Alternate execution order. Keep timings informational on shared hosted runners.
for round in {1..12}; do
    order=(baseline candidate)
    if ((round % 2 == 0)); then order=(candidate baseline); fi
    for version in "${order[@]}"; do
        "$scratch/$version" | awk -v version="$version" -v round="$round" '{print version, round, $0}' >> "$scratch/times"
    done
done
perl - "$scratch/times" <<'PERL'
use strict;
use warnings;
my (%samples, %rounds);
while (<>) {
    my ($version,$round,$case,$calls,@ns) = split;
    for my $phase (qw(first warm_wall warm_cpu)) {
        my $v = shift @ns;
        push @{$samples{"$case $phase $version"}}, $v;
        $rounds{"$case $phase"}{$round}{$version} = $v;
    }
}
sub quantile {
    my ($values, $fraction) = @_;
    my $index = $fraction * $#$values;
    my $i = int($index);
    return $values->[$i] + ($index-$i) * (($values->[$i+1] // $values->[$i])-$values->[$i]);
}
for my $key (sort keys %samples) {
    my @sorted = sort {$a <=> $b} @{$samples{$key}};
    die "incomplete sample: $key" unless @sorted == 12;
    printf "%s n=%d ns median=%.2f q1=%.2f q3=%.2f max=%.2f\n",
           $key, scalar(@sorted), map {quantile(\@sorted,$_)} (0.5,0.25,0.75,1);
}
for my $key (sort keys %rounds) {
    my @ratios = sort {$a <=> $b} map { $_->{candidate} / $_->{baseline} } values %{$rounds{$key}};
    printf "%s paired_ratio=%.4f\n", $key, quantile(\@ratios, 0.5);
}
PERL
