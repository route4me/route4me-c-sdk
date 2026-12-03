#define _POSIX_C_SOURCE 200809L
#include <route4me.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

enum Fault { NONE, BUFFERING, END_SEEK, TELL, REWIND, ALLOCATION, SHORT_READ };
static enum Fault fault;
static bool injected, closed, released;
static void *read_buffer;

int __real_fseek(FILE *, long, int);
long __real_ftell(FILE *);
void *__real_malloc(size_t);
size_t __real_fread(void *, size_t, size_t, FILE *);
void __real_free(void *);
int __real_fclose(FILE *);
int __real_setvbuf(FILE *, char *, int, size_t);

int __wrap_setvbuf(FILE *stream, char *buffer, int mode, size_t size)
{
    if (fault == BUFFERING) {
        injected = true;
        return -1;
    }
    return __real_setvbuf(stream, buffer, mode, size);
}

int __wrap_fseek(FILE *stream, long offset, int origin)
{
    if ((fault == END_SEEK && origin == SEEK_END) || (fault == REWIND && origin == SEEK_SET)) {
        injected = true;
        return -1;
    }
    return __real_fseek(stream, offset, origin);
}

long __wrap_ftell(FILE *stream)
{
    if (fault == TELL) {
        injected = true;
        return -1;
    }
    return __real_ftell(stream);
}

void *__wrap_malloc(size_t size)
{
    if (fault == ALLOCATION) {
        injected = true;
        return NULL;
    }
    return __real_malloc(size);
}

size_t __wrap_fread(void *ptr, size_t size, size_t count, FILE *stream)
{
    if (fault == SHORT_READ && count && size) {
        injected = true;
        read_buffer = ptr;
        --count;
    }
    return __real_fread(ptr, size, count, stream);
}

void __wrap_free(void *ptr)
{
    if (ptr && ptr == read_buffer) {
        released = true;
        read_buffer = NULL;
    }
    __real_free(ptr);
}

int __wrap_fclose(FILE *stream)
{
    if (fault != NONE)
        closed = true;
    return __real_fclose(stream);
}

static bool fails_cleanly(const char *path, enum Fault kind)
{
    char sentinel, *output = &sentinel;
    injected = closed = released = false;
    fault = kind;
    int status = deserialize(path, &output);
    fault = NONE;
    return status == -1 && !output && injected && closed && (kind != SHORT_READ || released);
}

static bool returns_bytes(const char *path, const unsigned char *expected, size_t length)
{
    char *output = NULL;
    int status = deserialize(path, &output);
    bool ok = status == 0 && output && output[length] == '\0' && !memcmp(output, expected, length);
    if (ok)
        output[0] = 'X';
    free(output);
    return ok;
}

#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "deserialize check failed at %d: %s\n", __LINE__, #expr); \
    result = EXIT_FAILURE; goto done; \
} } while (0)

int main(void)
{
    const unsigned char bytes[] = {'{', 0, 0xff, '}', '\r', '\n'};
    char path[] = "deserialize-XXXXXX", missing[sizeof(path) + sizeof("/missing")];
    char sentinel, *output = &sentinel;
    int fd = mkstemp(path), result = EXIT_SUCCESS;
    if (fd == -1)
        return EXIT_FAILURE;
    snprintf(missing, sizeof(missing), "%s/missing", path);
    CHECK(returns_bytes(path, bytes, 0));
    CHECK(write(fd, bytes, sizeof(bytes)) == (ssize_t)sizeof(bytes));
    CHECK(returns_bytes(path, bytes, sizeof(bytes)));
    CHECK(deserialize(NULL, &output) == -1 && output == &sentinel);
    CHECK(deserialize(path, NULL) == -1);
    CHECK(deserialize(missing, &output) == -1 && !output);
    fault = BUFFERING;
    CHECK(returns_bytes(path, bytes, sizeof(bytes)) && injected);
    fault = NONE;
    CHECK(fails_cleanly(path, END_SEEK));
    CHECK(fails_cleanly(path, TELL));
    CHECK(fails_cleanly(path, REWIND));
    CHECK(fails_cleanly(path, ALLOCATION));
    CHECK(fails_cleanly(path, SHORT_READ));
    CHECK(returns_bytes(path, bytes, sizeof(bytes)));
done:
    close(fd);
    unlink(path);
    return result;
}
