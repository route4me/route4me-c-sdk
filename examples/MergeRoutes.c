#include <route4me.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int parse_coordinate(const char *text, double *value)
{
    char *end;
    errno = 0;
    *value = strtod(text, &end);
    return end != text && *end == '\0' && errno == 0;
}

int main(int argc, char **argv)
{
    int depot = argc == 7 && !strcmp(argv[1], "depot");
    if ((!depot && !(argc == 3 && !strcmp(argv[1], "ids"))) ||
        (depot && strcmp(argv[6], "keep") && strcmp(argv[6], "remove"))) {
        fputs("Usage: MergeRoutes depot ROUTE_IDS DEPOT_ADDRESS LAT LNG keep|remove\n"
              "       MergeRoutes ids ROUTE_IDS_JSON_FILE\n", stderr);
        return EXIT_FAILURE;
    }
    char *key = getenv("ROUTE4ME_API_KEY");
    if (!key || !*key || strlen(key) >= 100) {
        fputs("Set ROUTE4ME_API_KEY to a nonempty key shorter than 100 bytes.\n", stderr);
        return EXIT_FAILURE;
    }
    struct MapPoint point = {0};
    json_object *ids = NULL;
    if (depot) {
        if (!parse_coordinate(argv[4], &point.lat) || !parse_coordinate(argv[5], &point.lng)) {
            fputs("Supply numeric depot coordinates.\n", stderr);
            return EXIT_FAILURE;
        }
    } else if (!(ids = json_object_from_file(argv[2]))) {
        fputs("Could not read the JSON route ID array.\n", stderr);
        return EXIT_FAILURE;
    }
    init(key, 0);
    int result = depot ? merge_routes(argv[2], argv[3], point, !strcmp(argv[6], "remove")) :
                         merge_routes_by_ids(ids);
    if (result)
        fprintf(stderr, "Route merge request failed (SDK error %d).\n", result);
    else if (getRawResponse())
        puts(getRawResponse());
    cleanUp();
    json_object_put(ids);
    return result ? EXIT_FAILURE : EXIT_SUCCESS;
}
