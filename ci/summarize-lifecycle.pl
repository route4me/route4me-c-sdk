use strict;
use warnings;

sub med {
    my @v=sort { $a <=> $b } @_;
    die "Expected twelve samples" unless @v == 12;
    return ($v[5]+$v[6])/2;
}
sub quartiles {
    my @v=sort { $a <=> $b } @_;
    die "Expected twelve samples" unless @v == 12;
    return (($v[2]+$v[3])/2,($v[8]+$v[9])/2);
}
my %sample;
my %curl;
while (<>) {
    my %f=/([a-z_]+)=([^\s]+)/g;
    my ($variant,$case,$round)=($f{variant},"$f{mode}-$f{work}",$f{round});
    if ($f{diagnostic}) {
        for my $stage (qw(curl_global_init curl_easy_init curl_easy_cleanup curl_global_cleanup)) {
            $curl{$variant}{$case}{$stage}{$round}=[$f{"${stage}_wall_ns"},$f{"${stage}_cpu_ns"}];
        }
        next;
    }
    my $r=$sample{$variant}{$case}{$round}={};
    $r->{process}=[$f{outer_wall_ns},$f{outer_cpu_ns}];
    $r->{launch_to_main}=[$f{entry_mono_ns}-$f{launch_ns},$f{entry_cpu_ns}];
    $r->{output_exit_wait}=[$f{reap_ns}-$f{before_output_mono_ns},$f{outer_cpu_ns}-$f{before_output_cpu_ns}];
    next if $f{mode} eq "load";
    for my $stage (qw(setup init first_request first_consume cleanup)) {
        $r->{$stage}=[$f{"${stage}_wall_ns"},$f{"${stage}_cpu_ns"}];
    }
    if ($f{n}>1) {
        for my $stage (qw(remaining_request remaining_consume)) {
            $r->{$stage}=[$f{"${stage}_wall_ns"}/($f{n}-1), $f{"${stage}_cpu_ns"}/($f{n}-1)];
        }
    }
}
my @cases=qw(load-none once-small once-redirect reuse-small cycles-small reuse-redirect cycles-redirect);
for my $v (sort keys %curl) {
    for my $case (sort keys %{$curl{$v}}) {
        for my $stage (sort keys %{$curl{$v}{$case}}) {
            my $s=$curl{$v}{$case}{$stage};
            printf "LIFECYCLE_CURL_STAGE variant=%s case=%s stage=%s wall_ns=%.0f cpu_ns=%.0f\n",
                $v,$case,$stage,med(map {$s->{$_}[0]} 1..12),med(map {$s->{$_}[1]} 1..12);
        }
    }
}
for my $case (@cases) {
    my @variants=$case eq 'load-none' ? qw(bare baseline merged) : qw(baseline merged);
    for my $v (@variants) {
        my $rounds=$sample{$v}{$case};
        for my $stage (sort keys %{$rounds->{1}}) {
            my @w=map {$rounds->{$_}{$stage}[0]} 1..12;
            my @c=map {$rounds->{$_}{$stage}[1]} 1..12;
            printf "LIFECYCLE_STAGE variant=%s case=%s stage=%s wall_ns=%.0f wall_q1=%.0f wall_q3=%.0f cpu_ns=%.0f cpu_q1=%.0f cpu_q3=%.0f\n",
                $v,$case,$stage,med(@w),quartiles(@w),med(@c),quartiles(@c);
        }
    }
    for my $stage (sort keys %{$sample{merged}{$case}{1}}) {
        next unless $stage =~ /^(process|init|first_request|remaining_request|cleanup)$/;
        my @wall=map {$sample{merged}{$case}{$_}{$stage}[0]/$sample{baseline}{$case}{$_}{$stage}[0]} 1..12;
        my @cpu=map {$sample{merged}{$case}{$_}{$stage}[1]/$sample{baseline}{$case}{$_}{$stage}[1]} 1..12;
        printf "LIFECYCLE_RATIO case=%s stage=%s metric=merged_over_baseline wall=%.3f q1=%.3f q3=%.3f cpu=%.3f\n",
            $case,$stage,med(@wall),quartiles(@wall),med(@cpu);
    }
}
for my $work (qw(small redirect)) {
    for my $variant (qw(baseline merged)) {
        my @wall=map {$sample{$variant}{"cycles-$work"}{$_}{process}[0]/$sample{$variant}{"reuse-$work"}{$_}{process}[0]} 1..12;
        my @cpu=map {$sample{$variant}{"cycles-$work"}{$_}{process}[1]/$sample{$variant}{"reuse-$work"}{$_}{process}[1]} 1..12;
        printf "LIFECYCLE_REUSE variant=%s work=%s metric=cycles_over_reuse wall=%.3f q1=%.3f q3=%.3f cpu=%.3f\n",
            $variant,$work,med(@wall),quartiles(@wall),med(@cpu);
    }
}
