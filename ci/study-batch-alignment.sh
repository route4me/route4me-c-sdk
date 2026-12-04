#!/usr/bin/env bash
set -euo pipefail
prefix=${1:?Release dependency prefix}
export PATH="$prefix/bin:$PATH" PKG_CONFIG_PATH="$prefix/lib/pkgconfig" LD_LIBRARY_PATH="$prefix/lib"
scratch=$(mktemp -d)
base=14513463459503093f88096256df6d1290e96d7a
git -c safe.directory="$PWD" fetch --quiet --depth=1 origin "$base"
git -c safe.directory="$PWD" diff --exit-code "$base" HEAD -- src include
mkdir "$scratch/old"
git -c safe.directory="$PWD" show "$base:include/route4me.h" >"$scratch/old/route4me.h"
printf 'CONTROL_ENV baseline=%s study=%s threads=1 repeats=10 flags="-std=c23 -O3 -DNDEBUG"\n' "$base" "$(git -c safe.directory="$PWD" rev-parse HEAD)"
uname -sm
gcc --version | head -1
getconf GNU_LIBC_VERSION
pkg-config --modversion libcurl json-c

cmake -S . -B "$scratch/build" -G Ninja -DCMAKE_C_COMPILER=gcc -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_PREFIX_PATH="$prefix" -DBUILD_TESTING=OFF
cmake --build "$scratch/build" --target route4me
grep '^CMAKE_C_FLAGS_RELEASE:' "$scratch/build/CMakeCache.txt"
lib="$scratch/build/lib/libroute4me.a"
common=(-std=c23 -O3 -DNDEBUG "-I$scratch/old" "-I$prefix/include")
wrap=(-Wl,--wrap=curl_easy_setopt,--wrap=curl_easy_perform)
libs=($(pkg-config --libs libcurl json-c))
gcc "${common[@]}" test/BatchAlignmentStudy.c "$lib" "${wrap[@]}" "${libs[@]}" -o "$scratch/native"
gcc "${common[@]}" -DCONTROL_COUNTS test/BatchAlignmentStudy.c "$lib" "${wrap[@]}" \
    -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc,--wrap=free,--wrap=json_tokener_get_parse_end,--wrap=json_object_array_get_idx,--wrap=curl_mime_data \
    "${libs[@]}" -o "$scratch/counted"

# Ask this Release compiler about only the two named public-source regions.
gcc -std=c23 -O3 -DNDEBUG -Iinclude $(pkg-config --cflags libcurl json-c) -fopt-info-vec-all="$scratch/remarks" \
    -c src/route4me.c -o "$scratch/remarks.o"
for name in append_bytes add_route_notes; do
    read -r lo hi < <(awk -v name="$name" \
        '$0 ~ ("^(static size_t |int )" name "\\(") {lo=NR} lo && /^}/ {print lo, NR; exit}' src/route4me.c)
    awk -F: -v lo="$lo" -v hi="$hi" -v name="$name" \
        '$1 ~ /route4me[.]c$/ && $2>=lo && $2<=hi {print "CONTROL_VEC function=" name " " $0; seen=1}
         END {if (!seen) print "CONTROL_VEC function=" name " no remark at this source range"}' "$scratch/remarks" |
        sort -u
done
nm -S --defined-only "$scratch/remarks.o" | awk '$4 ~ /^(append_bytes|read_http_resp|add_route_notes)([.]|$)/ {print "CONTROL_SYMBOL bytes_hex=" $2 " symbol=" $4}'
size "$scratch/remarks.o"

# Fields are family, label, units, groups, source offset, callback bytes, note tail, distribution, iterations and reference.
for kind in simple nested; do
    pattern=0; if [[ $kind == nested ]]; then pattern=1; fi
    for n in 0 1 16 1024; do
        groups="1"; if ((n==16)); then groups="1 4 16"; fi
        if ((n==1024)); then groups="1 4 16 64"; fi
        count=160; if ((n==1024)); then count=22; fi
        for g in $groups; do echo "route $kind-$n-g$g $n $g 0 0 0 $pattern $count $kind-$n-g1"; done
    done
done > "$scratch/work"
for n in 63 64 65 4095 4096 4097 65535 65536 65537; do
    count=500; if ((n>10000)); then count=65; fi
    for offset in 0 1 15 31; do
        for chunk in 0 4096; do
            if ((chunk && n<4097)); then continue; fi
            echo "bytes copy-$n-o$offset-c$chunk $n 1 $offset $chunk 0 0 $count copy-$n-o0-c0"
        done
    done
