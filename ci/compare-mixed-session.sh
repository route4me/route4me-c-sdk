#!/usr/bin/env bash
set -euo pipefail
prefix=${1:?dependency prefix}
build=${2:?Release build directory}
scratch=$(mktemp -d)
export PATH="$prefix/bin:$PATH"
export PKG_CONFIG_PATH="$prefix/lib/pkgconfig${PKG_CONFIG_PATH:+:$PKG_CONFIG_PATH}"
prior=dcac4046ac3315d0a9ce86de1b0a7f7f4154ad97
git -c safe.directory="$PWD" fetch --quiet --depth=1 origin "$prior"
git -c safe.directory="$PWD" show "$prior:include/route4me.h" > "$scratch/route4me.h"
printf 'MIXED_ENV prior_header=%s revision=%s release="-O3 -DNDEBUG -std=c23" concurrency=1\n' \
    "$prior" "$(git -c safe.directory="$PWD" rev-parse HEAD)"
gcc --version | head -n 1
getconf GNU_LIBC_VERSION
pkg-config --modversion libcurl json-c
uname -sm
flags=(-std=c23 -O3 -DNDEBUG -I"$scratch")
cflags=($(pkg-config --cflags libcurl json-c))
libs=($(pkg-config --libs libcurl json-c))
transport=-Wl,--wrap=curl_easy_reset,--wrap=curl_easy_setopt,--wrap=curl_easy_perform,--wrap=curl_slist_free_all,--wrap=curl_mime_free
extra=-Wl,--wrap=curl_slist_append,--wrap=curl_mime_init,--wrap=curl_mime_addpart,--wrap=malloc,--wrap=calloc,--wrap=realloc,--wrap=free
gcc "${flags[@]}" "${cflags[@]}" -DMIXED_STUDY=1 -c test/MixedSessionTest.c -o "$scratch/caller.o"
for variant in timing counters; do
    switches=()
    wrap=()
    if [[ $variant == counters ]]; then switches=(-DMIXED_COUNTERS=1); wrap=("$extra"); fi
    gcc "${flags[@]}" "${cflags[@]}" "${switches[@]}" ci/mixed-session-study.c "$scratch/caller.o" \
        "$build/lib/libroute4me.a" "$transport" "${wrap[@]}" -Wl,-rpath,"$prefix/lib" "${libs[@]}" -o "$scratch/$variant"
done
gcc "${flags[@]}" "${cflags[@]}" ci/mixed-header-study.c -Wl,-rpath,"$prefix/lib" "${libs[@]}" -o "$scratch/header"
for shape in grouped alternating; do
    for policy in reuse rebuild; do "$scratch/counters" "$shape" "$policy" 8; done
done
for round in {1..12}; do
    shapes="grouped alternating patch"
    policies="reuse rebuild"
    headers="fresh reuse construct"
    if ((round % 2 == 0)); then
        shapes="patch alternating grouped"; policies="rebuild reuse"; headers="construct reuse fresh"
    fi
    for shape in $shapes; do
        for p in $policies; do
            for n in 1 256; do
                line=$("$scratch/timing" "$shape" "$p" "$n")
                printf '%s round=%s\n' "$line" "$round" | tee -a "$scratch/samples"
            done
        done
    done
    for p in $policies; do
        line=$("$scratch/timing" --prepare "$p" 30000)
        printf '%s round=%s\n' "$line" "$round" | tee -a "$scratch/samples"
    done
    for h in $headers; do
        line=$("$scratch/header" "$h")
        printf '%s round=%s\n' "$line" "$round" | tee -a "$scratch/samples"
    done
done
perl - "$scratch/samples" <<'PERL'
use strict;
use warnings;
my %samples;
while (<>) {
    my %f=/([a-z_]+)=([^\s]+)/g;
    my ($key,$operations);
    if (/^MIXED_TIME /) { $key="$f{order}-$f{policy}-$f{n}"; $operations=$f{requests}; }
    elsif (/^MIXED_PREP /) { $key="caller-$f{policy}"; $operations=$f{n}; }
    elsif (/^MIXED_HEADER /) { $key="header-$f{mode}"; $operations=$f{n}; }
    else { next; }
    $samples{$key}{$f{round}}=[$f{wall_ns}/$operations,$f{cpu_ns}/$operations];
}
sub stats {
    my @v=sort {$a<=>$b} @_;
    die "Expected twelve samples" unless @v==12;
    return (($v[5]+$v[6])/2,($v[2]+$v[3])/2,($v[8]+$v[9])/2);
}
for my $key (sort keys %samples) {
    my @w=map {$samples{$key}{$_}[0]} 1..12;
    my @c=map {$samples{$key}{$_}[1]} 1..12;
    printf "MIXED_SUMMARY case=%s wall_ns=%.1f wall_q1=%.1f wall_q3=%.1f cpu_ns=%.1f cpu_q1=%.1f cpu_q3=%.1f\n",
        $key,stats(@w),stats(@c);
}
for my $pair (["alternating-reuse-256","grouped-reuse-256"],["alternating-rebuild-256","alternating-reuse-256"],
              ["grouped-rebuild-256","grouped-reuse-256"],["patch-rebuild-256","patch-reuse-256"],["header-reuse","header-fresh"],
              ["caller-rebuild","caller-reuse"],["header-construct","patch-reuse-256"]) {
    my ($a,$b)=@$pair;
    my @w=map {$samples{$a}{$_}[0]/$samples{$b}{$_}[0]} 1..12;
    my @c=map {$samples{$a}{$_}[1]/$samples{$b}{$_}[1]} 1..12;
    printf "MIXED_RATIO a=%s b=%s wall=%.3f q1=%.3f q3=%.3f cpu=%.3f cpu_q1=%.3f cpu_q3=%.3f\n",$a,$b,stats(@w),stats(@c);
}
PERL
