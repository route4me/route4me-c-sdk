#include <route4me.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(void)
{
    char *key = getenv("ROUTE4ME_API_KEY");
    if (!key || !*key || strlen(key) >= 100) {
        fputs("Set ROUTE4ME_API_KEY to a nonempty key shorter than 100 bytes.\n", stderr);
        return EXIT_FAILURE;
    }

    init(key, 0);
    int result = list_avoidance_zones_v5();
    if (result) {
        fprintf(stderr, "Avoidance zone request failed (SDK error %d).\n", result);
    } else {
        json_object *response = getJSONResponse(), *zones = NULL;
        if (json_object_is_type(response, json_type_object)
            && json_object_object_get_ex(response, "results", &zones)
            && json_object_is_type(zones, json_type_array)) {
            printf("Avoidance zones returned: %zu\n", json_object_array_length(zones));
        } else {
            fputs("Expected an avoidance zone results array.\n", stderr);
            result = ERR_JSON;
        }
    }
    cleanUp();
    return result ? EXIT_FAILURE : EXIT_SUCCESS;
}
