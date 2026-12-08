#include <route4me.h>
#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *optional_field(const char *text)
{
    return strcmp(text, "-") ? text : NULL;
}

int main(int argc, char **argv)
{
    int view = argc == 4 && !strcmp(argv[1], "view");
    int download = argc == 4 && !strcmp(argv[1], "download");
    int channel = argc == 3 && !strcmp(argv[1], "channel");
    int territories = argc == 4 && !strcmp(argv[1], "territories");
    int create_territory = (argc == 4 || argc == 5) && !strcmp(argv[1], "create-territory");
    int job_update = argc == 7 && !strcmp(argv[1], "update-job");
    int depot_update = argc == 9 && !strcmp(argv[1], "update-depot");
    int simulate = argc == 6 && !strcmp(argv[1], "simulate");
    if (!view && !download && !channel && !territories && !create_territory && !job_update && !depot_update && !simulate) {
        fputs("Usage: DepotFiles view|download JOB_ID OUTPUT_FILE\n"
              "       DepotFiles channel OUTPUT_FILE\n"
              "       DepotFiles territories PAGE OUTPUT_FILE\n"
              "       DepotFiles create-territory VENDORS [STORES] OUTPUT_FILE\n"
              "       DepotFiles update-job JOB_ID FUEL|- INFLATION|- MPG|- OUTPUT_FILE\n"
              "       DepotFiles update-depot DEPOT_ID NAME DRIVER|- VEHICLE|- ONETIME|- RECURRING|- OUTPUT_FILE\n"
              "       DepotFiles simulate DEPOTS_CSV LOCATIONS_CSV SETTINGS_JSON OUTPUT_FILE\n", stderr);
        return EXIT_FAILURE;
    }

    uint64_t page = 0;
    char *key = "";
    if (territories) {
        char *end;
        errno = 0;
        uintmax_t value = strtoumax(argv[2], &end, 10);
        if (argv[2][0] < '0' || argv[2][0] > '9' || *end || errno == ERANGE || value > UINT64_MAX) {
            fputs("Supply an unsigned decimal page number.\n", stderr);
            return EXIT_FAILURE;
        }
        page = (uint64_t)value;
    }
    if (territories || create_territory || job_update || depot_update || simulate) {
        key = getenv("ROUTE4ME_API_KEY");
        if (!key || !*key || strlen(key) >= 100) {
            fputs("Set ROUTE4ME_API_KEY to a nonempty key shorter than 100 bytes.\n", stderr);
            return EXIT_FAILURE;
        }
    }

    struct DepotHttpResponse response = {0};
    json_object *settings = simulate ? json_object_from_file(argv[4]) : NULL;
    if (simulate && !json_object_is_type(settings, json_type_object)) {
        fputs("Supply a JSON object containing the simulation text fields.\n", stderr);
        json_object_put(settings);
        return EXIT_FAILURE;
    }
    init(key, 0);
    int result;
    if (simulate)
        result = create_depot_simulation(argv[2], argv[3], settings, &response);
    else if (view)
        result = view_depot_job(argv[2], &response);
    else if (download)
        result = download_depot_job(argv[2], &response);
    else if (channel)
        result = get_depot_channel(&response);
    else if (territories)
        result = list_depot_territories(page, &response);
    else if (create_territory)
        result = create_legacy_depot_territory(argv[2], argc == 5 ? argv[3] : NULL, &response);
    else if (job_update) {
        const struct DepotJobUpdate update = {optional_field(argv[3]), optional_field(argv[4]), optional_field(argv[5])};
        result = update_depot_job(argv[2], &update, &response);
    } else {
        const struct DepotUpdate update = {argv[3], optional_field(argv[4]), optional_field(argv[5]),
                                          optional_field(argv[6]), optional_field(argv[7])};
        result = update_depot(argv[2], &update, &response);
    }
    if (result) {
        fprintf(stderr, "Depot request failed (SDK error %d, HTTP %ld).\n", result, response.status);
    } else {
        FILE *file = fopen(argv[argc - 1], "wb");
        if (!file) {
            result = EXIT_FAILURE;
        } else {
            if (response.body_size && fwrite(response.body, 1, response.body_size, file) != response.body_size)
                result = EXIT_FAILURE;
            if (fclose(file) != 0)
                result = EXIT_FAILURE;
        }
        if (result)
            fputs("Could not write the depot response file.\n", stderr);
    }
    free_depot_http_response(&response);
    json_object_put(settings);
    cleanUp();
    return result ? EXIT_FAILURE : EXIT_SUCCESS;
}
