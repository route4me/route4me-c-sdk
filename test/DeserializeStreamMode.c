#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>

bool deserialize_unbuffered;

FILE *__real_fopen(const char *, const char *);

/* The Linux experiment changes the stream immediately after deserialize opens it. */
FILE *__wrap_fopen(const char *name, const char *mode)
{
    FILE *stream = __real_fopen(name, mode);
    if (stream && deserialize_unbuffered && setvbuf(stream, NULL, _IONBF, 0) != 0) {
        fputs("Could not configure unbuffered stream\n", stderr);
        exit(EXIT_FAILURE);
    }
    return stream;
}
