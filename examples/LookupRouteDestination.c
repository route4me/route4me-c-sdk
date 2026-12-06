#include <route4me.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
    if (argc != 3 || (strcmp(argv[1], "bearer") && strcmp(argv[1], "query-key"))) {
        fputs("Usage: LookupRouteDestination bearer|query-key REQUEST.json\n", stderr);
        return EXIT_FAILURE;
    }
    char *key = getenv("ROUTE4ME_API_KEY");
    if (!key || !*key || strlen(key) >= 100) {
        fputs("Set ROUTE4ME_API_KEY to a nonempty key shorter than 100 bytes.\n", stderr);
        return EXIT_FAILURE;
    }
    char *body = NULL;
    if (deserialize(argv[2], &body)) {
        fputs("Could not read the lookup request file.\n", stderr);
        return EXIT_FAILURE;
    }
    enum RouteLookupAuth auth = !strcmp(argv[1], "bearer") ? ROUTE_LOOKUP_BEARER : ROUTE_LOOKUP_QUERY_KEY;
    init(key, 0);
    int result = lookup_route_destination_v5(auth, body);
    free(body);
    if (result)
        fprintf(stderr, "Destination lookup failed (SDK error %d).\n", result);
    else
        printf("Candidate routes: %zu\n", json_object_array_length(getJSONResponse()));
    cleanUp();
    return result ? EXIT_FAILURE : EXIT_SUCCESS;
}
