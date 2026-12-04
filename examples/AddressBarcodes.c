#include <route4me.h>
#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
    int read = (argc == 6 || argc == 7) && !strcmp(argv[2], "get");
    int save = argc == 4 && !strcmp(argv[2], "save");
    if ((!read && !save) || (strcmp(argv[1], "query-key") && strcmp(argv[1], "bearer"))) {
        fputs("AddressBarcodes query-key|bearer get ROUTE_ID DESTINATION_ID LIMIT [CURSOR]\n"
              "AddressBarcodes query-key|bearer save JSON_FILE\n", stderr);
        return EXIT_FAILURE;
    }
    char *key = getenv("ROUTE4ME_API_KEY");
    if (!key || !*key || strlen(key) >= 100) {
        fputs("Set ROUTE4ME_API_KEY to a nonempty key shorter than 100 bytes.\n", stderr);
        return EXIT_FAILURE;
    }
    enum AddressBarcodeAuthentication auth = !strcmp(argv[1], "bearer") ? BARCODE_BEARER : BARCODE_QUERY_KEY;
    int64_t destination = 0;
    uint32_t limit = 0;
    char *body = NULL;
    if (read) {
        char *end;
        errno = 0;
        intmax_t id = strtoimax(argv[4], &end, 10);
        if (errno || end == argv[4] || *end || id <= 0 || id > INT64_MAX)
            return EXIT_FAILURE;
        uintmax_t size = strtoumax(argv[5], &end, 10);
        if (errno || end == argv[5] || *end || argv[5][0] == '-' || !size || size > UINT32_MAX)
            return EXIT_FAILURE;
        destination = (int64_t)id;
        limit = (uint32_t)size;
    } else if (deserialize(argv[3], &body) != 0) {
        fputs("Could not read the barcode JSON file.\n", stderr);
        return EXIT_FAILURE;
    }
    init(key, 0);
    int status;
    if (read) {
        struct AddressBarcodeQuery query = {argv[3], &destination, &limit, argc == 7 ? argv[6] : NULL};
        status = get_address_barcodes_v5(auth, &query);
    } else {
        status = save_address_barcodes_v5(auth, body);
    }
    if (!status)
        puts(*getRawResponse() ? getRawResponse() : "Barcode scans saved.");
    else
        fprintf(stderr, "Barcode request failed (%d).\n", status);
    free(body);
    cleanUp();
    return status ? EXIT_FAILURE : EXIT_SUCCESS;
}
