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
    int result = get_auth_history_config_v5();
    if (result) {
        fprintf(stderr, "Authentication history configuration request failed (SDK error %d).\n", result);
    } else {
        json_object *config = getJSONResponse();
        json_object *capabilities = NULL, *preferences = NULL;
        if (json_object_object_get_ex(config, "api_capabilities", &capabilities) &&
            json_object_is_type(capabilities, json_type_object))
            printf("Capabilities: %d\n", json_object_object_length(capabilities));
        if (json_object_object_get_ex(config, "api_preferences", &preferences) &&
            json_object_is_type(preferences, json_type_object))
            printf("Preferences: %d\n", json_object_object_length(preferences));
    }
    cleanUp();
    return result ? EXIT_FAILURE : EXIT_SUCCESS;
}
