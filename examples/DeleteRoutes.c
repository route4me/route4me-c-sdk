#include <route4me.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
    if (argc < 3 || (strcmp(argv[1], "v4") && strcmp(argv[1], "v5") && strcmp(argv[1], "destinations"))) {
        fputs("Usage: DeleteRoutes v4|v5 ROUTE_ID [ROUTE_ID ...]\n"
              "       DeleteRoutes destinations DESTINATION_ID [DESTINATION_ID ...]\n", stderr);
        return EXIT_FAILURE;
    }
    char *key = getenv("ROUTE4ME_API_KEY");
    if (!key || !*key || strlen(key) >= 100) {
        fputs("Set ROUTE4ME_API_KEY to a nonempty key shorter than 100 bytes.\n", stderr);
        return EXIT_FAILURE;
    }
    size_t count = (size_t)(argc - 2);
    const char **ids = calloc(count, sizeof(*ids));
    if (!ids)
        return EXIT_FAILURE;
    for (size_t i = 0; i < count; ++i)
        ids[i] = argv[i + 2];
    init(key, 0);
    int result;
    if (!strcmp(argv[1], "destinations"))
        result = delete_route_destinations_v4(ids, count);
    else if (!strcmp(argv[1], "v4"))
        result = delete_routes_v4(ids, count);
    else
        result = delete_routes_v5(ids, count);
    if (result)
        fprintf(stderr, "Deletion failed (SDK error %d).\n", result);
    else if (getRawResponse())
        puts(getRawResponse());
    cleanUp();
    free(ids);
    return result ? EXIT_FAILURE : EXIT_SUCCESS;
}
