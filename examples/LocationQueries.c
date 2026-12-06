#include <route4me.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
    static const struct {
        const char *command;
        int (*request)(const char *);
    } operations[] = {
        {"list", list_locations_v5},
        {"combined", get_locations_combined_v5},
        {"clusters", get_locations_clustering_v5},
        {"heatmap", get_locations_heatmap_v5},
        {"territories", get_locations_territories_v5},
        {"export-columns", get_locations_export_columns_v5},
        {"export", export_locations_v5}
    };
    int (*request)(const char *) = NULL;
    if (argc == 3) {
        for (size_t i = 0; i < sizeof(operations) / sizeof(operations[0]); ++i) {
            if (!strcmp(argv[1], operations[i].command)) {
                request = operations[i].request;
                break;
            }
        }
    }
    if (!request) {
        fputs("Usage: LocationQueries list|combined|clusters|heatmap|territories|export-columns|export REQUEST.json\n", stderr);
        return EXIT_FAILURE;
    }
    char *key = getenv("ROUTE4ME_API_KEY");
    if (!key || !*key || strlen(key) >= 100) {
        fputs("Set ROUTE4ME_API_KEY to a nonempty key shorter than 100 bytes.\n", stderr);
        return EXIT_FAILURE;
    }
    char *body = NULL;
    if (deserialize(argv[2], &body) != 0) {
        fputs("Could not read the request JSON file.\n", stderr);
        return EXIT_FAILURE;
    }
    init(key, 0);
    int result = request(body);
    free(body);
    if (result) {
        fprintf(stderr, "Location request failed (SDK error %d).\n", result);
    } else if (request == export_locations_v5) {
        json_object *reply = getJSONResponse();
        json_object *status = NULL;
        if (!reply || !json_object_object_get_ex(reply, "status", &status) || !status) {
            puts("Export submitted. The service did not provide an outcome.");
        } else if (!json_object_get_boolean(status)) {
            fputs("The service did not accept the export.\n", stderr);
            result = 1;
        } else {
            puts("Export accepted.");
        }
    } else if (getRawResponse()) {
        puts(getRawResponse());
    }
    cleanUp();
    return result ? EXIT_FAILURE : EXIT_SUCCESS;
}
