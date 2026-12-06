#include <route4me.h>
#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
    if (argc != 5 || (strcmp(argv[1], "flags") && strcmp(argv[1], "addresses"))) {
        fputs("Usage: UpdateDestinationFieldsV4 flags|addresses ROUTE_ID|- DESTINATION_ID|- JSON_FILE\n"
              "flags reads optional is_visited and is_departed booleans.\n"
              "addresses reads optional parameters and addresses fields.\n", stderr);
        return EXIT_FAILURE;
    }
    char *key = getenv("ROUTE4ME_API_KEY");
    if (!key || !*key || strlen(key) >= 100) {
        fputs("Set ROUTE4ME_API_KEY to a nonempty key shorter than 100 bytes.\n", stderr);
        return EXIT_FAILURE;
    }
    int64_t id, *id_arg = NULL;
    if (strcmp(argv[3], "-")) {
        char *end;
        errno = 0;
        intmax_t n = strtoimax(argv[3], &end, 10);
        if (errno == ERANGE || end == argv[3] || *end || n < INT64_MIN || n > INT64_MAX) {
            fputs("Use a signed 64-bit destination ID or -.\n", stderr);
            return EXIT_FAILURE;
        }
        id = (int64_t)n;
        id_arg = &id;
    }
    json_object *fields = json_object_from_file(argv[4]);
    if (!json_object_is_type(fields, json_type_object)) {
        fputs("The file must contain a JSON object.\n", stderr);
        json_object_put(fields);
        return EXIT_FAILURE;
    }
    const char *route_id = strcmp(argv[2], "-") ? argv[2] : NULL;
    init(key, 0);
    int result = ERR_PARAM;
    if (!strcmp(argv[1], "flags")) {
        json_object *visited = json_object_object_get(fields, "is_visited");
        json_object *departed = json_object_object_get(fields, "is_departed");
        if ((!visited || json_object_is_type(visited, json_type_boolean)) &&
            (!departed || json_object_is_type(departed, json_type_boolean))) {
            int v = json_object_get_boolean(visited), d = json_object_get_boolean(departed);
            result = set_route_address_flags_v4(route_id, id_arg, visited ? &v : NULL, departed ? &d : NULL);
        }
    } else {
        result = update_route_address_collection_v4(route_id, id_arg, json_object_object_get(fields, "parameters"),
                                                   json_object_object_get(fields, "addresses"), NULL);
    }
    if (result)
        fprintf(stderr, "Destination update failed (SDK error %d).\n", result);
    else if (getRawResponse() && *getRawResponse())
        puts(getRawResponse());
    else
        puts("Destination update acknowledged.");
    cleanUp();
    json_object_put(fields);
    return result ? EXIT_FAILURE : EXIT_SUCCESS;
}
