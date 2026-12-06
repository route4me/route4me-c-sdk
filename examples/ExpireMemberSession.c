#include <route4me.h>
#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
    if (argc != 2) {
        fputs("Usage: ExpireMemberSession USER_ID\n", stderr);
        return EXIT_FAILURE;
    }

    char *end;
    errno = 0;
    intmax_t id = strtoimax(argv[1], &end, 10);
    if (end == argv[1] || *end || errno == ERANGE || id <= 0 || id > INT64_MAX) {
        fputs("USER_ID must be a positive 64-bit integer.\n", stderr);
        return EXIT_FAILURE;
    }

    char *key = getenv("ROUTE4ME_API_KEY");
    const char *session = getenv("ROUTE4ME_SESSION_GUID");
    if (!key || !*key || strlen(key) >= 100 || !session || !*session) {
        fputs("Set ROUTE4ME_API_KEY and ROUTE4ME_SESSION_GUID. The key must be shorter than 100 bytes.\n", stderr);
        return EXIT_FAILURE;
    }

    size_t response_size = 0;
    init(key, 0);
    int result = expire_member_session(session, (int64_t)id, &response_size);
    if (result)
        fprintf(stderr, "Session expiry request failed (SDK error %d).\n", result);
    else
        printf("Received HTTP 200 with %zu response bytes.\n", response_size);
    cleanUp();
    return result ? EXIT_FAILURE : EXIT_SUCCESS;
}
