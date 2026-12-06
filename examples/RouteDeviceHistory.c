#include <route4me.h>
#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int parse_integer(const char *text, int64_t *value)
{
    char *end;
    errno = 0;
    intmax_t parsed = strtoimax(text, &end, 10);
    if (errno || end == text || *end || parsed < INT64_MIN || parsed > INT64_MAX)
        return 0;
    *value = (int64_t)parsed;
    return 1;
}

int main(int argc, char **argv)
{
    int export_member = argc == 3 && !strcmp(argv[1], "export-member");
    if (!export_member && argc != 4 && argc != 6) {
        fputs("Usage: RouteDeviceHistory ROUTE_ID MEMBER_ID|- PERIOD [START_SECONDS END_SECONDS]\n"
              "       RouteDeviceHistory export-member MEMBER_ID\n", stderr);
        return EXIT_FAILURE;
    }
    int member_query = export_member || strcmp(argv[2], "-") != 0;
    int64_t member = 0;
    struct DeviceHistoryDateRange range;
    if ((member_query && (!parse_integer(argv[2], &member) || member <= 0)) ||
        (argc == 6 && (!parse_integer(argv[4], &range.start_date) || !parse_integer(argv[5], &range.end_date)))) {
        fputs("Supply a positive member ID and integer timestamps.\n", stderr);
        return EXIT_FAILURE;
    }
    char *key = getenv("ROUTE4ME_API_KEY");
    if (!key || !*key || strlen(key) >= 100) {
        fputs("Set ROUTE4ME_API_KEY to a nonempty key shorter than 100 bytes.\n", stderr);
        return EXIT_FAILURE;
    }
    init(key, 0);
    const struct DeviceHistoryDateRange *dates = argc == 6 ? &range : NULL;
    int result;
    if (export_member)
        result = export_member_tracking_history_v5(member);
    else if (member_query)
        result = get_member_route_device_history(member, argv[1], argv[3], dates);
    else
        result = get_route_device_history(argv[1], argv[3], dates);
    if (result)
        fprintf(stderr, "Device history request failed (SDK error %d).\n", result);
    else if (getRawResponse())
        puts(getRawResponse());
    cleanUp();
    return result ? EXIT_FAILURE : EXIT_SUCCESS;
}
