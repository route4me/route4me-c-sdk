#include <route4me.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
    int get = argc == 3 && !strcmp(argv[1], "get");
    int create = argc == 3 && !strcmp(argv[1], "create");
    int remove = argc == 3 && !strcmp(argv[1], "delete");
    if (!(get || create || remove)) {
        fputs("Usage: OaReportSettings get USER_ID | create SETTINGS.json | delete USER_ID\n", stderr);
        return EXIT_FAILURE;
    }
    char *key = getenv("ROUTE4ME_API_KEY");
    if (!key || !*key || strlen(key) >= 100) {
        fputs("Set ROUTE4ME_API_KEY to a nonempty key shorter than 100 bytes.\n", stderr);
        return EXIT_FAILURE;
    }
    char *body = NULL;
    if (create && deserialize(argv[2], &body)) {
        fputs("Could not read the settings JSON file.\n", stderr);
        return EXIT_FAILURE;
    }
    init(key, 0);
    int result;
    if (get)
        result = get_oa_report_settings(argv[2]);
    else if (create)
        result = create_oa_report_settings(body);
    else
        result = delete_oa_report_settings(argv[2]);
    free(body);

    if (result) {
        fprintf(stderr, "Report settings request failed (SDK error %d).\n", result);
    } else if (remove) {
        json_object *message = NULL;
        json_object_object_get_ex(getJSONResponse(), "message", &message);
        puts(json_object_get_string(message));
    } else {
        json_object *settings = NULL;
        json_object_object_get_ex(getJSONResponse(), "settings", &settings);
        printf("Report settings fields returned: %d\n", json_object_object_length(settings));
    }
    cleanUp();
    return result ? EXIT_FAILURE : EXIT_SUCCESS;
}
