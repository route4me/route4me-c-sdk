#include <route4me.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
    if (argc != 2 && argc != 3) {
        fputs("Usage: RapidStreetSearch ZIP_CODE [HOUSE_NUMBER]\n", stderr);
        return EXIT_FAILURE;
    }
    char *key = getenv("ROUTE4ME_API_KEY");
    if (!key || !*key || strlen(key) >= 100) {
        fputs("Set ROUTE4ME_API_KEY to a nonempty key shorter than 100 bytes.\n", stderr);
        return EXIT_FAILURE;
    }
    init(key, 0);
    int result = search_rapid_street_addresses(argv[1], argc == 3 ? argv[2] : NULL, NULL);
    if (result)
        fprintf(stderr, "Street address search failed (SDK error %d).\n", result);
    else if (getRawResponse())
        puts(getRawResponse());
    cleanUp();
    return result ? EXIT_FAILURE : EXIT_SUCCESS;
}
