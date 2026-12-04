#!/usr/bin/env bash
# Hosted Linux job, from the root of the public C SDK checkout.
# Usage: bash ci/compare-diagnostic-formatting.sh "$RUNNER_TEMP/native" "$RUNNER_TEMP/build"
set -euo pipefail
prefix=$(cd "${1:?pinned dependency prefix}" && pwd)
candidate_build=$(cd "${2:?candidate Release build directory}" && pwd)
src=$(pwd -P)
baseline=26cda47497a7f8069ab99743687a37431d998c77
sdk_cc=${SDK_CC:-gcc}
caller_cc=${CC:-gcc}
scratch=$(mktemp -d "${RUNNER_TEMP:?hosted runner temporary directory}/diag-format-115.XXXXXX")
export PATH="$prefix/bin:$PATH"
export PKG_CONFIG_PATH="$prefix/lib/pkgconfig${PKG_CONFIG_PATH:+:$PKG_CONFIG_PATH}"
export LD_LIBRARY_PATH="$prefix/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
export GIT_TERMINAL_PROMPT=0

candidate=$(git -c safe.directory="$src" -C "$src" rev-parse HEAD)
printf 'DIAGNOSTIC_ENV baseline=%s candidate=%s caller_flags="-std=c11 -O3 -DNDEBUG" sdk_build=Release concurrency=1\n' "$baseline" "$candidate"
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
        flags=(-DCOUNT_DIAG=1)
        extra_wrap=(-Wl,--wrap=realloc,--wrap=strlen,--wrap=strcpy,--wrap=memcpy)
    fi
    "$caller_cc" -std=c11 -O3 -DNDEBUG -I"$scratch/baseline-source/include" "${cflags[@]}" \
        "${flags[@]}" -c "$src/test/DiagnosticFormattingBenchmark.c" -o "$scratch/$mode.o"
    for variant in baseline candidate; do
        archive="$candidate_build/lib/libroute4me.a"
        if [[ $variant == baseline ]]; then archive="$scratch/baseline-build/lib/libroute4me.a"; fi
        "$caller_cc" "$scratch/$mode.o" "$archive" "$transport" "${extra_wrap[@]}" \
            -Wl,-rpath,"$prefix/lib" "${libs[@]}" -o "$scratch/$variant-$mode"
    done
done
for variant in baseline candidate; do
    for verbose in 0 1; do
        printf 'DIAGNOSTIC_COUNTS variant=%s verbose=%d\n' "$variant" "$verbose"
        "$scratch/$variant-count" count "$verbose"
    done
done
for round in {1..12}; do
    order="baseline candidate"
    if ((round % 2 == 0)); then order="candidate baseline"; fi
    for workload in valid remove-null remove-empty note-precedence note-data malformed empty mixed; do
        for verbose in 0 1; do
            for variant in $order; do
                sample=$("$scratch/$variant-time" "$workload" "$verbose")
                [[ $sample == "TIME case=$workload verbose=$verbose "* ]]
                printf '%s variant=%s round=%d\n' "$sample" "$variant" "$round" >>"$scratch/samples"
            done
        done
    done
done
cat "$scratch/samples"
perl - "$scratch/samples" <<'PERL'
use strict;
use warnings;
my %samples;
while (<>) {
    my %f = /([a-z_]+)=([^\s]+)/g;
    for my $key (qw(case verbose variant round calls first_cpu_ns first_wall_ns cpu_ns wall_ns)) {
        die "Missing $key" unless defined $f{$key};
    }
    my $s = ($samples{$f{case}}{$f{verbose}}{$f{variant}} //= {});
    die "Duplicate" if exists $s->{$f{round}};
    $s->{$f{round}} = {%f};
}
sub stats {
    my @a=sort {$a<=>$b} @_;
    die "Expected 12 samples" unless @a==12;
    return (($a[5]+$a[6])/2,($a[2]+$a[3])/2,($a[8]+$a[9])/2,$a[0],$a[11]);
}
for my $case (sort keys %samples) {
    for my $verbose (0,1) {
        for my $metric (qw(cpu_ns wall_ns first_cpu_ns first_wall_ns)) {
            my (@base,@cand,@ratios);
            for my $round (1..12) {
                my $a=$samples{$case}{$verbose}{baseline}{$round}{$metric};
                my $b=$samples{$case}{$verbose}{candidate}{$round}{$metric};
                die "Missing $case pair" unless defined $a && defined $b && $a>0;
                push @base, $a;
                push @cand, $b;
                push @ratios, $b/$a;
            }
            my ($bm)=stats(@base);
            my ($cm)=stats(@cand);
            my ($r,$q1,$q3,$lo,$hi)=stats(@ratios);
            printf "DIAGNOSTIC_SUMMARY case=%s verbose=%s metric=%s baseline=%.3f candidate=%.3f ratio=%.4f q1=%.4f q3=%.4f min=%.4f max=%.4f\n",
                $case,$verbose,$metric,$bm,$cm,$r,$q1,$q3,$lo,$hi;
        }
    }
}
PERL
