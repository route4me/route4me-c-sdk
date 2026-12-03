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

    init(key, 0);
    int result = ERR_PARAM;
    if (argc == 3 && !strcmp(argv[1], "create"))
        result = create_vehicle_v5(argv[2]);
    else if (argc == 3 && !strcmp(argv[1], "get"))
        result = get_vehicle_v5(argv[2]);
    else if (argc == 4 && !strcmp(argv[1], "update"))
        result = update_vehicle_v5(argv[2], argv[3]);
    else if (argc == 3 && !strcmp(argv[1], "delete"))
        result = delete_vehicle_v5(argv[2]);
    else if (argc == 3 && !strcmp(argv[1], "search"))
        result = search_vehicles_v5(argv[2]);
    else if (argc == 3 && !strcmp(argv[1], "assign-member"))
        result = assign_vehicle_to_member_v5(argv[2]);

    if (result == ERR_PARAM)
        fputs("Usage: VehicleOperations create JSON | get ID | update ID JSON | delete ID\n"
              "       VehicleOperations search JSON | assign-member JSON\n", stderr);
    else if (result)
        fprintf(stderr, "Vehicle request failed (SDK error %d).\n", result);
    else if (getRawResponse())
        puts(getRawResponse());
    cleanUp();
    return result ? EXIT_FAILURE : EXIT_SUCCESS;
}
