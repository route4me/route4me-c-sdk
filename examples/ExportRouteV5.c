#include <route4me.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
    if (argc < 3 || argc > 5) {
        fputs("Usage: ExportRouteV5 ROUTE_ID OUTPUT_FILE [FORMAT [COLUMN]]\n", stderr);
        return EXIT_FAILURE;
    }
    char *key = getenv("ROUTE4ME_API_KEY");
    if (!key || !*key || strlen(key) >= 100) {
        fputs("Set ROUTE4ME_API_KEY to a nonempty key shorter than 100 bytes.\n", stderr);
        return EXIT_FAILURE;
    }

    struct RouteExportOptions options = {0};
    int include_all_custom_fields = 0;
    const char *column = NULL;
    if (argc >= 4)
        options.format = argv[3];
    if (argc == 5) {
        column = argv[4];
        options.all_custom_fields = &include_all_custom_fields;
        options.columns = &column;
        options.column_count = 1;
    }
    init(key, 0);
    size_t length = 0;
    int result = export_route_v5(argv[1], argc == 3 ? NULL : &options, &length);
    if (result) {
        fprintf(stderr, "Route export failed (SDK error %d).\n", result);
    } else {
        FILE *out = fopen(argv[2], "wb");
        if (!out) {
            perror("Could not open export file");
            result = 1;
        } else {
            size_t written = length ? fwrite(getRawResponse(), 1, length, out) : 0;
            if (fclose(out) != 0 || written != length) {
                fputs("Could not write the complete export.\n", stderr);
                result = 1;
            } else {
                printf("Wrote %zu bytes.\n", length);
            }
        }
    }
    cleanUp();
    return result ? EXIT_FAILURE : EXIT_SUCCESS;
}
