#include <route4me.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
    int v3 = argc == 5 && !strcmp(argv[1], "v3");
    int v4 = (argc >= 3 && argc <= 5) && !strcmp(argv[1], "v4");
    int criteria = argc == 4 && !strcmp(argv[1], "criteria");
    if ((!v3 && !v4 && !criteria) || (v3 && strcmp(argv[3], "0") && strcmp(argv[3], "1")) ||
        (v4 && argc >= 4 && strcmp(argv[3], "default") && strcmp(argv[3], "all") && strcmp(argv[3], "remaining"))) {
        fputs("Usage: ReoptimizeRoute v3 ROUTE_ID DISABLE_0_OR_1 CRITERION\n"
              "       ReoptimizeRoute v4 ROUTE_ID [default|all|remaining [PARAMETERS_FILE]]\n"
              "       ReoptimizeRoute criteria ROUTE_ID SETTINGS_FILE\n", stderr);
        return EXIT_FAILURE;
    }
    char *key = getenv("ROUTE4ME_API_KEY");
    if (!key || !*key || strlen(key) >= 100) {
        fputs("Set ROUTE4ME_API_KEY to a nonempty key shorter than 100 bytes.\n", stderr);
        return EXIT_FAILURE;
    }
    char *body = NULL;
    if ((criteria || (v4 && argc == 5)) && deserialize(argv[argc - 1], &body) != 0) {
        fputs("Could not read the JSON payload file.\n", stderr);
        return EXIT_FAILURE;
    }
    init(key, 0);
    int result;
    if (v3)
        result = reoptimize_route_v3(argv[2], argv[3][0] == '1', argv[4]);
    else if (criteria)
        result = optimize_route_by_criteria_v4(argv[2], body);
    else {
        int remaining = argc >= 4 && !strcmp(argv[3], "remaining");
        const int *selection = argc >= 4 && strcmp(argv[3], "default") ? &remaining : NULL;
        result = reoptimize_route_v4(argv[2], selection, body);
    }
    if (result)
        fprintf(stderr, "Route reoptimization failed (SDK error %d).\n", result);
    else if (getRawResponse())
        puts(getRawResponse());
    cleanUp();
    free(body);
    return result ? EXIT_FAILURE : EXIT_SUCCESS;
}
