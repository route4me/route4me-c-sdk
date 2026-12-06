#include <route4me.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
    int get = argc == 3 && !strcmp(argv[1], "get");
    int history = (argc == 3 || argc == 4) && !strcmp(argv[1], "history");
    int rollback = argc == 3 && !strcmp(argv[1], "rollback");
    int update = argc == 4 && !strcmp(argv[1], "update");
    int planned = argc == 3 && !strcmp(argv[1], "planned");
    int stops = argc == 3 && !strcmp(argv[1], "stops");
    int bearer_stops = argc == 3 && !strcmp(argv[1], "stops-bearer");
    if (!get && !history && !rollback && !update && !planned && !stops && !bearer_stops) {
        fputs("Usage: RouteStatusV5 get|rollback ROUTE_ID\n"
              "       RouteStatusV5 history ROUTE_ID [asc|desc]\n"
              "       RouteStatusV5 update ROUTE_ID PAYLOAD_FILE\n"
              "       RouteStatusV5 planned|stops|stops-bearer PAYLOAD_FILE\n", stderr);
        return EXIT_FAILURE;
    }
    char *key = getenv("ROUTE4ME_API_KEY");
    if (!key || !*key || strlen(key) >= 100) {
        fputs("Set ROUTE4ME_API_KEY to a nonempty key shorter than 100 bytes.\n", stderr);
        return EXIT_FAILURE;
    }
    char *payload = NULL;
    if ((update || planned || stops || bearer_stops) && deserialize(argv[argc - 1], &payload) != 0) {
        fputs("Could not read the JSON payload file.\n", stderr);
        return EXIT_FAILURE;
    }
    init(key, 0);
    int result;
    if (get)
        result = get_route_status_v5(argv[2]);
    else if (history) {
        struct RouteStatusHistoryQuery query = {argc == 4 ? argv[3] : NULL, NULL, NULL};
        result = get_route_status_history_v5(argv[2], &query);
    } else if (rollback)
        result = rollback_route_status_v5(argv[2]);
    else if (update)
        result = update_route_status_v5(argv[2], payload);
    else if (stops)
        result = update_route_stop_status_v5(payload);
    else if (bearer_stops) {
        long status = 0;
        result = update_route_stop_status_bearer_v5(payload, &status);
        if (status)
            fprintf(stderr, "HTTP %ld\n", status);
    }
    else
        result = set_planned_route_status_v5(payload);
    if (result)
        fprintf(stderr, "Route status request failed (SDK error %d).\n", result);
    else if (getRawResponse())
        puts(getRawResponse());
    cleanUp();
    free(payload);
    return result ? EXIT_FAILURE : EXIT_SUCCESS;
}
