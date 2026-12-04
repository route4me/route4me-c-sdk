#!/usr/bin/env bash
set -euo pipefail
prefix=$(cd "${1:?pinned dependencies}" && pwd)
export PATH="$prefix/bin:$PATH" PKG_CONFIG_PATH="$prefix/lib/pkgconfig" LD_LIBRARY_PATH="$prefix/lib"
export GIT_TERMINAL_PROMPT=0 LC_ALL=C
baseline=26cda47497a7f8069ab99743687a37431d998c77
scratch=$(mktemp -d "${RUNNER_TEMP:?hosted runner temporary directory}/ordinary-response112.XXXXXX")
src=$(pwd -P)
git init --bare -q "$scratch/remote"
git -c credential.helper= -C "$scratch/remote" fetch -q --depth=1 --no-tags https://github.com/route4me/route4me-c-sdk.git "$baseline"
[[ $(git -C "$scratch/remote" rev-parse FETCH_HEAD) == "$baseline" ]]
mkdir "$scratch/original"
git -C "$scratch/remote" archive "$baseline" | tar -x -C "$scratch/original"
printf 'Baseline %s; candidate %s; concurrency 1; one fresh process per sample\n' "$baseline" "$(git -c safe.directory="$src" rev-parse HEAD)"
uname -srmo
gcc --version
getconf GNU_LIBC_VERSION
getconf PAGESIZE
pkg-config --modversion libcurl json-c

flags=(-std=c11 -O3 -DNDEBUG -fno-lto "-I$scratch/original/include" "-I$prefix/include")
printf 'C11 caller flags: %s\n' "${flags[*]}"
gcc "${flags[@]}" -c test/OrdinaryResponseMemory.c -o "$scratch/native.o"
gcc "${flags[@]}" -DORDINARY_RSS=1 -c test/OrdinaryResponseMemory.c -o "$scratch/rss.o"
gcc "${flags[@]}" -DRESPONSE_COUNTERS=1 -c test/OrdinaryResponseMemory.c -o "$scratch/counts.o"
libs=($(pkg-config --libs libcurl json-c))
wrap=(-Wl,--wrap=curl_easy_setopt,--wrap=curl_easy_getinfo,--wrap=curl_easy_perform)
for build in baseline candidate; do
    source="$src"
    if [[ $build == baseline ]]; then source="$scratch/original"; fi
    cmake -S "$source" -B "$scratch/build-$build" -G Ninja -DCMAKE_C_COMPILER=gcc \
        -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$prefix" -DBUILD_TESTING=OFF
    cmake --build "$scratch/build-$build" --target route4me
    grep '^CMAKE_C_FLAGS_RELEASE:' "$scratch/build-$build/CMakeCache.txt"
    archive="$scratch/build-$build/lib/libroute4me.a"
    gcc "$scratch/native.o" "$archive" "${wrap[@]}" "${libs[@]}" -o "$scratch/$build-native"
    gcc "$scratch/rss.o" "$archive" "${wrap[@]}" "${libs[@]}" -o "$scratch/$build-rss"
    gcc "$scratch/counts.o" "$archive" "${wrap[@]}" -Wl,--wrap=realloc,--wrap=free \
        "${libs[@]}" -o "$scratch/$build-counts"
    "$scratch/$build-counts" "--$build" | sed -E "s/^((ORDINARY|RESPONSE)_[A-Z_]+) /\1 variant=$build /"
done

for round in {1..10}; do
    order=(baseline candidate)
    if ((round % 2 == 0)); then order=(candidate baseline); fi
    for workload in small one-16k fragment-16k irregular below boundary above large-boundary large-one replace; do
        case $workload in
            small) n=1400 ;;
            *16k|irregular) n=75 ;;
            large*|replace) n=5 ;;
            *) n=16 ;;
        esac
        for build in "${order[@]}"; do
            "$scratch/$build-native" --timing "$workload" "$n" |
                sed "s/^ORDINARY_TIMING /ORDINARY_TIMING variant=$build round=$round /" >> "$scratch/timing"
        done
    done
done
for round in {1..6}; do
    order=(baseline candidate)
    if ((round % 2 == 0)); then order=(candidate baseline); fi
    for workload in small below boundary large-boundary large-one replace; do
        for build in "${order[@]}"; do
            "$scratch/$build-rss" --rss "$workload" |
                sed "s/^ORDINARY_RSS /ORDINARY_RSS variant=$build round=$round /" >> "$scratch/rss"
        done
    done
done

# All timing and RSS samples come from distinct executions. Pair on runner, case and round.
perl - "$scratch/timing" "$scratch/rss" <<'PERL'
use strict;
use warnings;
my %sets;
while (<>) {
    my %f=/([a-z_]+)=([^\s]+)/g;
    if (/^ORDINARY_TIMING /) {
        for my $field (qw(first_ns elapsed_ns first_cpu_ns elapsed_cpu_ns)) {
            die "timing field $field missing" unless defined $f{$field};
            my $value=$f{$field};
            $value/=$f{iterations} if $field =~ /^elapsed/;
            $sets{"TIME case=$f{case} field=$field"}{$f{round}}{$f{variant}}=$value;
        }
    } elsif (/^ORDINARY_RSS /) {
        for my $field (qw(rss_kib peak_rss_kib arena_inuse arena_free mmap_bytes)) {
            die "RSS field $field missing" unless defined $f{$field};
            $sets{"MEMORY case=$f{case} phase=$f{phase} field=$field"}{$f{round}}{$f{variant}}=$f{$field};
        }
    }
}
sub quantile {
    my ($a,$q)=@_;
    my $x=$q*($#$a); my $j=int($x);
    return $a->[$j]+($x-$j)*(($a->[$j+1] // $a->[$j])-$a->[$j]);
}
my %from_init;
for my $key (keys %sets) {
    next unless $key =~ /^MEMORY case=(\S+) phase=(\S+) field=(rss_kib|peak_rss_kib)$/;
    my ($case,$phase,$field)=($1,$2,$3);
    next if $phase eq 'init';
    my $init=$sets{"MEMORY case=$case phase=init field=$field"} or die "missing init for $key";
    for my $round (1..6) {
        for my $variant (qw(baseline candidate)) {
            $from_init{"MEMORY case=$case phase=$phase field=${field}_from_init"}{$round}{$variant}=
                $sets{$key}{$round}{$variant} - $init->{$round}{$variant};
        }
    }
}
%sets=(%sets,%from_init);
for my $key (sort keys %sets) {
    my (@old,@new,@effect);
    my $timing=$key =~ /^TIME /;
    for my $round (1..($timing ? 10 : 6)) {
        my $row=$sets{$key}{$round};
        die "Missing pair $key $round" unless defined $row->{baseline} && defined $row->{candidate};
        push @old,$row->{baseline}; push @new,$row->{candidate};
        push @effect,$timing ? $row->{candidate}/$row->{baseline} : $row->{candidate}-$row->{baseline};
    }
    for (\@old,\@new,\@effect) { @$_=sort {$a<=>$b} @$_; }
    printf "ORDINARY_SUMMARY %s baseline=%.3f candidate=%.3f %s=%.3f q1=%.3f q3=%.3f min=%.3f max=%.3f\n",
        $key,quantile(\@old,0.5),quantile(\@new,0.5),($timing ? 'median_ratio':'median_delta'),
        map {quantile(\@effect,$_)} (0.5,0.25,0.75,0,1);
}
PERL
