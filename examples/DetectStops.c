#include <route4me.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
    if (argc != 2) {
        fputs("Usage: DetectStops TRACE.json\n", stderr);
        return EXIT_FAILURE;
    }
    char *key = getenv("ROUTE4ME_API_KEY");
    if (!key || !*key || strlen(key) >= 100) {
        fputs("Set ROUTE4ME_API_KEY to a nonempty key shorter than 100 bytes.\n", stderr);
        return EXIT_FAILURE;
    }
    char *request = NULL;
    if (deserialize(argv[1], &request)) {
        fputs("Could not read the stop detection request file.\n", stderr);
        return EXIT_FAILURE;
    }
    init(key, 0);
    int result = detect_oa_stops(request);
    free(request);
    if (result)
        fprintf(stderr, "Stop detection failed (SDK error %d).\n", result);
    else
        puts(getRawResponse());
    cleanUp();
    return result ? EXIT_FAILURE : EXIT_SUCCESS;
}
