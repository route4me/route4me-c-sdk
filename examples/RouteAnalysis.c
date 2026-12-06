#include <route4me.h>
#include <errno.h>
#include <inttypes.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int read_number(const char *text, int64_t *value)
{
    char *end;
    if (*text < '0' || *text > '9')
        return 0;
    errno = 0;
    intmax_t number = strtoimax(text, &end, 10);
    if (*end || errno == ERANGE || number > INT64_MAX)
        return 0;
    *value = (int64_t)number;
    return 1;
}

static int save_report(const char *path, size_t size)
{
    FILE *file = fopen(path, "wb");
    if (!file) {
        perror(path);
        return EXIT_FAILURE;
    }
    int complete = size == 0 || fwrite(getRawResponse(), 1, size, file) == size;
    if (fclose(file) != 0 || !complete) {
        fprintf(stderr, "Could not write the entire report to %s.\n", path);
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}

int main(int argc, char **argv)
{
    char *key = getenv("ROUTE4ME_API_KEY");
    if (!key || !*key || strlen(key) >= 100) {
        fputs("Set ROUTE4ME_API_KEY to a nonempty key shorter than 100 bytes.\n", stderr);
        return EXIT_FAILURE;
    }
    int show_savings = 1;
    struct OaAnalysisSections sections = {.show_savings = &show_savings};
    int64_t member, from, to, start, length;
    const char *output = NULL;
    size_t size = 0;
    int result = ERR_PARAM;

    init(key, 0);
    if (argc == 3 && !strcmp(argv[1], "vehicles") && read_number(argv[2], &length)) {
        result = list_oa_vehicle_info(length);
    } else if (argc == 5 && !strcmp(argv[1], "statistics") && read_number(argv[3], &from) && read_number(argv[4], &to)) {
        static const char *const resources[] = {"gps-tracks", "analysis-sessions", "depots", "routes",
                                                "route-destinations", "stops", "telematics-connections"};
        for (size_t i = 0; i < sizeof(resources) / sizeof(resources[0]); ++i) {
            if (!strcmp(argv[2], resources[i])) {
                result = get_oa_grouped_statistics((enum OaStatistic)i, from, to);
                break;
            }
        }
    } else if (argc == 3 && !strcmp(argv[1], "report")) {
        result = get_oa_analysis_report(argv[2], &sections);
    } else if (argc == 3 && !strcmp(argv[1], "original-route")) {
        result = get_oa_analysis_original_route_summary(argv[2], NULL);
    } else if (argc == 3 && !strcmp(argv[1], "analyzed-route")) {
        result = get_oa_analysis_route_summary(argv[2], NULL);
    } else if (argc == 5 && !strcmp(argv[1], "member") && read_number(argv[2], &member)
               && read_number(argv[3], &from) && read_number(argv[4], &to)) {
        result = get_oa_analysis_member_summary(member, from, to, &sections);
    } else if (argc == 6 && !strcmp(argv[1], "monitor") && read_number(argv[2], &start)
               && start <= INT_MAX && read_number(argv[3], &length) && length <= INT_MAX
               && read_number(argv[4], &from) && read_number(argv[5], &to)) {
        result = get_oa_analysis_monitoring((int)start, (int)length, from, to);
    } else if (argc == 6 && !strcmp(argv[1], "download") && read_number(argv[2], &member)
               && read_number(argv[3], &from) && read_number(argv[4], &to)) {
        output = argv[5];
        result = download_oa_analysis_report(member, from, to, &size);
    } else if (argc == 4 && !strcmp(argv[1], "download-comparison")) {
        output = argv[3];
        result = download_oa_routes_comparison_report(argv[2], &size);
    }

    int status = EXIT_FAILURE;
    if (result == ERR_PARAM) {
        fputs("Usage: RouteAnalysis report REPORT_ID | original-route ROUTE_ID | analyzed-route ANALYZED_ROUTE_ID\n"
              "       RouteAnalysis member MEMBER_ID FROM_TS TRIM_TS | monitor START LENGTH TS_FROM TS_TO\n"
              "       RouteAnalysis statistics RESOURCE FROM_TS TRIM_TS\n"
              "       RouteAnalysis vehicles LIMIT\n"
              "       Resources: gps-tracks, analysis-sessions, depots, routes, route-destinations, stops, telematics-connections\n"
              "       RouteAnalysis download MEMBER_ID FROM_TS TRIM_TS OUTPUT.xls\n"
              "       RouteAnalysis download-comparison ANALYZED_ROUTE_ID OUTPUT.xls\n", stderr);
    } else if (result) {
        fprintf(stderr, "Analysis request failed (SDK error %d).\n", result);
    } else if (output) {
        status = save_report(output, size);
    } else {
        if (getRawResponse())
            puts(getRawResponse());
        status = EXIT_SUCCESS;
    }
    cleanUp();
    return status;
}
