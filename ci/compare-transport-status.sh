#!/usr/bin/env bash
# Hosted Linux job, from the root of the public C SDK checkout.
# Usage: bash ci/compare-transport-status.sh "$RUNNER_TEMP/native" "$RUNNER_TEMP/build"
set -euo pipefail
prefix=$(cd "${1:?pinned dependency prefix}" && pwd)
candidate_build=$(cd "${2:?candidate Release build directory}" && pwd)
src=$(pwd -P)
baseline=6b79a95ac7da89c481dea9e112c33403b460da5b
sdk_cc=${SDK_CC:-gcc}
caller_cc=${CC:-gcc}
scratch=$(mktemp -d "${RUNNER_TEMP:?hosted runner temporary directory}/transport-status-114.XXXXXX")
export PATH="$prefix/bin:$PATH"
export PKG_CONFIG_PATH="$prefix/lib/pkgconfig${PKG_CONFIG_PATH:+:$PKG_CONFIG_PATH}"
export LD_LIBRARY_PATH="$prefix/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
export GIT_TERMINAL_PROMPT=0

candidate=$(git -c safe.directory="$src" -C "$src" rev-parse HEAD)
printf 'TRANSPORT_ENV baseline=%s candidate=%s caller_flags="-std=c11 -O3 -DNDEBUG" sdk_build=Release concurrency=1\n' "$baseline" "$candidate"
uname -sm
"$sdk_cc" --version | head -n 1
"$caller_cc" --version | head -n 1
getconf GNU_LIBC_VERSION
pkg-config --modversion libcurl json-c

# Fetch this public commit in runner scratch, without using the checkout's refs or credential helpers.
git init --quiet --bare "$scratch/git"
git -c credential.helper= -C "$scratch/git" fetch --quiet --no-tags --depth=1 \
    https://github.com/route4me/route4me-c-sdk.git "$baseline"
[[ $(git -C "$scratch/git" rev-parse FETCH_HEAD) == "$baseline" ]]
mkdir "$scratch/baseline-source"
git -C "$scratch/git" archive "$baseline" | tar -x -C "$scratch/baseline-source"
cmake -S "$scratch/baseline-source" -B "$scratch/baseline-build" -G Ninja \
    -DCMAKE_C_COMPILER="$sdk_cc" -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_PREFIX_PATH="$prefix" -DBUILD_TESTING=OFF
cmake --build "$scratch/baseline-build" --target route4me

# Each baseline-header consumer object is linked, unchanged, to the two SDK archives.
cflags=($(pkg-config --cflags libcurl json-c))
libs=($(pkg-config --libs libcurl json-c))
transport=-Wl,--wrap=curl_easy_setopt,--wrap=curl_easy_perform
for mode in count time; do
    flags=()
    extra_wrap=()
    if [[ $mode == count ]]; then
        flags=(-DCOUNT_INFO=1)
        extra_wrap=(-Wl,--wrap=curl_easy_getinfo)
    fi
    "$caller_cc" -std=c11 -O3 -DNDEBUG -I"$scratch/baseline-source/include" "${cflags[@]}" \
        "${flags[@]}" -c "$src/test/TransportStatusBenchmark.c" -o "$scratch/$mode.o"
    for variant in baseline candidate; do
        archive="$candidate_build/lib/libroute4me.a"
        if [[ $variant == baseline ]]; then archive="$scratch/baseline-build/lib/libroute4me.a"; fi
        "$caller_cc" "$scratch/$mode.o" "$archive" "$transport" "${extra_wrap[@]}" \
            -Wl,-rpath,"$prefix/lib" "${libs[@]}" -o "$scratch/$variant-$mode"
    done
done
for variant in baseline candidate; do
    expected=0
    if [[ $variant == baseline ]]; then expected=1; fi
    printf 'TRANSPORT_DIAGNOSTIC variant=%s expected_prelookup=%s\n' "$variant" "$expected"
    "$scratch/$variant-count" count "$expected"
done

for round in {1..9}; do
    order="baseline candidate"
    workloads="plain pages delay"
    if ((round % 2 == 0)); then order="candidate baseline"; workloads="delay pages plain"; fi
    for workload in $workloads; do
        for variant in $order; do
            sample=$("$scratch/$variant-time" time "$workload")
            [[ $sample == "TIME mode=$workload "* ]]
            printf '%s variant=%s round=%d\n' "$sample" "$variant" "$round" | tee -a "$scratch/samples"
        done
    done
done
# TIME's cpu_ns and wall_ns are already per warm public call.
perl - "$scratch/samples" <<'PERL'
use strict;
use warnings;
my %samples;
while (<>) {
    my %f=/([a-z_]+)=([^\s]+)/g;
    for my $key (qw(mode variant round calls first_cpu_ns first_wall_ns cpu_ns wall_ns)) {
        die "Missing $key: $_" unless defined $f{$key};
    }
    my %expected=(plain=>40000,pages=>30000,delay=>30);
    die "Unexpected workload size: $_" unless $f{calls} == $expected{$f{mode}};
    my $rounds=($samples{$f{mode}}{$f{variant}} //= {});
    die "Duplicate sample: $_" if exists $rounds->{$f{round}};
    $rounds->{$f{round}}={%f};
}
sub stats {
    my @sorted=sort {$a<=>$b} @_;
    die "Expected nine paired samples" unless @sorted==9;
    return ($sorted[4],$sorted[0],$sorted[8],($sorted[1]+$sorted[2])/2,($sorted[6]+$sorted[7])/2);
}
for my $work (qw(plain pages delay)) {
    for my $metric (qw(first_cpu_ns first_wall_ns cpu_ns wall_ns)) {
        my (@base,@candidate,@ratios);
        for my $round (1..9) {
            my $a=$samples{$work}{baseline}{$round}{$metric};
            my $b=$samples{$work}{candidate}{$round}{$metric};
            die "Missing $work $metric pair $round" unless defined $a && defined $b;
            push @base, $a; push @candidate, $b;
            push @ratios, $b/$a if $a>0;
        }
        my ($bm,$bl,$bh)=stats(@base);
        my ($cm,$cl,$ch)=stats(@candidate);
        printf "TRANSPORT_SUMMARY mode=%s metric=%s baseline_median=%.1f baseline_min=%.1f baseline_max=%.1f candidate_median=%.1f candidate_min=%.1f candidate_max=%.1f",
            $work,$metric,$bm,$bl,$bh,$cm,$cl,$ch;
        if (@ratios==9) {
            my ($m,$lo,$hi,$q1,$q3)=stats(@ratios);
            printf " paired_ratio=%.4f q1=%.4f q3=%.4f min=%.4f max=%.4f",$m,$q1,$q3,$lo,$hi;
        }
        print "\n";
    }
}
PERL
