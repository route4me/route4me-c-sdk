#include <route4me.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
    char *key = getenv("ROUTE4ME_API_KEY");
    if (!key || !*key || strlen(key) >= 100) {
        fputs("Set ROUTE4ME_API_KEY to a key shorter than 100 bytes.\n", stderr);
        return EXIT_FAILURE;
    }

    init(key, 0);
    int result = ERR_PARAM;
    json_object *matches = NULL;
    if (argc == 2 && !strcmp(argv[1], "list"))
        result = get_user_locations();
    else if (argc == 3 && !strcmp(argv[1], "search"))
        result = search_user_locations(argv[2]);
    else if (argc == 3 && !strcmp(argv[1], "route-users"))
        result = get_user_locations_for_route(argv[2], &matches);
    else if (argc == 3 && !strcmp(argv[1], "asset-route"))
        result = find_asset_route(argv[2]);
    else if (argc == 3 && !strcmp(argv[1], "route-history"))
        result = get_route_tracking_history(argv[2]);

    if (result == ERR_PARAM)
        fputs("Usage: LocationLookup list | search QUERY | route-users ROUTE_ID | asset-route QUERY | route-history ROUTE_ID\n", stderr);
    else if (result)
        fprintf(stderr, "Location lookup failed (SDK error %d).\n", result);
    else if (matches)
        puts(json_object_to_json_string_ext(matches, JSON_C_TO_STRING_PLAIN));
    else if (getRawResponse())
        puts(getRawResponse());
    json_object_put(matches);
    cleanUp();
    return result == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
