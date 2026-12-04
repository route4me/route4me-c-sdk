#include <route4me.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
    const char *command = argc > 1 ? argv[1] : "";
    int v4 = !strcmp(command, "v4"), fallback = !strcmp(command, "fallback"), addon = !strcmp(command, "addon");
    int v5 = !strcmp(command, "v5"), list = !strcmp(command, "list"), date = !strcmp(command, "date");
    if (argc < 2 || argc > 4 || !(v4 || fallback || addon || v5 || list || date) ||
        ((v4 || fallback || addon) && argc > 3) || (date && argc != 3)) {
        fputs("Usage: RouteLists v4|fallback|addon [QUERY_FILE]\n"
              "       RouteLists v5|list [QUERY_FILE|- [FILTER_FILE]]\n"
              "       RouteLists date FILTER_FILE\n", stderr);
        return EXIT_FAILURE;
    }
    char *key = getenv("ROUTE4ME_API_KEY");
    if (!key || !*key || strlen(key) >= 100) {
        fputs("Set ROUTE4ME_API_KEY to a nonempty key shorter than 100 bytes.\n", stderr);
        return EXIT_FAILURE;
    }
    json_object *query = NULL;
    if (!date && argc >= 3 && strcmp(argv[2], "-")) {
        query = json_object_from_file(argv[2]);
        if (!query || !json_object_is_type(query, json_type_object)) {
            json_object_put(query);
            fputs("The query file must contain a JSON object.\n", stderr);
            return EXIT_FAILURE;
        }
    }
    char *filters = NULL;
    if ((date || argc == 4) && deserialize(argv[argc - 1], &filters) != 0) {
        json_object_put(query);
        fputs("Could not read the JSON filter file.\n", stderr);
        return EXIT_FAILURE;
    }
    init(key, 0);
    int result;
    if (v4)
        result = get_route_list_v4(query);
    else if (fallback)
        result = get_fallback_routes_v5(query);
    else if (addon)
        result = get_addon_routes_v5(query);
    else if (v5)
        result = get_routes_v5(query, filters);
    else if (list)
        result = get_route_list_v5(query, filters);
    else
        result = filter_routes_v51(filters);
    if (result)
        fprintf(stderr, "Route list request failed (SDK error %d).\n", result);
    else if (getRawResponse())
        puts(getRawResponse());
    cleanUp();
    json_object_put(query);
    free(filters);
    return result ? EXIT_FAILURE : EXIT_SUCCESS;
}
