#define _POSIX_C_SOURCE 200809L
#include "route4me.h"
#include <fcntl.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/vfs.h>
#include <time.h>
#include <unistd.h>

static bool deserialize_unbuffered, observed_buffering_request;

enum { ROUNDS = 12 };
static const char path_template[] = "/tmp/route4me-deserialize-XXXXXX";

struct sample {
    double buffered;
    double unbuffered;
};

static void fail(const char *message)
{
    fprintf(stderr, "%s\n", message);
    exit(EXIT_FAILURE);
}

int __real_setvbuf(FILE *, char *, int, size_t);

/* Bypass only the SDK's unbuffered-mode request for the default-stdio baseline. */
int __wrap_setvbuf(FILE *stream, char *buffer, int mode, size_t size)
{
    if (mode == _IONBF) {
        observed_buffering_request = true;
        if (!deserialize_unbuffered)
            return 0;
    }
    int status = __real_setvbuf(stream, buffer, mode, size);
    if (status != 0)
        fail("Could not configure stream for comparison");
    return status;
}

static void create_file(char *path, const unsigned char *bytes, size_t length)
{
    strcpy(path, path_template);
    int fd = mkstemp(path);
    FILE *file = fd < 0 ? NULL : fdopen(fd, "wb");
    if (!file || fwrite(bytes, 1, length, file) != length || fclose(file) != 0)
        fail("Could not create the synthetic input");
}

static uint64_t now_ns(void)
{
    struct timespec time;
    if (clock_gettime(CLOCK_MONOTONIC, &time) != 0)
        fail("Could not read the monotonic clock");
    return (uint64_t)time.tv_sec * UINT64_C(1000000000) + (uint64_t)time.tv_nsec;
}

/* Include the public call, return/terminator check and caller's free in both modes. */
static double timed_reads(const char *path, size_t length, size_t count, bool unbuffered)
{
    deserialize_unbuffered = unbuffered;
    uint64_t start = now_ns();
    for (size_t i = 0; i < count; ++i) {
        char *result = NULL;
        if (deserialize(path, &result) != 0 || !result || result[length] != '\0')
            fail("Read or trailing terminator failed");
        free(result);
    }
    return (double)(now_ns() - start) / (double)count;
}

static void verify_bytes(const char *path, const unsigned char *bytes, size_t length)
{
    char *result = NULL;
    if (deserialize(path, &result) != 0 || !result ||
        memcmp(result, bytes, length) != 0 || result[length] != '\0')
        fail("Binary contents changed");
    free(result);
}

static long long process_read_calls(void)
{
    int fd = open("/proc/self/io", O_RDONLY);
    if (fd < 0)
        return -1;
    char contents[1024];
    ssize_t size = read(fd, contents, sizeof contents - 1);
    close(fd);
    if (size <= 0)
        return -1;
    contents[size] = '\0';
    const char *field = strstr(contents, "\nsyscr:");
    long long calls;
    return field && sscanf(field, "\nsyscr: %lld", &calls) == 1 ? calls : -1;
}

static void count_kernel_reads(const char *path, size_t length, bool unbuffered)
{
    /* Calibrate the read of /proc/self/io itself outside the timed samples. */
    long long control = process_read_calls();
    long long start = process_read_calls();
    (void)timed_reads(path, length, 16, unbuffered);
    long long end = process_read_calls();
    if (control >= 0 && start >= control && end >= start + (start - control))
        printf("DESERIALIZE_KERNEL mode=%s bytes=%zu calls=16 read_syscalls=%lld counter_read_cost=%lld\n",
               unbuffered ? "unbuffered" : "buffered", length, end - start - (start - control), start - control);
}

static int compare_doubles(const void *a, const void *b)
{
    double x = *(const double *)a;
    double y = *(const double *)b;
    return (x > y) - (x < y);
}

static double median(const double *sorted, size_t count)
{
    return (sorted[(count - 1) / 2] + sorted[count / 2]) * 0.5;
}

