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
    int result = list_drivers();
    if (result) {
        fprintf(stderr, "Driver directory request failed (SDK error %d).\n", result);
    } else {
        json_object *drivers = getJSONResponse();
        if (json_object_is_type(drivers, json_type_array)) {
            printf("Drivers returned: %zu\n", json_object_array_length(drivers));
        } else {
            fputs("Expected a driver array.\n", stderr);
            result = ERR_JSON;
        }
    }
    cleanUp();
    return result ? EXIT_FAILURE : EXIT_SUCCESS;
}
