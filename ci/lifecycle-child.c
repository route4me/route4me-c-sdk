#define _GNU_SOURCE
#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static uint64_t ns(clockid_t clock)
{
    struct timespec value;
    if (clock_gettime(clock, &value) != 0)
        abort();
    return (uint64_t)value.tv_sec * UINT64_C(1000000000) + (uint64_t)value.tv_nsec;
}

static uint64_t usage_ns(struct timeval value)
{
    return (uint64_t)value.tv_sec * UINT64_C(1000000000) + (uint64_t)value.tv_usec * 1000;
}

int main(int argc, char **argv)
{
    uint64_t entry = ns(CLOCK_MONOTONIC), entry_cpu = ns(CLOCK_PROCESS_CPUTIME_ID);
    if (argc == 2 && !strcmp(argv[1], "--empty")) {
        uint64_t output = ns(CLOCK_MONOTONIC), output_cpu = ns(CLOCK_PROCESS_CPUTIME_ID);
        printf("LIFECYCLE mode=load work=none n=0 entry_mono_ns=%" PRIu64 " entry_cpu_ns=%" PRIu64
               " before_output_mono_ns=%" PRIu64 " before_output_cpu_ns=%" PRIu64 "\n",
               entry, entry_cpu, output, output_cpu);
        return EXIT_SUCCESS;
    }
    if (argc < 2)
        return EXIT_FAILURE;
    uint64_t start = ns(CLOCK_MONOTONIC);
    pid_t child = fork();
    if (child < 0)
        return EXIT_FAILURE;
    if (!child) {
        execv(argv[1], argv + 1);
        _exit(127);
    }
    int status;
    struct rusage usage;
    pid_t waited;
    do {
        waited = wait4(child, &status, 0, &usage);
    } while (waited < 0 && errno == EINTR);
    uint64_t end = ns(CLOCK_MONOTONIC);
    if (waited != child || !WIFEXITED(status) || WEXITSTATUS(status) != 0)
        return EXIT_FAILURE;
    printf("OUTER launch_ns=%" PRIu64 " reap_ns=%" PRIu64 " outer_wall_ns=%" PRIu64
           " outer_cpu_ns=%" PRIu64 "\n", start, end, end - start,
           usage_ns(usage.ru_utime) + usage_ns(usage.ru_stime));
    return EXIT_SUCCESS;
}
