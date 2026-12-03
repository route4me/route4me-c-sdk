#include <route4me.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
    char *api_key = getenv("ROUTE4ME_API_KEY");
    if (argc != 2 || argv[1][0] == '\0' || !api_key || api_key[0] == '\0') {
        fprintf(stderr, "Set ROUTE4ME_API_KEY and run RemoveConfig CONFIG_KEY.\n");
        return EXIT_FAILURE;
    }
    if (strlen(api_key) >= 100) {
        fprintf(stderr, "ROUTE4ME_API_KEY must contain fewer than 100 bytes.\n");
        return EXIT_FAILURE;
    }

    /* This example deletes the named configuration key when run manually. */
    init(api_key, 0);
    int result = remove_config(argv[1]);
    if (result == 0) {
        const char *response = getRawResponse();
        if (response)
            puts(response);
    } else {
        fprintf(stderr, "Configuration deletion failed (SDK error %d).\n", result);
    }
    cleanUp();
    return result == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
