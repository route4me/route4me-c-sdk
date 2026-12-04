#!/usr/bin/env bash
set -euo pipefail
prefix=${1:?dependency prefix}
build=${2:?candidate build}
export PKG_CONFIG_PATH="$prefix/lib/pkgconfig${PKG_CONFIG_PATH:+:$PKG_CONFIG_PATH}"
base=26cda47497a7f8069ab99743687a37431d998c77
tmp=$(mktemp -d)
git -c safe.directory="$PWD" fetch --quiet --depth=1 origin "$base"
mkdir "$tmp/source"
git -c safe.directory="$PWD" archive "$base" | tar -x -C "$tmp/source"
cmake -S "$tmp/source" -B "$tmp/base" -G Ninja -DCMAKE_C_COMPILER=gcc \
    -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$prefix" -DBUILD_TESTING=OFF
cmake --build "$tmp/base" --target route4me
printf 'RENDER_ENV baseline=%s candidate=%s flags="-std=c23 -O3 -DNDEBUG" concurrency=1\n' \
    "$base" "$(git -c safe.directory="$PWD" rev-parse HEAD)"
uname -sm
gcc --version | head -n 1
getconf GNU_LIBC_VERSION
pkg-config --modversion libcurl json-c

transport='-Wl,--wrap=curl_easy_setopt,--wrap=curl_easy_perform'
hooks='-Wl,--wrap=json_tokener_parse,--wrap=json_object_get_string,--wrap=malloc,--wrap=calloc,--wrap=realloc,--wrap=free'
for mode in timing counted; do
    flags=(); if [[ $mode == counted ]]; then flags=(-DRENDER_COUNTS); fi
    gcc -std=c23 -O3 -DNDEBUG "${flags[@]}" -I"$tmp/source/include" $(pkg-config --cflags libcurl json-c) \
        -c test/LegacyRenderStudy.c -o "$tmp/$mode.o"
    for variant in baseline candidate; do
        lib="$build/lib/libroute4me.a"; if [[ $variant == baseline ]]; then lib="$tmp/base/lib/libroute4me.a"; fi
        flags=("$transport"); if [[ $mode == counted ]]; then flags+=("$hooks"); fi
        gcc "$tmp/$mode.o" "$lib" "${flags[@]}" -Wl,-rpath,"$prefix/lib" $(pkg-config --libs libcurl json-c) \
            -o "$tmp/$variant-$mode"
    done
done

for variant in baseline candidate; do
    "$tmp/$variant-counted" "--$variant" agreement 0 1 >"$tmp/agreement-$variant"
done
diff -u "$tmp/agreement-baseline" "$tmp/agreement-candidate"
cat "$tmp/agreement-baseline"
for family in leading-array compact-array exact-array leading-object compact-object exact-object strict-leading-array; do
    for n in 0 1 16 256 4096; do
        case $n in
            0|1) iterations=1800 ;;
            16) iterations=600 ;;
            256) iterations=50 ;;
            4096) iterations=4 ;;
        esac
        echo "$family $n $iterations" >>"$tmp/work"
    done
done
for family in string leading-integer null malformed; do echo "$family 1 1800" >>"$tmp/work"; done
while read -r family n iterations; do
    for variant in baseline candidate; do
        "$tmp/$variant-counted" "--$variant" "$family" "$n" 1 |
            sed "s/\$/ variant=$variant/" | tee -a "$tmp/counts"
    done
done <"$tmp/work"
awk '
$1=="RENDER_COUNT" {
    for(i=2;i<=NF;i++){split($i,p,"="); a[p[1]]=p[2]}
    k=a["case"] "-" a["n"];
    v=a["rc"] ":" a["wire_bytes"] ":" a["parses"] ":" a["mallocs"] ":" a["callocs"] ":" a["reallocs"] ":" a["frees"];
    if(a["variant"]=="baseline") baseline[k]=v; else if(!(k in baseline) || baseline[k]!=v) exit 1;
}' "$tmp/counts"

for round in {1..12}; do
    order="baseline candidate"; if ((round % 2==0)); then order="candidate baseline"; fi
    while read -r family n iterations; do
        for variant in $order; do
            row=$("$tmp/$variant-timing" --timing "$family" "$n" "$iterations")
            printf '%s round=%s variant=%s\n' "$row" "$round" "$variant" >>"$tmp/pairs"
        done
    done < "$tmp/work"
done
cat "$tmp/pairs"
perl - "$tmp/pairs" <<'STATS'
use strict;
use warnings;
my %values;
sub median { my @n=sort {$a<=>$b} @_; return (@n%2) ? $n[@n/2] : ($n[@n/2-1]+$n[@n/2])/2; }
while (<>) {
    chomp;
    my (undef,@pairs)=split / /;
    my %f=map {split /=/,$_,2} @pairs;
    my $k=join "/", @f{qw(case n defect)};
    for my $phase (qw(first first_cpu warm cpu)) {
        my $val=$phase eq "first"?$f{first_ns}:$phase eq "first_cpu"?$f{first_cpu_ns}:$phase eq "warm"?$f{elapsed_ns}/$f{iterations}:$f{cpu_ns}/$f{iterations};
        $values{$k}{$phase}{$f{round}}{$f{variant}}=$val;
    }
}
for my $k (sort keys %values) {
    my($family,$size,$defect)=split m{/},$k;
    for my $phase (qw(first first_cpu warm cpu)) {
        my (@base,@candidate,@ratio);
        for my $i (1..12) {
            my $pair=$values{$k}{$phase}{$i};
            die "missing pair" unless $pair->{baseline} && $pair->{candidate};
            push @base,$pair->{baseline}; push @candidate,$pair->{candidate}; push @ratio,$pair->{candidate}/$pair->{baseline};
        }
        @ratio=sort {$a<=>$b} @ratio;
        my $c=median(@candidate); my $units=$defect eq "valid" ? $size : 0;
        printf "RENDER_SUMMARY case=%s n=%d defect=%s state=%s baseline_ns=%.2f candidate_ns=%.2f ratio=%.3f q1=%.3f q3=%.3f ns_per_unit=%.3f units_per_s=%.0f\n",
            $family,$size,$defect,$phase,median(@base),$c,median(@ratio),median(@ratio[0..5]),median(@ratio[6..11]),
            $units?$c/$units:0, $units?1e9*$units/$c:0;
    }
}
STATS
