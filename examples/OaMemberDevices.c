#include <route4me.h>
#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* OA member devices: Linux/Route4Me OA/Devices in the route4me-curl repository. */
int main(int argc, char **argv)
{
    int list = (argc == 2 || argc == 3) && !strcmp(argv[1], "list");
    int device = argc == 3 && !strcmp(argv[1], "device");
    int track = argc == 3 && !strcmp(argv[1], "track");
    int stop = argc == 4 && !strcmp(argv[1], "stop");
    if (!list && !device && !track && !stop) {
        fputs("Usage: OaMemberDevices list [MEMBER_ID]\n"
              "       OaMemberDevices device|track DEVICE_ID\n"
              "       OaMemberDevices stop DEVICE_ID UNIX_SECONDS\n", stderr);
        return EXIT_FAILURE;
    }
    uint64_t timestamp = 0;
    if (stop) {
        char *end;
        errno = 0;
        uintmax_t value = strtoumax(argv[3], &end, 10);
        if (!*argv[3] || argv[3][strspn(argv[3], "0123456789")] || *end || errno == ERANGE || value > UINT64_MAX) {
            fputs("Supply a nonnegative Unix timestamp in seconds.\n", stderr);
            return EXIT_FAILURE;
        }
        timestamp = (uint64_t)value;
    }
    char *key = getenv("ROUTE4ME_API_KEY");
    if (!key || !*key || strlen(key) >= 100) {
        fputs("Set ROUTE4ME_API_KEY to a nonempty key shorter than 100 bytes.\n", stderr);
        return EXIT_FAILURE;
    }
    init(key, 0);
    int result;
    if (list)
        result = list_oa_member_devices(argc == 3 ? argv[2] : NULL);
    else if (device)
        result = get_oa_member_device(argv[2]);
    else if (track)
        result = get_oa_member_device_track(argv[2]);
    else
        result = get_oa_member_device_stop(argv[2], timestamp);

    if (result)
        fprintf(stderr, "Member device request failed (SDK error %d).\n", result);
    else if (stop)
        puts("Stop record received.");
    else {
        json_object *records = getJSONResponse();
        if (!track)
            json_object_object_get_ex(getJSONResponse(), "data", &records);
        printf("%zu %s returned.\n", json_object_array_length(records), track ? "track points" : "device records");
    }
    cleanUp();
    return result ? EXIT_FAILURE : EXIT_SUCCESS;
}
