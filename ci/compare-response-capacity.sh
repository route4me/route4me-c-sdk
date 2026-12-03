#!/usr/bin/env bash
set -euo pipefail
prefix=${1:?dependency prefix}
build=${2:?Release build directory}
mode=${3:?--baseline or --candidate}
baseline=db42807b5a81b6a022bb064f8c78018ce0eb6350
scratch=$(mktemp -d)
export PATH="$prefix/bin:$PATH"
export PKG_CONFIG_PATH="$prefix/lib/pkgconfig${PKG_CONFIG_PATH:+:$PKG_CONFIG_PATH}"
wrap="-Wl,--wrap=curl_easy_setopt,--wrap=curl_easy_getinfo,--wrap=curl_easy_perform"
flags=(-std=c23 -O3 -DNDEBUG)
libs=($(pkg-config --libs libcurl json-c))
cflags=($(pkg-config --cflags libcurl json-c))
printf 'RESPONSE_ENV baseline=%s revision=%s flags="-std=c23 -O3 -DNDEBUG" concurrency=1\n' \
    "$baseline" "$(git -c safe.directory="$PWD" rev-parse HEAD)"
uname -sm
gcc --version | head -n 1
getconf GNU_LIBC_VERSION
pkg-config --modversion libcurl json-c
gcc "${flags[@]}" -DRESPONSE_COUNTERS=1 -Iinclude "${cflags[@]}" test/ResponseCapacityStudy.c \
    "$build/lib/libroute4me.a" "$wrap" -Wl,--wrap=malloc,--wrap=realloc,--wrap=free -Wl,-rpath,"$prefix/lib" \
    "${libs[@]}" -o "$scratch/counters"
"$scratch/counters" "$mode"
if [[ $mode == --baseline ]]; then exit 0; fi
[[ $mode == --candidate ]]

git -c safe.directory="$PWD" fetch --quiet --depth=1 origin "$baseline"
mkdir "$scratch/source"
git -c safe.directory="$PWD" archive "$baseline" | tar -x -C "$scratch/source"
cmake -S "$scratch/source" -B "$scratch/old-build" -G Ninja -DCMAKE_C_COMPILER=gcc \
    -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$prefix" -DBUILD_TESTING=OFF
cmake --build "$scratch/old-build" --target route4me
gcc "${flags[@]}" -DRESPONSE_COUNTERS=1 -I"$scratch/source/include" "${cflags[@]}" test/ResponseCapacityStudy.c \
    "$scratch/old-build/lib/libroute4me.a" "$wrap" -Wl,--wrap=malloc,--wrap=realloc,--wrap=free -Wl,-rpath,"$prefix/lib" \
    "${libs[@]}" -o "$scratch/baseline-counters"
"$scratch/baseline-counters" --baseline | sed 's/^RESPONSE_/BASELINE_RESPONSE_/'
gcc "${flags[@]}" -I"$scratch/source/include" "${cflags[@]}" -c test/ResponseCapacityStudy.c -o "$scratch/caller.o"
for variant in baseline candidate; do
    library="$build/lib/libroute4me.a"
    if [[ $variant == baseline ]]; then library="$scratch/old-build/lib/libroute4me.a"; fi
    gcc "$scratch/caller.o" "$library" "$wrap" -Wl,-rpath,"$prefix/lib" "${libs[@]}" -o "$scratch/$variant-sample"
done
for round in {1..12}; do
    order="baseline candidate"
    if ((round % 2 == 0)); then order="candidate baseline"; fi
    for workload in small plain-put one-16k fragment-16k below-boundary boundary redirect-small redirect-equal redirect-large; do
        case $workload in
            small|plain-put) count=1500 ;;
            *16k) count=80 ;;
            below-boundary|boundary) count=16 ;;
            *) count=8 ;;
        esac
        for variant in $order; do
            sample=$("$scratch/$variant-sample" --timing "$workload" "$count")
            printf '%s round=%s variant=%s\n' "$sample" "$round" "$variant" | tee -a "$scratch/pairs"
        done
    done
done
perl - "$scratch/pairs" <<'PERL'
use strict;
use warnings;
my %samples;
while (<>) {
    next unless /^RESPONSE_TIMING /;
    my %f = /([a-z_]+)=([^\s]+)/g;
    $samples{$f{case}}{first}{$f{variant}}{$f{round}} = $f{first_ns};
    $samples{$f{case}}{warm}{$f{variant}}{$f{round}} = $f{elapsed_ns} / $f{iterations};
}
for my $work (qw(small plain-put one-16k fragment-16k below-boundary boundary redirect-small redirect-equal redirect-large)) {
    for my $phase (qw(first warm)) {
        my (@base,@candidate,@ratio);
        for my $round (1..12) {
            my $a = $samples{$work}{$phase}{baseline}{$round} or die "Missing baseline $work $phase $round";
            my $b = $samples{$work}{$phase}{candidate}{$round} or die "Missing candidate $work $phase $round";
            push @base, $a; push @candidate, $b; push @ratio, $b / $a;
        }
        for (\@base,\@candidate,\@ratio) { @$_ = sort { $a <=> $b } @$_; }
        printf "RESPONSE_SUMMARY case=%s phase=%s baseline_ns=%.1f candidate_ns=%.1f ratio=%.3f q1=%.3f q3=%.3f\n",
            $work,$phase,($base[5]+$base[6])/2,($candidate[5]+$candidate[6])/2,
            ($ratio[5]+$ratio[6])/2,($ratio[2]+$ratio[3])/2,($ratio[8]+$ratio[9])/2;
    }
}
PERL
