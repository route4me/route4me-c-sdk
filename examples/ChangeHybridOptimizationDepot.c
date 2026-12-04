#include <route4me.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
    if (argc != 4 || !*argv[1] || (strcmp(argv[3], "keep-old") && strcmp(argv[3], "delete-old"))) {
        fputs("Usage: ChangeHybridOptimizationDepot OPTIMIZATION_ID NEW_DEPOTS.json keep-old|delete-old\n"
              "NEW_DEPOTS.json must contain an array of new depot address objects.\n", stderr);
        return EXIT_FAILURE;
    }
    char *key = getenv("ROUTE4ME_API_KEY");
    if (!key || !*key || strlen(key) >= 100) {
        fputs("Set ROUTE4ME_API_KEY to a nonempty key shorter than 100 bytes.\n", stderr);
        return EXIT_FAILURE;
    }
    json_object *depots = json_object_from_file(argv[2]);
    if (!json_object_is_type(depots, json_type_array) || json_object_array_length(depots) == 0) {
        fputs("Could not read a nonempty depot array.\n", stderr);
        json_object_put(depots);
        return EXIT_FAILURE;
    }

    init(key, 0);
    int result = change_hybrid_optimization_depot(argv[1], depots, !strcmp(argv[3], "delete-old"));
    json_object_put(depots);
    int success = 0;
    if (result) {
        fprintf(stderr, "Depot change request failed (SDK error %d).\n", result);
    } else {
        json_object *reply = getJSONResponse(), *status = NULL;
        if (json_object_is_type(reply, json_type_object) && json_object_object_get_ex(reply, "status", &status)
            && json_object_is_type(status, json_type_boolean)) {
            success = json_object_get_boolean(status);
            puts(success ? "Depot change succeeded." : "The service declined the depot change.");
        } else {
            fputs("Expected a boolean status in the depot change response.\n", stderr);
        }
    }
    cleanUp();
    return success ? EXIT_SUCCESS : EXIT_FAILURE;
}
