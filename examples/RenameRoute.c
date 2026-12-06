#include <route4me.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
    if (argc != 3) {
        fputs("Usage: RenameRoute ROUTE_ID NEW_NAME\n", stderr);
        return EXIT_FAILURE;
    }
    char *key = getenv("ROUTE4ME_API_KEY");
    if (!key || !*key || strlen(key) >= 100) {
        fputs("Set ROUTE4ME_API_KEY to a nonempty key shorter than 100 bytes.\n", stderr);
        return EXIT_FAILURE;
    }
    init(key, 0);
    int result = rename_route_v4(argv[1], argv[2]);
    if (result)
        fprintf(stderr, "Rename request failed (SDK error %d).\n", result);
    else if (getRawResponse()) {
        puts(getRawResponse());
        json_object *success = NULL;
        if (json_object_object_get_ex(getJSONResponse(), "success", &success) &&
            json_object_is_type(success, json_type_boolean) && !json_object_get_boolean(success))
            result = ERR_API;
    }
    cleanUp();
    return result ? EXIT_FAILURE : EXIT_SUCCESS;
}
