#include <route4me.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
    if (argc != 2 || !*argv[1]) {
        fputs("Usage: VehicleGpsHistory VEHICLE_ID\n", stderr);
        return EXIT_FAILURE;
    }
    char *key = getenv("ROUTE4ME_API_KEY");
    if (!key || !*key || strlen(key) >= 100) {
        fputs("Set ROUTE4ME_API_KEY to a nonempty key shorter than 100 bytes.\n", stderr);
        return EXIT_FAILURE;
    }

    init(key, 0);
    int result = get_vehicle_gps_history_v5(argv[1]);
    if (result)
        fprintf(stderr, "Vehicle GPS history request failed (SDK error %d).\n", result);
    else
        puts("Vehicle GPS history response received.");
    cleanUp();
    return result ? EXIT_FAILURE : EXIT_SUCCESS;
}
