#include <route4me.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
    int upload = (argc == 3 || argc == 4) && !strcmp(argv[1], "upload");
    int geofence = argc == 5 && !strcmp(argv[1], "geofence");
    if (!upload && !geofence) {
        fputs("Usage: AccountForms upload FILE [TAGS]\n"
              "       AccountForms geofence TYPE SIZE TIME_ON_SITE\n", stderr);
        return EXIT_FAILURE;
    }
    char *key = getenv("ROUTE4ME_API_KEY");
    if (!key || !*key || strlen(key) >= 100) {
        fputs("Set ROUTE4ME_API_KEY to a nonempty key shorter than 100 bytes.\n", stderr);
        return EXIT_FAILURE;
    }
    init(key, 0);
    struct AccountHttpResponse response = {0};
    int result = upload ? upload_team_file_v5(argv[2], argc == 4 ? argv[3] : NULL, &response) :
                          update_account_geofence_settings(argv[2], argv[3], argv[4], &response);
    if (result)
        fprintf(stderr, "Account request failed (HTTP %ld, SDK error %d).\n", response.status, result);
    else
        printf("HTTP %ld returned %zu response bytes.\n", response.status, response.body_size);
    free_account_http_response(&response);
    cleanUp();
    return result ? EXIT_FAILURE : EXIT_SUCCESS;
}
