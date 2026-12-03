#include <route4me.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
    char *key = getenv("ROUTE4ME_API_KEY");
    if (!key || !*key || strlen(key) >= 100) {
        fputs("Set ROUTE4ME_API_KEY to a nonempty key shorter than 100 bytes.\n", stderr);
        return EXIT_FAILURE;
    }
    int batch = argc == 3 && !strcmp(argv[1], "batch");
    int uploaded = argc == 3 && !strcmp(argv[1], "uploaded");
    int file = argc == 4 && !strcmp(argv[1], "file");
    if (!(batch || uploaded || file)) {
        fputs("GeocodeUploads batch JSON_ROWS_DOCUMENT\n"
              "GeocodeUploads uploaded UPLOAD_ID\n"
              "GeocodeUploads file UPLOAD_ID LOCAL_CSV_OR_XLS\n", stderr);
        return EXIT_FAILURE;
    }
    init(key, 0);
    int result = batch ? upload_addresses_for_geocoding(argv[2]) :
        geocode_uploaded_file(argv[2], file ? argv[3] : NULL);
    if (result)
        fprintf(stderr, "Geocoding request failed (SDK error %d).\n", result);
    else if (getRawResponse())
        puts(getRawResponse());
    cleanUp();
    return result == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
