#!/usr/bin/env bash
# Compare route export or route-data scaling with the same offline Release caller.
set -euo pipefail
prefix=${1:?usage: compare-route-export.sh DEPENDENCY_PREFIX RELEASE_BUILD [export|data]}
build=${2:?usage: compare-route-export.sh DEPENDENCY_PREFIX RELEASE_BUILD [export|data]}
workload=${3:-export}
tracked=(-Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc,--wrap=free)
case "$workload" in
    export)
        caller=RouteExportBenchmark
        baseline=189f5f041c55a72912859b88f2722a99f51b7c68
        ;;
    data)
        caller=RouteDataBenchmark
        baseline=cae017c43c729b3fc2b50410dad587d583278998
        printf 'Route-data timings use process CPU nanoseconds per call.\n'
        tracked+=(-Wl,--wrap=json_object_new_string,--wrap=json_object_array_add,--wrap=json_object_array_get_idx
                  -Wl,--wrap=json_object_to_json_string_ext,--wrap=json_tokener_parse_ex,--wrap=json_object_is_type)
        ;;
    *) printf 'Unknown route benchmark: %s\n' "$workload" >&2; exit 2 ;;
esac
export PATH="$prefix/bin:$PATH" PKG_CONFIG_PATH="$prefix/lib/pkgconfig" LD_LIBRARY_PATH="$prefix/lib" LC_ALL=C

git_here=(git -c safe.directory="$(pwd -P)")
scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT
grep -qx 'CMAKE_BUILD_TYPE:STRING=Release' "$build/CMakeCache.txt"
if ! "${git_here[@]}" cat-file -e "$baseline^{commit}" 2>/dev/null; then
    "${git_here[@]}" -c credential.helper= fetch --quiet --no-tags --depth=1 origin "$baseline"
fi
mkdir "$scratch/source"
"${git_here[@]}" archive "$baseline" | tar -x -C "$scratch/source"
cmake -S "$scratch/source" -B "$scratch/base" -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_C_COMPILER=gcc -DCMAKE_PREFIX_PATH="$prefix" -DBUILD_TESTING=OFF
cmake --build "$scratch/base" --target route4me
cmake --build "$build" --target route4me

common=(-std=c11 -O3 -DNDEBUG -fno-lto)
read -r -a cflags <<< "$(pkg-config --cflags libcurl json-c)"
read -r -a libs <<< "$(pkg-config --libs libcurl json-c)"
transport=(-Wl,--wrap=curl_easy_reset,--wrap=curl_easy_setopt,--wrap=curl_easy_perform,--wrap=curl_easy_getinfo)
printf 'baseline=%s candidate=%s caller="%s" libcurl=%s json-c=%s\n' \
    "$baseline" "$("${git_here[@]}" rev-parse HEAD)" "${common[*]}" \
    "$(pkg-config --modversion libcurl)" "$(pkg-config --modversion json-c)"
grep '^CMAKE_C_FLAGS_RELEASE:' "$build/CMakeCache.txt"
uname -sm
gcc --version | sed -n '1p'
getconf GNU_LIBC_VERSION

# Build each caller only once, using the public baseline header for both archives.
for mode in native tracked; do
    flags=()
    if [[ $mode == tracked ]]; then flags=(-DSDK_BENCHMARK_ALLOCATIONS); fi
    gcc "${common[@]}" "${flags[@]}" -I"$scratch/source/include" "${cflags[@]}" \
        -c "test/$caller.c" -o "$scratch/$mode.o"
done
gcc "${common[@]}" -c test/SdkRequestAllocations.c -o "$scratch/alloc.o"
for version in baseline candidate; do
    archive="$build/lib/libroute4me.a"
    if [[ $version == baseline ]]; then archive="$scratch/base/lib/libroute4me.a"; fi
    gcc "$scratch/native.o" "$archive" "${transport[@]}" "${libs[@]}" -o "$scratch/$version"
    gcc "$scratch/tracked.o" "$scratch/alloc.o" "$archive" "${transport[@]}" \
        "${tracked[@]}" "${libs[@]}" -o "$scratch/$version-tracked"
    printf '%s offline response and request checks\n' "$version"
    "$scratch/$version" --check
    printf '%s direct SDK allocation counts\n' "$version"
    "$scratch/$version-tracked" --check
