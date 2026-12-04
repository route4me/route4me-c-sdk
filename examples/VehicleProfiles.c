#include <route4me.h>
#include <errno.h>
#include <inttypes.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int nonnegative(const char *text, int *value)
{
    if (!*text || strspn(text, "0123456789") != strlen(text))
        return 0;
    errno = 0;
    char *end;
    long number = strtol(text, &end, 10);
    if (*end || errno == ERANGE || number > INT_MAX)
        return 0;
    *value = (int)number;
    return 1;
}

int main(int argc, char **argv)
{
    char *key = getenv("ROUTE4ME_API_KEY");
    if (!key || !*key || strlen(key) >= 100) {
        fputs("Set ROUTE4ME_API_KEY to a key shorter than 100 bytes.\n", stderr);
        return EXIT_FAILURE;
    }

    init(key, 0);
    int result = ERR_PARAM;
    int pagination, page, per_page;
    if (argc == 5 && !strcmp(argv[1], "list") &&
        nonnegative(argv[2], &pagination) && nonnegative(argv[3], &page) &&
        nonnegative(argv[4], &per_page))
        result = list_vehicle_profiles(pagination, page, per_page);
    else if (argc == 2 && !strcmp(argv[1], "list"))
        result = list_vehicle_profiles_v5(NULL);
    else if (argc == 3 && !strcmp(argv[1], "list-by-id")) {
        char *end;
        errno = 0;
        intmax_t number = strtoimax(argv[2], &end, 10);
        if (end != argv[2] && !*end && errno != ERANGE && number >= INT64_MIN && number <= INT64_MAX) {
            int64_t id = (int64_t)number;
            struct VehicleProfileQuery query = {.id = &id};
            result = list_vehicle_profiles_v5(&query);
        }
    }
    else if (argc == 3 && !strcmp(argv[1], "create"))
        result = create_vehicle_profile(argv[2]);
    else if (argc == 3 && !strcmp(argv[1], "get"))
        result = get_vehicle_profile(argv[2]);
    else if (argc == 4 && !strcmp(argv[1], "update"))
        result = update_vehicle_profile(argv[2], argv[3]);
    else if (argc == 3 && !strcmp(argv[1], "delete"))
        result = delete_vehicle_profile(argv[2]);
    else if (argc == 2 && !strcmp(argv[1], "capacity-list"))
        result = list_vehicle_capacity_profiles_v5(NULL);
    else if (argc == 4 && !strcmp(argv[1], "capacity-list") &&
             nonnegative(argv[2], &page) && nonnegative(argv[3], &per_page) && page && per_page) {
        struct VehicleCapacityProfileQuery query = {.page = page, .per_page = per_page};
        result = list_vehicle_capacity_profiles_v5(&query);
    } else if (argc == 4 && !strcmp(argv[1], "capacity-update"))
        result = update_vehicle_capacity_profile_v5(argv[2], argv[3]);

    if (result == ERR_PARAM)
        fputs("Usage: VehicleProfiles list [PAGINATE PAGE PER_PAGE] | list-by-id PROFILE_ID\n"
              "       VehicleProfiles create PROFILE_JSON\n"
              "       VehicleProfiles get PROFILE_ID\n"
              "       VehicleProfiles update PROFILE_ID PARTIAL_PROFILE_JSON\n"
              "       VehicleProfiles delete PROFILE_ID\n"
              "       VehicleProfiles capacity-list [PAGE PER_PAGE]\n"
              "       VehicleProfiles capacity-update CAPACITY_PROFILE_ID PARTIAL_PROFILE_JSON\n"
              "PAGINATE is 0 or 1. PAGE and PER_PAGE start at 1.\n"
              "Example JSON: {\"name\":\"Delivery van\"}\n", stderr);
    else if (result)
        fprintf(stderr, "Vehicle profile request failed (SDK error %d).\n", result);
    else if (getRawResponse())
        puts(getRawResponse());
    cleanUp();
    return result == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
