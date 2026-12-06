#include <route4me.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
    int keys = argc == 2 && !strcmp(argv[1], "keys");
    int get = argc == 3 && !strcmp(argv[1], "get");
    int update = argc == 4 && !strcmp(argv[1], "update");
    int bulk = argc >= 3 && !strcmp(argv[1], "bulk");
    if (!(keys || get || update || bulk)) {
        fputs("Usage: RouteCustomData keys | get ROUTE_ID | bulk ROUTE_ID [ROUTE_ID ...]\n"
              "       RouteCustomData update ROUTE_ID CUSTOM_DATA.json\n", stderr);
        return EXIT_FAILURE;
    }
    char *key = getenv("ROUTE4ME_API_KEY");
    if (!key || !*key || strlen(key) >= 100) {
        fputs("Set ROUTE4ME_API_KEY to a nonempty key shorter than 100 bytes.\n", stderr);
        return EXIT_FAILURE;
    }

    const char **ids = NULL;
    size_t count = (size_t)(argc - 2);
    if (bulk) {
        ids = calloc(count, sizeof(*ids));
        if (!ids)
            return EXIT_FAILURE;
        for (size_t i = 0; i < count; ++i)
            ids[i] = argv[i + 2];
    }
    char *body = NULL;
    if (update && deserialize(argv[3], &body)) {
        fputs("Could not read the custom data JSON file.\n", stderr);
        return EXIT_FAILURE;
    }
    init(key, 0);
    int result;
    if (keys)
        result = list_route_custom_data_keys_v5();
    else if (get)
        result = get_route_custom_data_v5(argv[2]);
    else if (update)
        result = update_route_custom_data_v5(argv[2], body);
    else
        result = get_bulk_route_custom_data_v5(ids, count);
    free(ids);
    free(body);

    json_object *response = getJSONResponse(), *routes = NULL;
    if (result)
        fprintf(stderr, "Route custom data request failed (SDK error %d).\n", result);
    else if (keys)
        printf("Distinct keys returned: %zu\n", json_object_array_length(response));
    else if (get || update)
        printf("Custom fields returned: %d\n", json_object_object_length(response));
    else if (json_object_object_get_ex(response, "data", &routes))
        printf("Routes returned: %d\n", json_object_object_length(routes));
    cleanUp();
    return result ? EXIT_FAILURE : EXIT_SUCCESS;
}
