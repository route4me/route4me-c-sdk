#!/usr/bin/env bash
set -euo pipefail
prefix=${1:?dependency prefix}
build=${2:?candidate build}
export PKG_CONFIG_PATH="$prefix/lib/pkgconfig${PKG_CONFIG_PATH:+:$PKG_CONFIG_PATH}"
base=9817267797abc72ad5506d07465e5995d5a9ccbc
tmp=$(mktemp -d)
git -c safe.directory="$PWD" fetch --quiet --depth=1 origin "$base"
mkdir "$tmp/source"
git -c safe.directory="$PWD" archive "$base" | tar -x -C "$tmp/source"
cmake -S "$tmp/source" -B "$tmp/base" -G Ninja -DCMAKE_C_COMPILER=gcc \
    -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$prefix" -DBUILD_TESTING=OFF
cmake --build "$tmp/base" --target route4me
printf 'BULK_ENV baseline=%s candidate=%s flags="-std=c23 -O3 -DNDEBUG" concurrency=1\n' \
    "$base" "$(git -c safe.directory="$PWD" rev-parse HEAD)"
uname -sm
gcc --version | head -n 1
getconf GNU_LIBC_VERSION
pkg-config --modversion libcurl json-c

transport='-Wl,--wrap=curl_easy_setopt,--wrap=curl_easy_perform'
hooks='-Wl,--wrap=json_object_is_type,--wrap=json_object_get_string_len,--wrap=json_object_array_get_idx,--wrap=json_object_to_json_string,--wrap=malloc,--wrap=calloc,--wrap=realloc,--wrap=free'
for mode in timing counted; do
    flags=(); if [[ $mode == counted ]]; then flags=(-DBULK_COUNTS); fi
    gcc -std=c23 -O3 -DNDEBUG "${flags[@]}" -I"$tmp/source/include" $(pkg-config --cflags libcurl json-c) \
        -c test/BulkTraversalStudy.c -o "$tmp/$mode.o"
    for variant in baseline candidate; do
        lib="$build/lib/libroute4me.a"; if [[ $variant == baseline ]]; then lib="$tmp/base/lib/libroute4me.a"; fi
        flags=("$transport"); if [[ $mode == counted ]]; then flags+=("$hooks"); fi
        gcc "$tmp/$mode.o" "$lib" "${flags[@]}" -Wl,-rpath,"$prefix/lib" $(pkg-config --libs libcurl json-c) \
            -o "$tmp/$variant-$mode"
    done
done

cat >"$tmp/work" <<'CASES'
ids 0 500000 valid
ids 1 5000 valid
ids 16 3800 valid
ids 256 400 valid
ids 4096 32 valid
ids 256 350000 int-first
ids 256 9000 empty-middle
ids 256 4500 null-last
route 0 650 valid
route 1 650 valid
route 16 400 valid
route 256 65 valid
route 4096 5 valid
raw 0 650 valid
raw 1 650 valid
raw 16 650 valid
raw 256 650 valid
raw 4096 650 valid
geo 0 650 valid
geo 1 650 valid
geo 16 650 valid
geo 64 450 valid
bytes 0 4000 valid
bytes 16 4000 valid
bytes 65536 60 valid
fragment 65536 60 valid
bytes 1048576 4 valid
fragment 1048576 4 valid
CASES
cp "$tmp/work" "$tmp/counts-work"
for type in int empty null object; do
    for position in first middle last; do echo "ids 16 1 $type-$position" >>"$tmp/counts-work"; done
done

while read -r family n iterations defect; do
    for variant in baseline candidate; do
        "$tmp/$variant-counted" "--$variant" "$family" "$n" 1 "$defect" |
            sed "s/\$/ variant=$variant/" | tee -a "$tmp/counts"
    done
done < "$tmp/counts-work"
awk '
$1=="BULK_COUNT" {
    for(i=2;i<=NF;i++){split($i,p,"="); a[p[1]]=p[2]}
    k=a["case"] "-" a["n"] "-" a["defect"];
    result=a["calls"] ":" a["indexes"] ":" a["mallocs"] ":" a["callocs"] ":" a["reallocs"] ":" a["frees"] ":" a["request_body_bytes"] ":" a["response_copy_bytes"] ":" a["callbacks"];
    if(a["variant"]=="baseline") baseline[k]=result; else if(!(k in baseline) || baseline[k]!=result) exit 1;
}' "$tmp/counts"

for round in {1..12}; do
    order="baseline candidate"; if ((round % 2==0)); then order="candidate baseline"; fi
    while read -r family n iterations defect; do
        for variant in $order; do
            row=$("$tmp/$variant-timing" --timing "$family" "$n" "$iterations" "$defect")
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
    for my $phase (qw(first warm cpu)) {
        my $val=$phase eq "first"?$f{first_ns}:$phase eq "warm"?$f{elapsed_ns}/$f{iterations}:$f{cpu_ns}/$f{iterations};
        $values{$k}{$phase}{$f{round}}{$f{variant}}=$val;
    }
}
for my $k (sort keys %values) {
    my($family,$size,$defect)=split m{/},$k;
    for my $phase (qw(first warm cpu)) {
        my (@base,@candidate,@ratio);
        for my $i (1..12) {
            my $pair=$values{$k}{$phase}{$i};
            die "missing pair" unless $pair->{baseline} && $pair->{candidate};
            push @base,$pair->{baseline}; push @candidate,$pair->{candidate}; push @ratio,$pair->{candidate}/$pair->{baseline};
        }
        @ratio=sort {$a<=>$b} @ratio;
        my $c=median(@candidate); my $units=$defect eq "valid" ? $size : 0;
        printf "BULK_SUMMARY case=%s n=%d defect=%s state=%s baseline_ns=%.2f candidate_ns=%.2f ratio=%.3f q1=%.3f q3=%.3f ns_per_unit=%.3f units_per_s=%.0f\n",
            $family,$size,$defect,$phase,median(@base),$c,median(@ratio),median(@ratio[0..5]),median(@ratio[6..11]),
            $units?$c/$units:0, $units?1e9*$units/$c:0;
    }
}
STATS
