#include <route4me.h>
#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int read_number(const char *text, int64_t *value)
{
    char *end;
    if (*text < '0' || *text > '9')
        return 0;
    errno = 0;
    intmax_t number = strtoimax(text, &end, 10);
    if (*end || errno == ERANGE || number > INT64_MAX)
        return 0;
    *value = (int64_t)number;
    return 1;
}

int main(int argc, char **argv)
{
    int64_t member_id, from, to;
    if ((argc != 4 && argc != 5) || !read_number(argv[1], &member_id) || member_id == 0
        || !read_number(argv[2], &from) || !read_number(argv[3], &to) || from > to
        || (argc == 5 && !*argv[4])) {
        fputs("Usage: DetectedRoutes MEMBER_ID FROM_TS TO_TS [INTERNAL_ROUTE_ID]\n", stderr);
        return EXIT_FAILURE;
    }
    char *key = getenv("ROUTE4ME_API_KEY");
    if (!key || !*key || strlen(key) >= 100) {
        fputs("Set ROUTE4ME_API_KEY to a nonempty key shorter than 100 bytes.\n", stderr);
        return EXIT_FAILURE;
    }

    init(key, 0);
    int result = argc == 5 ? get_oa_detected_route(member_id, argv[4], from, to)
                           : get_oa_detected_routes(member_id, from, to);
    if (result)
        fprintf(stderr, "Detected routes request failed (SDK error %d).\n", result);
    else if (getRawResponse())
        puts(getRawResponse());
    cleanUp();
    return result ? EXIT_FAILURE : EXIT_SUCCESS;
}
