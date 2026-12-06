#include <route4me.h>
#include <errno.h>
#include <inttypes.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int timestamp(const char *text, int64_t *value)
{
    char *end;
    errno = 0;
    intmax_t n = strtoimax(text, &end, 10);
    if (end == text || *end || errno == ERANGE || n < INT64_MIN || n > INT64_MAX)
        return 0;
    *value = (int64_t)n;
    return 1;
}

int main(int argc, char **argv)
{
    int full = argc >= 2 && !strcmp(argv[1], "history");
    int nonempty = argc >= 2 && !strcmp(argv[1], "nonempty");
    int formatted = argc == 8 && !strcmp(argv[1], "formatted");
    if (!((full || nonempty) && argc >= 4 && argc <= 6) && !formatted) {
        fputs("Usage: DeviceLocationHistory history|nonempty ROUTE_ID PERIOD [START [END]]\n"
              "       DeviceLocationHistory formatted ROUTE_ID PERIOD START END LAST_POSITION FORMAT\n", stderr);
        return EXIT_FAILURE;
    }
    int64_t start = 0, end = 0;
    if ((argc >= 5 && !timestamp(argv[4], &start)) || (argc >= 6 && !timestamp(argv[5], &end))) {
        fputs("Supply Unix timestamps in seconds.\n", stderr);
        return EXIT_FAILURE;
    }
    if (formatted && (start < INT_MIN || start > INT_MAX || end < INT_MIN || end > INT_MAX ||
                      (strcmp(argv[6], "0") && strcmp(argv[6], "1")) || !*argv[7])) {
        fputs("The formatted call takes int timestamps, a 0 or 1 last-position flag, and a format.\n", stderr);
        return EXIT_FAILURE;
    }
    char *key = getenv("ROUTE4ME_API_KEY");
    if (!key || !*key || strlen(key) >= 100) {
        fputs("Set ROUTE4ME_API_KEY to a nonempty key shorter than 100 bytes.\n", stderr);
        return EXIT_FAILURE;
    }
    init(key, 0);
    int result;
    if (formatted)
        result = get_device_location(argv[2], (int)start, (int)end, argv[3], argv[6][0] == '1', argv[7]);
    else
        result = get_device_location_history_v4(argv[2], argv[3], argc >= 5 ? &start : NULL, argc >= 6 ? &end : NULL,
                                               nonempty ? DEVICE_HISTORY_NONEMPTY_DATA : DEVICE_HISTORY_FULL_RESPONSE);
    if (result)
        fprintf(stderr, "Device history request failed (SDK error %d).\n", result);
    else if (nonempty && !getJSONResponse())
        puts("null");
    else if (getRawResponse())
        puts(getRawResponse());
    cleanUp();
    return result ? EXIT_FAILURE : EXIT_SUCCESS;
}
