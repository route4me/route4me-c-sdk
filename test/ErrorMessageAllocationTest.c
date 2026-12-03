#include <curl/curl.h>
#include <route4me.h>
#include <stdlib.h>
#include <string.h>

static const char expected_message[] = "Optimization deletion requires a request body";
static void *owned_message;
static int track_allocations;
static int fail_allocation;
static int allocations, releases, attempts, transfers, mismatch;

void *__real_realloc(void *, size_t);
void __real_free(void *);

void *__wrap_realloc(void *pointer, size_t size)
{
    if (!track_allocations)
        return __real_realloc(pointer, size);

    ++attempts;
    if (pointer != owned_message || size != sizeof(expected_message))
        mismatch = 1;
    if (fail_allocation) {
        fail_allocation = 0;
        return NULL;
    }

    void *result = __real_realloc(pointer, size);
    if (result) {
        owned_message = result;
        ++allocations;
    }
    return result;
}

void __wrap_free(void *pointer)
{
    if (pointer && pointer == owned_message) {
        owned_message = NULL;
        ++releases;
    }
    __real_free(pointer);
}

/* Fail closed if parameter validation ever attempts a network request. */
CURLcode __wrap_curl_easy_perform(CURL *handle)
{
    (void)handle;
    ++transfers;
    return CURLE_FAILED_INIT;
}

static int check_error(int unavailable)
{
    if (getErrorCode() != ERR_PARAM)
        return 1;
    const char *message = getErrorMessage();
    if (unavailable)
        return message != NULL || owned_message != NULL;
    return !message || message != owned_message || strcmp(message, expected_message) != 0;
}

int main(void)
{
    char key[] = "test";
    init(key, 0);
    track_allocations = 1;

    fail_allocation = 1;
    mismatch |= remove_optimization(NULL) != ERR_PARAM;
    mismatch |= check_error(1);
    mismatch |= attempts != 1 || allocations != 0 || releases != 0;

    mismatch |= remove_optimization(NULL) != ERR_PARAM;
    mismatch |= check_error(0);
    mismatch |= attempts != 2 || allocations != 1 || releases != 0;

    fail_allocation = 1;
    mismatch |= remove_optimization(NULL) != ERR_PARAM;
    mismatch |= check_error(1);
    mismatch |= attempts != 3 || allocations != 1 || releases != 1;

    mismatch |= remove_optimization(NULL) != ERR_PARAM;
    mismatch |= check_error(0);
    mismatch |= attempts != 4 || allocations != 2 || releases != 1;

    track_allocations = 0;
    cleanUp();
    return mismatch || transfers != 0 || owned_message != NULL || releases != 2 ||
           getErrorMessage() != NULL || getErrorCode() != 0;
}
