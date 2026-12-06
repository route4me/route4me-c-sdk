#include <route4me.h>
#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
    if (argc != 3 || !*argv[1] || !*argv[2]) {
        fputs("Usage: RemoveRouteDestination ROUTE_ID DESTINATION_ID\n", stderr);
        return EXIT_FAILURE;
    }
    char *end;
    errno = 0;
    intmax_t id = strtoimax(argv[2], &end, 10);
    if (*end || errno == ERANGE || id <= 0 || id > INT64_MAX) {
        fputs("Supply a positive 64-bit destination ID.\n", stderr);
        return EXIT_FAILURE;
    }
    char *key = getenv("ROUTE4ME_API_KEY");
    if (!key || !*key || strlen(key) >= 100) {
        fputs("Set ROUTE4ME_API_KEY to a nonempty key shorter than 100 bytes.\n", stderr);
        return EXIT_FAILURE;
    }
    init(key, 0);
    int deleted = -1;
    int result = remove_route_destination_v4(argv[1], (int64_t)id, &deleted);
    if (result)
        fprintf(stderr, "Destination removal failed (SDK error %d).\n", result);
    else if (deleted == 1)
        puts("Destination deletion acknowledged.");
    else if (deleted == 0) {
        fputs("The service declined the destination deletion.\n", stderr);
        result = ERR_API;
    } else
        puts("Removal request accepted without a deletion acknowledgement.");
    cleanUp();
    return result ? EXIT_FAILURE : EXIT_SUCCESS;
}