done >> "$scratch/work"
for n in 4097 65537; do
    for offset in 0 1; do
        for chunk in 64 251; do
            echo "bytes copy-$n-o$offset-c$chunk $n 1 $offset $chunk 0 0 65 copy-$n-o0-c0"
        done
    done
done >> "$scratch/work"
for n in 8 4096; do
    for spec in '0 0 0' '1 1 0' '0 31 1' '0 32 1' '0 33 1' '15 32 1' '31 32 1' '0 4096 0' '0 4096 1' '31 4096 1'; do
        read -r off tail pattern <<<"$spec"
        echo "note note-$n-o$off-t$tail-p$pattern $n 1 $off 0 $tail $pattern 350 note-$n-o0-t0-p0"
    done
done >> "$scratch/work"
echo 'note note-invalid 8 1 1 0 33 1 350 note-invalid' >> "$scratch/work"
while read -r family label n split offset chunk tail pattern reps reference; do
    "$scratch/counted" --counts "$family" "$label" "$n" "$split" "$offset" "$chunk" "$tail" "$pattern" 1
done < "$scratch/work"
if command -v perf >/dev/null; then
    if perf stat -e branches,branch-misses,cache-references,cache-misses -o "$scratch/events" -- \
        "$scratch/native" --timing route perf-sample 1024 1 0 0 0 1 22 >/dev/null 2>"$scratch/perf-error"; then
        cat "$scratch/events"
    else echo 'CONTROL_EVENTS unavailable to this hosted process; using CPU and wall clocks'; fi
else echo 'CONTROL_EVENTS perf unavailable; using CPU and wall clocks'; fi

for round in {1..10}; do
    if ((round%2)); then cat "$scratch/work"; else tac "$scratch/work"; fi |
    while read -r family label n split offset chunk tail pattern reps reference; do
        result=$("$scratch/native" --timing "$family" "$label" "$n" "$split" "$offset" "$chunk" "$tail" "$pattern" "$reps")
        printf '%s round=%s reference=%s\n' "$result" "$round" "$reference" >> "$scratch/timing"
    done
done
cat "$scratch/timing"
perl - "$scratch/timing" <<'PERL'
use strict;
use warnings;
my (%data,%about);
while (<>) {
    my %f=/(\w+)=([^\s]+)/g; my $k=$f{case}; $about{$k}=[@f{qw(reference n input_bytes family)}];
    for my $p(qw(setup first first_cpu wall cpu)) {
        my $v=$p eq "setup"?$f{setup_ns}:$p eq "first"?$f{first_ns}:$p eq "first_cpu"?$f{first_cpu_ns}:
              $p eq "wall"?$f{elapsed_ns}/$f{iterations}:$f{cpu_ns}/$f{iterations};
        $data{$k}{$p}{$f{round}}=$v;
    }
}
sub quant { my($a,$p)=@_; my $index=$p*$#$a; my $i=int($index); return $a->[$i]+($index-$i)*(($a->[$i+1]//$a->[$i])-$a->[$i]); }
for my $k (sort keys %about) {
    my($ref,$n,$bytes,$family)=@{$about{$k}};
    for my $phase(qw(setup first first_cpu wall cpu)) {
        my(@t,@r);
        for(1..10) { my $v=$data{$k}{$phase}{$_}; my $b=$data{$ref}{$phase}{$_}; die 'missing sample' unless $v && $b; push @t,$v; push @r,$v/$b; }
        @t=sort {$a<=>$b} @t; @r=sort {$a<=>$b} @r;
        my $median=quant(\@t,0.5);
        printf "CONTROL_SUMMARY case=%s family=%s phase=%s median_ns=%.1f q1_ns=%.1f q3_ns=%.1f reference=%s ratio=%.3f q1=%.3f q3=%.3f ns_per_unit=%.3f ns_per_input_byte=%.3f\n",
          $k,$family,$phase,$median,quant(\@t,0.25),quant(\@t,0.75),$ref,quant(\@r,0.5),quant(\@r,0.25),quant(\@r,0.75),
          $n?$median/$n:0,$bytes?$median/$bytes:0;
    }
}
PERL