done

# Alternate order on the same worker. Timing differences are informational.
rounds=7
for ((round=1; round<=rounds; ++round)); do
    order=(baseline candidate)
    if ((round % 2 == 0)); then order=(candidate baseline); fi
    for version in "${order[@]}"; do
        "$scratch/$version" --time | awk -v v="$version" -v r="$round" '{print v, r, $0}' >> "$scratch/times"
    done
done
perl - "$rounds" "$workload" "$scratch/times" <<'PERL'
use strict;
use warnings;
my $rounds = shift @ARGV;
my $export = shift(@ARGV) eq 'export';
my @phases = $export ? qw(whole_ns setup_ns capture_ns consume_ns) : qw(whole_ns);
my $size_field = $export ? 'response_bytes' : 'items';
my (%samples, %counts, %sizes);
while (<>) {
    my ($version, $round, @fields) = split;
    my %row = map { split /=/, $_, 2 } @fields;
    my ($name, $count, $size) = @row{'name', 'count', $size_field};
    die "Invalid sample: $_" unless defined $name && length $name &&
        defined $count && $count =~ /^\d+$/ && $count > 0 && defined $size && $size =~ /^\d+$/;
    die "Inconsistent call count for $name" if ($counts{$name} // $count) != $count;
    $counts{$name} = $count;
    die "Inconsistent $size_field for $name" if ($sizes{$name} // $size) != $size;
    $sizes{$name} = $size;
    die "Duplicate sample: $_" if exists $samples{$name}{$round}{$version};
    for my $phase (@phases) {
        die "Invalid $phase: $_" unless defined $row{$phase} && $row{$phase} =~ /^\d+(?:\.\d+)?$/;
        $samples{$name}{$round}{$version}{$phase} = $row{$phase};
    }
}
die "Missing route benchmark timing data" unless keys %samples;
sub quartiles {
    my @v = sort { $a <=> $b } @_;
    return map {
        my $index = $_ * $#v;
        my $lo = int $index;
        $v[$lo] + ($index - $lo) * (($v[$lo + 1] // $v[$lo]) - $v[$lo]);
    } (0.5, 0.25, 0.75);
}
for my $name (sort keys %samples) {
    for my $phase (@phases) {
        my (@base, @candidate, @delta);
        for my $round (1 .. $rounds) {
            my $pair = $samples{$name}{$round};
            die "Missing pair for $name, round $round" unless $pair && $pair->{baseline} && $pair->{candidate};
            push @base, $pair->{baseline}{$phase};
            push @candidate, $pair->{candidate}{$phase};
            push @delta, $candidate[-1] - $base[-1];
        }
        printf "%s phase=%s calls_per_sample=%d pairs=%d median[q1,q3] " .
               "baseline=%.2f[%.2f,%.2f] candidate=%.2f[%.2f,%.2f] paired_delta=%.2f[%.2f,%.2f]\n",
               $name, $phase, $counts{$name}, $rounds, quartiles(@base), quartiles(@candidate), quartiles(@delta);
        if ($phase eq ($export ? 'capture_ns' : 'whole_ns')) {
            my $unit = $export ? 'capture_ns_per_byte' : 'whole_ns_per_item';
            my $size = $sizes{$name};
            if ($size > 0) {
                my ($before) = quartiles(@base);
                my ($after) = quartiles(@candidate);
                printf "%s %s=%d %s baseline=%.4f candidate=%.4f\n",
                    $name, $size_field, $size, $unit, $before / $size, $after / $size;
            } elsif (!$export) {
                printf "%s items=0 %s=n/a\n", $name, $unit;
            }
        }
    }
}
PERL
