#include <route4me.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
    int lookup = (argc == 3 || argc == 4) && !strcmp(argv[1], "geocode");
    int suggest = argc == 5 && !strcmp(argv[1], "autocomplete");
    int distance = argc == 4 && !strcmp(argv[1], "distance");
    int detailed = 0;
    if (lookup && argc == 4) {
        detailed = !strcmp(argv[3], "detailed");
        lookup = detailed || !strcmp(argv[3], "simple");
    }
    if (suggest)
        suggest = (!strcmp(argv[3], "0") || !strcmp(argv[3], "1")) &&
                  (!strcmp(argv[4], "0") || !strcmp(argv[4], "1"));
    if (!lookup && !suggest && !distance) {
        fputs("AddressLookup geocode ADDRESS [simple|detailed]\n"
              "AddressLookup distance START_ADDRESS END_ADDRESS\n"
              "AddressLookup autocomplete ADDRESS INCLUDE_ADDRESS_BOOK INCLUDE_ORDERS (flags 0 or 1)\n", stderr);
        return EXIT_FAILURE;
    }
    char *key = getenv("ROUTE4ME_API_KEY");
    if (!key || !*key || strlen(key) >= 100) {
        fputs("Set ROUTE4ME_API_KEY to a nonempty key shorter than 100 bytes.\n", stderr);
        return EXIT_FAILURE;
    }
    init(key, 0);
    int result;
    size_t response_size = 0;
    if (distance)
        result = calculate_address_distance(argv[2], argv[3], &response_size);
    else if (lookup)
        result = geocode_address(argv[2], argc == 4 ? &detailed : NULL);
    else
        result = autocomplete_address(argv[2], argv[3][0] == '1', argv[4][0] == '1');
    if (result)
        fprintf(stderr, "Address lookup failed (SDK error %d).\n", result);
    else if (distance) {
        if (response_size && fwrite(getRawResponse(), 1, response_size, stdout) != response_size)
            result = EXIT_FAILURE;
    } else if (getRawResponse())
        puts(getRawResponse());
    cleanUp();
    return result == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
