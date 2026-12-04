#include <route4me.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
    enum OaRouteDataView view;
    if (argc == 3 && !strcmp(argv[1], "planned"))
        view = OA_ROUTE_DATA_PLANNED;
    else if (argc == 3 && !strcmp(argv[1], "actual"))
        view = OA_ROUTE_DATA_ACTUAL;
    else if (argc == 3 && !strcmp(argv[1], "combined"))
        view = OA_ROUTE_DATA_COMBINED;
    else {
        fputs("Usage: OaRouteDataProxy planned ROUTE_ID | actual ANALYZED_ROUTE_ID | combined ANALYZED_ROUTE_ID\n", stderr);
        return EXIT_FAILURE;
    }
    char *key = getenv("ROUTE4ME_API_KEY");
    if (!key || !*key || strlen(key) >= 100) {
        fputs("Set ROUTE4ME_API_KEY to a nonempty key shorter than 100 bytes.\n", stderr);
        return EXIT_FAILURE;
    }
    init(key, 0);
    int result = get_oa_route_data_proxy(view, argv[2]);
    if (result) {
        fprintf(stderr, "Route data request failed (SDK error %d).\n", result);
    } else {
        printf("Top-level fields returned: %d\n", json_object_object_length(getJSONResponse()));
    }
    cleanUp();
    return result ? EXIT_FAILURE : EXIT_SUCCESS;
}
