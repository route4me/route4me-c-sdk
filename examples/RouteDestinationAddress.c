#include <route4me.h>
#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
    char *key = getenv("ROUTE4ME_API_KEY");
    if (!key || !*key || strlen(key) >= 100) {
        fputs("Set ROUTE4ME_API_KEY to a nonempty key shorter than 100 bytes.\n", stderr);
        return EXIT_FAILURE;
    }
    if (!((argc == 4 && !strcmp(argv[1], "get")) || (argc == 5 && !strcmp(argv[1], "update")))) {
        fputs("Usage: RouteDestinationAddress get ROUTE_ID DESTINATION_ID\n"
              "       RouteDestinationAddress update ROUTE_ID DESTINATION_ID JSON\n", stderr);
        return EXIT_FAILURE;
    }
    errno = 0;
    char *end;
    intmax_t id = strtoimax(argv[3], &end, 10);
    if (end == argv[3] || *end || errno == ERANGE || id <= 0 || id > INT64_MAX) {
        fputs("DESTINATION_ID must be a positive 64-bit integer.\n", stderr);
        return EXIT_FAILURE;
    }
    init(key, 0);
    int result = argc == 4 ? get_route_destination_address(argv[2], (int64_t)id) :
                             update_route_destination_address(argv[2], (int64_t)id, argv[4]);
    if (result)
        fprintf(stderr, "Destination request failed (SDK error %d).\n", result);
    else if (getRawResponse())
        puts(getRawResponse());
    cleanUp();
    return result ? EXIT_FAILURE : EXIT_SUCCESS;
}
