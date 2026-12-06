#include <route4me.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
    int fields = argc == 2 && !strcmp(argv[1], "fields");
    int columns = argc == 3 && !strcmp(argv[1], "columns");
    int edit = argc == 3 && !strcmp(argv[1], "edit-columns");
    int get = argc == 3 && !strcmp(argv[1], "get");
    int remove = argc == 3 && !strcmp(argv[1], "delete");
    int update = argc == 3 && !strcmp(argv[1], "update");
    int label = argc == 3 && !strcmp(argv[1], "label");
    int order = argc == 3 && !strcmp(argv[1], "order");
    int list = argc == 3 && !strcmp(argv[1], "list");
    int sequence = argc == 3 && !strcmp(argv[1], "sequence");
    if (!(fields || columns || edit || get || remove || update || label || order || list || sequence)) {
        fputs("Usage: RouteDestinationsV5 fields | columns CONFIGURATOR_KEY | edit-columns REQUEST.json\n"
              "       RouteDestinationsV5 get DESTINATION_ID | label LABEL_CODE | order ORDER_UUID\n"
              "       RouteDestinationsV5 delete DESTINATION_ID | update REQUEST.json\n"
              "       RouteDestinationsV5 list REQUEST.json | sequence REQUEST.json\n", stderr);
        return EXIT_FAILURE;
    }
    char *key = getenv("ROUTE4ME_API_KEY");
    if (!key || !*key || strlen(key) >= 100) {
        fputs("Set ROUTE4ME_API_KEY to a nonempty key shorter than 100 bytes.\n", stderr);
        return EXIT_FAILURE;
    }
    char *body = NULL;
    if ((edit || update || list || sequence) && deserialize(argv[2], &body)) {
        fputs("Could not read the JSON request file.\n", stderr);
        return EXIT_FAILURE;
    }

    init(key, 0);
    int result;
    if (fields)
        result = get_route_destination_fields_v5();
    else if (columns)
        result = get_route_destination_columns_v5(argv[2]);
    else if (edit)
        result = update_route_destination_columns_v5(body);
    else if (get)
        result = get_route_destination_v5(argv[2]);
    else if (remove)
        result = delete_route_destination_v5(argv[2]);
    else if (update)
        result = update_route_destination_v5(body);
    else if (label)
        result = get_route_destination_by_label_v5(argv[2]);
    else if (order)
        result = get_route_destinations_by_order_v5(argv[2]);
    else if (list)
        result = list_route_destinations_v5(body);
    else
        result = get_route_destination_sequence_v5(body);
    free(body);

    json_object *items = NULL;
    if (result) {
        fprintf(stderr, "Destination request failed (SDK error %d).\n", result);
    } else if ((list || order) && json_object_object_get_ex(getJSONResponse(), "items", &items) &&
               json_object_is_type(items, json_type_array)) {
        printf("Destinations returned: %zu\n", json_object_array_length(items));
    } else {
        puts("Destination response received.");
    }
    cleanUp();
    return result ? EXIT_FAILURE : EXIT_SUCCESS;
}
