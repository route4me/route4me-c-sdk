#include <route4me.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int positive(const char *text, int *out)
{
    if (*text < '0' || *text > '9')
        return 0;
    char *end;
    errno = 0;
    long value = strtol(text, &end, 10);
    if (*end || errno == ERANGE || value <= 0 || value > INT_MAX)
        return 0;
    *out = (int)value;
    return 1;
}

int main(int argc, char **argv)
{
    char *key = getenv("ROUTE4ME_API_KEY");
    if (!key || !*key || strlen(key) >= 100) {
        fputs("Set ROUTE4ME_API_KEY to a nonempty key shorter than 100 bytes.\n", stderr);
        return EXIT_FAILURE;
    }

    init(key, 0);
    int result = ERR_PARAM;
    long job_http_status = 0;
    struct VehiclePageQuery query = {0};
    if (argc == 3 && !strcmp(argv[1], "status"))
        result = get_vehicle_job_status(argv[2]);
    else if (argc == 3 && !strcmp(argv[1], "result"))
        result = get_vehicle_job_result(argv[2]);
    else if (argc == 3 && !strcmp(argv[1], "status-bearer"))
        result = get_vehicle_job_status_bearer_v5(argv[2], &job_http_status);
    else if (argc == 3 && !strcmp(argv[1], "result-bearer"))
        result = get_vehicle_job_result_bearer_v5(argv[2], &job_http_status);
    else if (argc == 3 && !strcmp(argv[1], "state"))
        result = get_vehicles_by_state(argv[2]);
    else if (argc >= 3 && argc <= 5 && !strcmp(argv[1], "track"))
        result = get_vehicle_track_v5(argv[2], argc >= 4 ? argv[3] : NULL, argc == 5 ? argv[4] : NULL);
    else if (argc == 3 && !strcmp(argv[1], "profile-by-plate"))
        result = get_vehicle_profile_by_license_plate_v5(argv[2]);
    else if (argc == 3 && !strcmp(argv[1], "locations")) {
        json_object *ids = json_tokener_parse(argv[2]);
        result = get_vehicle_locations_v5(ids);
        json_object_put(ids);
    }
    else if (argc == 2 && !strcmp(argv[1], "page"))
        result = get_paginated_vehicles(NULL);
    else if (argc == 4 && !strcmp(argv[1], "page") &&
             positive(argv[2], &query.page) && positive(argv[3], &query.per_page))
        result = get_paginated_vehicles(&query);

    if (job_http_status)
        fprintf(stderr, "Vehicle job request returned HTTP %ld.\n", job_http_status);
    if (result == ERR_PARAM)
        fputs("Usage: VehicleReads status JOB_ID | result JOB_ID | state STATE | page [PAGE PER_PAGE]\n"
              "       VehicleReads status-bearer JOB_ID | result-bearer JOB_ID\n"
              "       VehicleReads locations '[\"VEHICLE_ID_1\",\"VEHICLE_ID_2\"]'\n"
              "       VehicleReads track VEHICLE_ID [START [END]] | profile-by-plate LICENSE_PLATE\n", stderr);
    else if (result)
        fprintf(stderr, "Vehicle request failed (SDK error %d).\n", result);
    else if (getRawResponse())
        puts(getRawResponse());
    cleanUp();
    return result ? EXIT_FAILURE : EXIT_SUCCESS;
}
