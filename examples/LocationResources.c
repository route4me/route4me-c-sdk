#include <route4me.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
    int create_facility = argc == 3 && !strcmp(argv[1], "create-facility");
    int create_type = argc == 3 && !strcmp(argv[1], "create-location-type");
    int list_types = argc == 2 && !strcmp(argv[1], "list-location-types");
    int get_type = argc == 3 && !strcmp(argv[1], "get-location-type");
    int update_type = argc == 4 && !strcmp(argv[1], "update-location-type");
    int delete_type = argc == 3 && !strcmp(argv[1], "delete-location-type");
    if (!create_facility && !create_type && !list_types && !get_type && !update_type && !delete_type) {
        fputs("Usage: LocationResources create-facility|create-location-type PAYLOAD_FILE\n"
              "       LocationResources list-location-types | get-location-type LOCATION_TYPE_ID\n"
              "       LocationResources update-location-type LOCATION_TYPE_ID PAYLOAD_FILE\n"
              "       LocationResources delete-location-type LOCATION_TYPE_ID\n", stderr);
        return EXIT_FAILURE;
    }
    char *key = getenv("ROUTE4ME_API_KEY");
    if (!key || !*key || strlen(key) >= 100) {
        fputs("Set ROUTE4ME_API_KEY to a nonempty key shorter than 100 bytes.\n", stderr);
        return EXIT_FAILURE;
    }
    char *body = NULL;
    if ((create_facility || create_type || update_type) && deserialize(argv[argc - 1], &body) != 0) {
        fputs("Could not read the JSON payload file.\n", stderr);
        return EXIT_FAILURE;
    }
    init(key, 0);
    int result;
    if (create_facility)
        result = create_facility_v5(body);
    else if (create_type)
        result = create_location_type_v5(body);
    else if (list_types)
        result = list_location_types_v5();
    else if (get_type)
        result = get_location_type_v5(argv[2]);
    else if (update_type)
        result = update_location_type_v5(argv[2], body);
    else
        result = delete_location_type_v5(argv[2]);

    if (result) {
        fprintf(stderr, "Location resource request failed (SDK error %d).\n", result);
    } else if (delete_type) {
        json_object *status = NULL;
        if (json_object_object_get_ex(getJSONResponse(), "status", &status) && json_object_get_boolean(status))
            puts("Location type deleted.");
        else {
            fputs("The service did not confirm deletion.\n", stderr);
            result = ERR_API;
        }
    } else if (getRawResponse()) {
        puts(getRawResponse());
    }
    cleanUp();
    free(body);
    return result ? EXIT_FAILURE : EXIT_SUCCESS;
}
