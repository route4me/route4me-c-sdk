#include <route4me.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
    if (argc != 5 || strcmp(argv[1], "--submit")) {
        fputs("Usage: VerifyDeviceLicense --submit DEVICE_ID DEVICE_TYPE FORMAT\n"
              "Submitting may create a device record on the service.\n", stderr);
        return EXIT_FAILURE;
    }
    char *key = getenv("ROUTE4ME_API_KEY");
    if (!key || !*key || strlen(key) >= 100) {
        fputs("Set ROUTE4ME_API_KEY to a nonempty key shorter than 100 bytes.\n", stderr);
        return EXIT_FAILURE;
    }
    init(key, 0);
    int status = verify_device_license(argv[2], argv[3], argv[4]);
    if (status)
        fprintf(stderr, "Device license request failed (SDK error %d).\n", status);
    else if (getJSONResponse())
        puts("The service returned a JSON license response.");
    else if (getRawResponse() && *getRawResponse())
        puts("The service returned a raw license response.");
    else
        puts("The service returned an empty response.");
    cleanUp();
    return status == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