static void summarize(const char *state, size_t length, size_t count,
                      const struct sample samples[ROUNDS])
{
    double buffered[ROUNDS], unbuffered[ROUNDS], ratio[ROUNDS];
    for (size_t i = 0; i < ROUNDS; ++i) {
        buffered[i] = samples[i].buffered;
        unbuffered[i] = samples[i].unbuffered;
        ratio[i] = unbuffered[i] / buffered[i];
        printf("DESERIALIZE_PAIR state=%s bytes=%zu round=%zu first=%s buffered_ns=%.1f unbuffered_ns=%.1f\n",
               state, length, i, i % 2 ? "unbuffered" : "buffered", buffered[i], unbuffered[i]);
    }
    qsort(buffered, ROUNDS, sizeof *buffered, compare_doubles);
    qsort(unbuffered, ROUNDS, sizeof *unbuffered, compare_doubles);
    qsort(ratio, ROUNDS, sizeof *ratio, compare_doubles);
    double a = median(buffered, ROUNDS);
    double b = median(unbuffered, ROUNDS);
    double mib_per_ns = ((double)length / 1048576.0) * 1e9;
    printf("DESERIALIZE_SUMMARY state=%s bytes=%zu calls_per_round=%zu rounds=%d "
           "buffered_ns=%.1f unbuffered_ns=%.1f buffered_MiBps=%.2f unbuffered_MiBps=%.2f "
           "paired_ratio_median=%.3f paired_ratio_q1=%.3f paired_ratio_q3=%.3f\n",
           state, length, count, ROUNDS, a, b, mib_per_ns / a, mib_per_ns / b,
           median(ratio, ROUNDS), median(ratio, ROUNDS / 2), median(ratio + ROUNDS / 2, ROUNDS / 2));
}

static void compare_size(size_t length)
{
    unsigned char *bytes = malloc(length ? length : 1);
    if (!bytes)
        fail("Could not allocate the synthetic input");
    for (size_t i = 0; i < length; ++i)
        bytes[i] = i == 1 ? 0xff : (unsigned char)(i * 37u);

    struct sample first_open[ROUNDS], warm[ROUNDS];
    char warm_path[sizeof path_template];
    create_file(warm_path, bytes, length);
    deserialize_unbuffered = false;
    verify_bytes(warm_path, bytes, length);
    deserialize_unbuffered = true;
    verify_bytes(warm_path, bytes, length);
    size_t warm_calls = length >= 1048576 ? 8 : 256;

    for (size_t round = 0; round < ROUNDS; ++round) {
        char fresh[2][sizeof path_template];
        create_file(fresh[0], bytes, length);
        create_file(fresh[1], bytes, length);
        for (size_t turn = 0; turn < 2; ++turn) {
            bool unbuffered = (round + turn) % 2 != 0;
            double first = timed_reads(fresh[turn], length, 1, unbuffered);
            verify_bytes(fresh[turn], bytes, length);
            double repeated = timed_reads(warm_path, length, warm_calls, unbuffered);
            if (unbuffered) {
                first_open[round].unbuffered = first;
                warm[round].unbuffered = repeated;
            } else {
                first_open[round].buffered = first;
                warm[round].buffered = repeated;
            }
            if (unlink(fresh[turn]) != 0)
                fail("Could not release the first-open fixture");
        }
    }
    summarize("first-open-after-write", length, 1, first_open);
    summarize("warm", length, warm_calls, warm);
    count_kernel_reads(warm_path, length, false);
    count_kernel_reads(warm_path, length, true);
    if (unlink(warm_path) != 0)
        fail("Could not release the warm fixture");
    free(bytes);
}

int main(void)
{
    const size_t sizes[] = {0, 32, 4095, 4096, 4097,
#if BUFSIZ != 4096
        BUFSIZ - 1, BUFSIZ, BUFSIZ + 1,
#endif
        1048576};
    struct statfs fs;
    if (statfs("/tmp", &fs) != 0)
        fail("Could not identify the temporary filesystem");
    printf("DESERIALIZE_ENV BUFSIZ=%d fs_type=0x%lx clock=CLOCK_MONOTONIC "
           "first_open=freshly-written-files warm=previously-read-file page_cache=uncontrolled\n",
           BUFSIZ, (unsigned long)fs.f_type);
    for (size_t i = 0; i < sizeof sizes / sizeof sizes[0]; ++i)
        compare_size(sizes[i]);
    if (!observed_buffering_request)
        fail("The SDK did not request unbuffered reads");
    return EXIT_SUCCESS;
}
