#include <route4me.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
    const char *command = argc > 1 ? argv[1] : "";
    int create = argc == 3 && (!strcmp(command, "create") || !strcmp(command, "create-with-query-key"));
    int get = argc == 3 && !strcmp(command, "get");
    int update = argc == 4 && !strcmp(command, "update");
    int remove = argc == 3 && !strcmp(command, "delete");
    int route = argc == 3 && !strcmp(command, "by-route");
    int destination = argc == 3 && !strcmp(command, "by-destination");
    int types = argc == 2 && !strcmp(command, "types");
    int add_type = argc == 3 && !strcmp(command, "create-type");
    int bulk = argc == 3 && !strcmp(command, "bulk-create");
    if (!(create || get || update || remove || route || destination || types || add_type || bulk)) {
        fputs("Usage: RouteNotesV5 create|create-with-query-key|create-type|bulk-create REQUEST.json\n"
              "       RouteNotesV5 get|delete|by-route|by-destination ID\n"
              "       RouteNotesV5 update NOTE_ID REQUEST.json | types\n", stderr);
        return EXIT_FAILURE;
    }
    char *key = getenv("ROUTE4ME_API_KEY");
    if (!key || !*key || strlen(key) >= 100) {
        fputs("Set ROUTE4ME_API_KEY to a nonempty key shorter than 100 bytes.\n", stderr);
        return EXIT_FAILURE;
    }
    char *body = NULL;
    if ((create || update || add_type || bulk) && deserialize(argv[argc - 1], &body)) {
        fputs("Could not read the JSON request file.\n", stderr);
        return EXIT_FAILURE;
    }
    init(key, 0);
    int result;
    if (create)
        result = create_route_note_v5(!strcmp(command, "create") ? ROUTE_NOTE_BEARER : ROUTE_NOTE_QUERY_KEY, body);
    else if (get)
        result = get_route_note_v5(argv[2]);
    else if (update)
        result = update_route_note_v5(argv[2], body);
    else if (remove)
        result = delete_route_note_v5(argv[2]);
    else if (route)
        result = list_route_notes_v5(argv[2], 0, 0);
    else if (destination)
        result = list_destination_notes_v5(argv[2], 0, 0);
    else if (types)
        result = list_route_note_custom_types_v5();
    else if (add_type)
        result = create_route_note_custom_type_v5(body);
    else
        result = bulk_create_route_notes_v5(body);
    free(body);

    if (result) {
        fprintf(stderr, "Route note request failed (SDK error %d).\n", result);
    } else {
        json_object *status = NULL;
        if (json_object_object_get_ex(getJSONResponse(), "status", &status) &&
            json_object_is_type(status, json_type_boolean) && !json_object_get_boolean(status)) {
            fputs("The service declined the request.\n", stderr);
            result = 1;
        } else {
            puts("Route note response received.");
        }
    }
    cleanUp();
    return result ? EXIT_FAILURE : EXIT_SUCCESS;
}
