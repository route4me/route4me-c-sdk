#include <route4me.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
    int create = argc == 3 && !strcmp(argv[1], "create");
    int list = argc == 2 && !strcmp(argv[1], "list");
    int update = argc == 4 && !strcmp(argv[1], "update") && *argv[2];
    int remove = argc == 3 && !strcmp(argv[1], "delete") && *argv[2];
    if (!(create || list || update || remove)) {
        fputs("Usage: AvoidanceZonesV4 create ZONE.json\n"
              "       AvoidanceZonesV4 list\n"
              "       AvoidanceZonesV4 update TERRITORY_ID ZONE.json\n"
              "       AvoidanceZonesV4 delete TERRITORY_ID\n"
              "For a circle payload, use examples/avoidance-zone-circle.json.\n", stderr);
        return EXIT_FAILURE;
    }
    char *key = getenv("ROUTE4ME_API_KEY");
    if (!key || !*key || strlen(key) >= 100) {
        fputs("Set ROUTE4ME_API_KEY to a nonempty key shorter than 100 bytes.\n", stderr);
        return EXIT_FAILURE;
    }
    json_object *zone = NULL;
    if (create || update) {
        zone = json_object_from_file(argv[argc - 1]);
        if (!json_object_is_type(zone, json_type_object)) {
            fputs("Supply a readable JSON file containing a zone object.\n", stderr);
            json_object_put(zone);
            return EXIT_FAILURE;
        }
    }

    init(key, 0);
    int result;
    if (create)
        result = add_avoidance_zone(NULL, zone);
    else if (list)
        result = get_avoidance_zones();
    else if (update)
        result = update_avoidance_zone(argv[2], zone);
    else
        result = remove_avoidance_zone(argv[2]);
    json_object_put(zone);

    json_object *reply = getJSONResponse(), *field = NULL;
    if (result) {
        fprintf(stderr, "Avoidance zone request failed (SDK error %d).\n", result);
    } else if (json_object_object_get_ex(reply, "errors", &field) && field) {
        fputs("The service returned avoidance zone errors.\n", stderr);
        result = ERR_API;
    } else if (list && json_object_is_type(reply, json_type_array)) {
        puts(json_object_to_json_string_ext(reply, JSON_C_TO_STRING_PLAIN));
    } else if ((create || update) && json_object_object_get_ex(reply, "territory_id", &field) &&
               json_object_is_type(field, json_type_string) && json_object_get_string_len(field) > 0) {
        /* Use the returned territory_id for subsequent updates and deletion. */
        puts(json_object_to_json_string_ext(reply, JSON_C_TO_STRING_PLAIN));
    } else if (remove && json_object_object_get_ex(reply, "status", &field) &&
               json_object_is_type(field, json_type_boolean)) {
        if (json_object_get_boolean(field))
            puts("Avoidance zone deletion acknowledged.");
        else {
            fputs("The service declined the avoidance zone deletion.\n", stderr);
            result = ERR_API;
        }
    } else {
        fputs("Unexpected V4 avoidance zone reply.\n", stderr);
        result = ERR_JSON;
    }
    cleanUp();
    return result ? EXIT_FAILURE : EXIT_SUCCESS;
}
