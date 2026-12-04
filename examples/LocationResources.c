#include <route4me.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
    if (argc != 3 || (strcmp(argv[1], "create-facility") && strcmp(argv[1], "create-location-type"))) {
        fputs("Usage: LocationResources create-facility|create-location-type PAYLOAD_FILE\n", stderr);
        return EXIT_FAILURE;
    }
    char *key = getenv("ROUTE4ME_API_KEY");
    if (!key || !*key || strlen(key) >= 100) {
        fputs("Set ROUTE4ME_API_KEY to a nonempty key shorter than 100 bytes.\n", stderr);
        return EXIT_FAILURE;
    }
    char *body = NULL;
    if (deserialize(argv[2], &body) != 0) {
        fputs("Could not read the JSON payload file.\n", stderr);
        return EXIT_FAILURE;
    }
    init(key, 0);
    int result = !strcmp(argv[1], "create-facility") ? create_facility_v5(body) : create_location_type_v5(body);
    if (result)
        fprintf(stderr, "Creation failed (SDK error %d).\n", result);
    else if (getRawResponse())
        puts(getRawResponse());
    cleanUp();
    free(body);
    return result ? EXIT_FAILURE : EXIT_SUCCESS;
}
