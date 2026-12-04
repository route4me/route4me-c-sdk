#include <route4me.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
    int docs = argc == 2 && !strcmp(argv[1], "docs");
    int jobs = argc == 2 && !strcmp(argv[1], "jobs");
    int job = (argc == 3 || argc == 4) && !strcmp(argv[1], "job");
    int routes = argc == 3 && !strcmp(argv[1], "routes");
    if (!(docs || jobs || job || routes)) {
        fputs("Usage: DepotReads docs | jobs | job JOB_ID [PAGE] | routes DEPOT_ID\n", stderr);
        return EXIT_FAILURE;
    }

    char *key = docs ? "" : getenv("ROUTE4ME_API_KEY");
    if (!docs && (!key || !*key || strlen(key) >= 100)) {
        fputs("Set ROUTE4ME_API_KEY to a nonempty key shorter than 100 bytes.\n", stderr);
        return EXIT_FAILURE;
    }

    init(key, 0);
    int result;
    if (docs)
        result = get_depot_docs();
    else if (jobs)
        result = list_depot_jobs();
    else if (job)
        result = get_depot_job(argv[2], argc == 4 ? argv[3] : NULL);
    else
        result = get_depot_routes(argv[2]);

    if (result) {
        fprintf(stderr, "Depot request failed (SDK error %d).\n", result);
    } else if (docs) {
        json_object *version = NULL;
        json_object_object_get_ex(getJSONResponse(), "swagger", &version);
        printf("Swagger version: %s\n", json_object_get_string(version));
    } else {
        json_object *items = getJSONResponse();
        if (routes)
            json_object_object_get_ex(getJSONResponse(), "routes", &items);
        printf("%s returned: %zu\n", routes ? "Routes" : "Job records", json_object_array_length(items));
    }
    cleanUp();
    return result ? EXIT_FAILURE : EXIT_SUCCESS;
}
