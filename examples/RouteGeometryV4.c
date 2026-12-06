#include <route4me.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
    enum RouteGeometryOperation operation;
    if (argc == 4 && !strcmp(argv[1], "points"))
        operation = ROUTE_GEOMETRY_POINTS;
    else if (argc == 4 && !strcmp(argv[1], "compressed"))
        operation = ROUTE_GEOMETRY_COMPRESSED_POINTS;
    else if (argc == 4 && !strcmp(argv[1], "directions"))
        operation = ROUTE_GEOMETRY_DIRECTIONS;
    else if (argc == 4 && !strcmp(argv[1], "recompute"))
        operation = ROUTE_GEOMETRY_RECOMPUTE;
    else {
        fputs("Usage: RouteGeometryV4 points|compressed|directions|recompute ROUTE_ID REQUEST.json\n", stderr);
        return EXIT_FAILURE;
    }
    char *key = getenv("ROUTE4ME_API_KEY");
    if (!key || !*key || strlen(key) >= 100) {
        fputs("Set ROUTE4ME_API_KEY to a nonempty key shorter than 100 bytes.\n", stderr);
        return EXIT_FAILURE;
    }
    char *body = NULL;
    if (deserialize(argv[3], &body)) {
        fputs("Could not read the JSON request file.\n", stderr);
        return EXIT_FAILURE;
    }
    init(key, 0);
    int result = request_route_geometry_v4(operation, argv[2], body);
    free(body);
    if (result)
        fprintf(stderr, "Route geometry request failed (SDK error %d).\n", result);
    else
        puts(getRawResponse());
    cleanUp();
    return result ? EXIT_FAILURE : EXIT_SUCCESS;
}
