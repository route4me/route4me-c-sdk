#!/usr/bin/env bash
set -euo pipefail
prefix=$(cd "${1:?release dependencies}" && pwd)
export PATH="$prefix/bin:$PATH" PKG_CONFIG_PATH="$prefix/lib/pkgconfig" LD_LIBRARY_PATH="$prefix/lib"
scratch=$(mktemp -d "${RUNNER_TEMP:?hosted runner temporary directory}/accessor111.XXXXXX")
header=6b79a95ac7da89c481dea9e112c33403b460da5b
src=$(pwd -P)
git init --bare -q "$scratch/header-repo"
git -c credential.helper= -C "$scratch/header-repo" fetch -q --depth=1 --no-tags https://github.com/route4me/route4me-c-sdk.git "$header"
[[ $(git -C "$scratch/header-repo" rev-parse FETCH_HEAD) == "$header" ]]
mkdir "$scratch/header"
git -C "$scratch/header-repo" show "$header:include/route4me.h" > "$scratch/header/route4me.h"
printf 'Caller header %s; current library %s; one process/thread at a time\n' "$header" "$(git -c safe.directory="$src" rev-parse HEAD)"
uname -srmo
gcc --version
getconf GNU_LIBC_VERSION
pkg-config --modversion libcurl json-c
cmake -S . -B "$scratch/build" -G Ninja -DCMAKE_C_COMPILER=gcc -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF -DCMAKE_PREFIX_PATH="$prefix"
cmake --build "$scratch/build" --target route4me
export LC_ALL=C
gcc_args=(-std=c11 -O3 -DNDEBUG -fno-lto "-I$scratch/header" "-I$prefix/include")
printf 'Consumer flags: %s\n' "${gcc_args[*]}"
grep '^CMAKE_C_FLAGS_RELEASE:' "$scratch/build/CMakeCache.txt"
common_wrap=(-Wl,--wrap=curl_easy_setopt,--wrap=curl_easy_perform)
counter_wrap=(malloc calloc realloc free json_tokener_parse_ex json_tokener_parse json_object_get_string json_object_array_get_idx json_object_object_get_ex json_object_get_int strlen strcmp)
libs=($(pkg-config --libs libcurl json-c))
for variant in native counts; do
    flags=() extra=() wrappers=("${common_wrap[@]}")
    if [[ $variant == counts ]]; then
        flags+=(-DACCESS_COUNTERS=1)
        extra+=(test/AccessorStudyCounters.c)
        for symbol in "${counter_wrap[@]}"; do wrappers+=("-Wl,--wrap=$symbol"); done
    fi
    gcc "${gcc_args[@]}" "${flags[@]}" test/AccessorStudy.c "${extra[@]}" \
        "$scratch/build/lib/libroute4me.a" "${wrappers[@]}" "${libs[@]}" -o "$scratch/$variant"
done
sizes=(0 1 16 256 4096)
for mode in strict-get legacy-get; do
    for n in "${sizes[@]}"; do "$scratch/counts" "$mode" "$n" 0; done
done
for round in {1..10}; do
    modes=(strict-get legacy-get)
    sizes=(0 1 16 256 4096)
    if ((round % 2 == 0)); then modes=(legacy-get strict-get); sizes=(4096 256 16 1 0); fi
    for n in "${sizes[@]}"; do
        for mode in "${modes[@]}"; do
            "$scratch/native" "$mode" "$n" "$round" | sed "s/^ACCESS_TIME /ACCESS_TIME round=$round /"
        done
    done
done > "$scratch/timing"
perl - "$scratch/timing" <<'PERL'
use strict;
use warnings;
my (%times, %pairs);
open my $fh, '<', shift or die $!;
while (<$fh>) {
    my %f = /(\w+)=([^\s]+)/g;
    for my $clock (qw(cpu wall)) {
        my $key = join " ", "mode=$f{mode}", "n=$f{n}", "phase=$f{phase}", "state=$f{state}", "clock=$clock";
        my $v = $f{$clock} / $f{count};
        push @{$times{$key}}, $v;
        $pairs{join " ", $f{mode}, $f{n}, $f{state}, $clock, $f{round}}{$f{phase}}=$v;
    }
}
sub quant {
    my ($a, $p)=@_;
    my $idx=$p*($#$a); my $j=int($idx);
    return $a->[$j]+($idx-$j)*(($a->[$j+1] // $a->[$j])-$a->[$j]);
}
sub report {
    my ($kind,$key,$values)=@_;
    my @a=sort {$a<=>$b} @$values;
    die "missing repetitions for $key" unless @a==10;
    printf "%s %s median=%.3f q1=%.3f q3=%.3f min=%.3f max=%.3f\n",
        $kind,$key,map {quant(\@a,$_)} (0.5,0.25,0.75,0,1);
}
for my $key (sort keys %times) { report("ACCESS_NS_PER_OP",$key,$times{$key}); }
my %delta;
for my $key (keys %pairs) {
    my ($mode,$n,$state,$clock,$r)=split / /,$key;
    next unless $state eq 'warm';
    for my $pair (['getters','cached'],['walk-get','walk-cached']) {
        my ($a,$b)=@$pair;
        push @{$delta{"mode=$mode n=$n compare=$a-minus-$b clock=$clock"}},$pairs{$key}{$a}-$pairs{$key}{$b};
    }
}
for my $key (sort keys %delta) { report("ACCESS_PAIRED_DELTA_NS",$key,$delta{$key}); }
PERL
