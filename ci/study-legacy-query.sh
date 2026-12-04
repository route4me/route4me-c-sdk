#!/usr/bin/env bash
set -euo pipefail
prefix=$(cd "${1:?dependency prefix}" && pwd)
export PATH="$prefix/bin:$PATH" PKG_CONFIG_PATH="$prefix/lib/pkgconfig" LD_LIBRARY_PATH="$prefix/lib"
export GIT_TERMINAL_PROMPT=0 LC_ALL=C
base=f881f3cb588726ca055af4cb79544675b72389f7
scratch=$(mktemp -d "${RUNNER_TEMP:?hosted runner}/legacy-query110.XXXXXX")
src=$(pwd -P)
head=$(git -c safe.directory="$src" rev-parse HEAD)
git init --bare -q "$scratch/upstream"
git -c credential.helper= -C "$scratch/upstream" fetch -q --depth=1 --no-tags https://github.com/route4me/route4me-c-sdk.git "$base"
[[ $(git -C "$scratch/upstream" rev-parse FETCH_HEAD) == "$base" ]]
mkdir "$scratch/baseline" "$scratch/candidate"
git -C "$scratch/upstream" archive "$base" | tar -x -C "$scratch/baseline"
git -c safe.directory="$src" archive "$head" | tar -x -C "$scratch/candidate"
printf 'CURSOR_ENV baseline=%s candidate=%s old_header=%s; serial workload; C11 caller, GCC Release library\n' "$base" "$head" "$base"
uname -srmo
gcc --version
getconf GNU_LIBC_VERSION
pkg-config --modversion libcurl json-c
flags=(-std=c11 -O3 -DNDEBUG -fno-lto "-I$scratch/baseline/include" "-I$prefix/include")
gcc "${flags[@]}" -c test/LegacyCursorStudy.c -o "$scratch/caller.o"
gcc "${flags[@]}" -DCURSOR_COUNTERS=1 -c test/LegacyCursorStudy.c -o "$scratch/caller-counts.o"
gcc "${flags[@]}" -c test/LegacyCursorCounters.c -o "$scratch/counters.o"
libs=($(pkg-config --libs libcurl json-c))
transport=(-Wl,--wrap=curl_easy_setopt,--wrap=curl_easy_perform)
for v in baseline candidate; do
    for kind in native counts; do
        # The archival source stays untouched; expose the same private builder only inside this temporary build.
        cp -a "$scratch/$v" "$scratch/source-$v-$kind"
        copy="$scratch/source-$v-$kind"
        perl - "$copy/src/route4me.c" "$v" "$kind" <<'ADAPTER'
use strict;
use warnings;
my ($file,$variant,$kind)=@ARGV;
open my $in,'<',$file or die $!;
local $/; my $s=<$in>; close $in;
my $old=($variant eq 'baseline');
my $decl=$old ? 'static void make_arg(char *url, json_object* params)' :
                 'static int make_arg(char *url, size_t capacity, json_object *params)';
if ($kind eq 'counts') {
    my $inner=$decl; $inner=~s/make_arg/cursor_inner/;
    $s=~s/\Q$decl\E/$inner/ or die "missing builder";
    my $delegated=$old ? 'cursor_inner(url, params);' : 'int result=cursor_inner(url, capacity, params);';
    my $finish=$old ? '' : 'return result;';
    my $bridge="extern void cursor_enter(char *), cursor_leave(char *);\n$decl\n{\n".
        "    cursor_enter(url);\n    $delegated\n    cursor_leave(url);\n    $finish\n}\n\n";
    $s=~s/static size_t append_bytes\(/$bridge . 'static size_t append_bytes('/e or die "missing insertion point";
}
my $call=$old ? '(void)capacity; make_arg(url, params); return 0;' : 'return make_arg(url, capacity, params);';
$s.="\nint cursor_study_make(char *url, size_t capacity, json_object *params)\n{\n    $call\n}\n";
open my $out,'>',$file or die $!; print {$out} $s or die $!; close $out;
ADAPTER
        extra=()
        if [[ $kind == counts ]]; then
            extra+=("-DCMAKE_C_FLAGS=-fno-builtin-strcat -fno-builtin-strncat -fno-builtin-strlen")
        fi
        build="$scratch/build-$v-$kind"
        cmake -S "$copy" -B "$build" -G Ninja -DCMAKE_C_COMPILER=gcc -DCMAKE_BUILD_TYPE=Release \
            -DCMAKE_PREFIX_PATH="$prefix" -DBUILD_TESTING=OFF "${extra[@]}"
        cmake --build "$build" --target route4me
        grep '^CMAKE_C_FLAGS_RELEASE:' "$build/CMakeCache.txt"
        wraps=("${transport[@]}")
        objects=("$scratch/caller.o")
        if [[ $kind == counts ]]; then
            objects=("$scratch/caller-counts.o" "$scratch/counters.o")
            for f in strcat strncat strlen malloc calloc realloc free json_object_to_json_string; do wraps+=("-Wl,--wrap=$f"); done
        fi
        gcc "${objects[@]}" "$build/lib/libroute4me.a" "${wraps[@]}" "${libs[@]}" -o "$scratch/$v-$kind"
    done
    "$scratch/$v-counts" --counts | sed "s/^CURSOR_COUNTS /CURSOR_COUNTS variant=$v /"
done
for r in {1..12}; do
    order=(baseline candidate)
    if ((r%2==0)); then order=(candidate baseline); fi
    for phase in timing builder; do
        cases=(one three gps-sparse gps-full strict)
        n=2000
        if [[ $phase == builder ]]; then cases=(zero one three gps-sparse gps-full text); n=12000; fi
        for work in "${cases[@]}"; do
            for v in "${order[@]}"; do
                "$scratch/$v-native" --"$phase" "$work" "$n" | sed "s/^CURSOR_TIMING /CURSOR_TIMING round=$r variant=$v /" >> "$scratch/timing"
            done
        done
    done
done
perl - "$scratch/timing" <<'SUMMARY'
use strict; use warnings;
my %data;
while (<>) {
    next unless /^CURSOR_TIMING /;
    my %f=/([a-z_]+)=([^\s]+)/g;
    for my $metric (qw(first_ns first_cpu_ns elapsed_ns elapsed_cpu_ns)) {
        my $v=$f{$metric} // die "missing $metric";
        $v/=$f{iterations} if $metric =~ /^elapsed/;
        $data{"scope=$f{scope} case=$f{case} field=$metric"}{$f{round}}{$f{variant}}=$v;
    }
}
die "incomplete study" unless keys(%data)==44;
sub quant {my($a,$q)=@_;my $x=$q*$#$a;my $i=int($x);return $a->[$i]+($x-$i)*(($a->[$i+1] // $a->[$i])-$a->[$i]);}
for my $key (sort keys %data) {
    my (@o,@n,@ratio);
    for (1..12) {
        my $old=$data{$key}{$_}{baseline} // die "missing baseline";
        my $new=$data{$key}{$_}{candidate} // die "missing candidate";
        push @o,$old; push @n,$new; push @ratio,$new/$old;
    }
    for (\@o,\@n,\@ratio) { @$_=sort {$a<=>$b} @$_; }
    printf "CURSOR_SUMMARY %s baseline_ns=%.3f candidate_ns=%.3f ratio=%.3f q1=%.3f q3=%.3f min=%.3f max=%.3f\n",
        $key,quant(\@o,.5),quant(\@n,.5),map {quant(\@ratio,$_)} (.5,.25,.75,0,1);
}
SUMMARY
