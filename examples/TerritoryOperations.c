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

    if (argc < 2 ||
        !((!strcmp(argv[1], "update") && argc == 4) ||
          (!strcmp(argv[1], "create-job") && argc == 3) ||
          (!strcmp(argv[1], "job-status") && argc == 3) ||
          (!strcmp(argv[1], "job-result") && argc == 3) ||
          ((!strcmp(argv[1], "list") || !strcmp(argv[1], "list-addresses")) && argc == 2))) {
        fputs("TerritoryOperations update TERRITORY_ID JSON_BODY\n"
              "TerritoryOperations create-job JSON_BODY\n"
              "TerritoryOperations job-status JOB_ID\n"
              "TerritoryOperations job-result JOB_ID\n"
              "TerritoryOperations list\n"
              "TerritoryOperations list-addresses\n"
              "For create-job, supply addresses, mode and params in the JSON body.\n", stderr);
        return EXIT_FAILURE;
    }

    init(key, 0);
    int status;
    if (!strcmp(argv[1], "update"))
        status = update_territory(argv[2], argv[3]);
    else if (!strcmp(argv[1], "create-job"))
        status = create_automatic_territories_job(argv[2]);
    else if (!strcmp(argv[1], "job-status"))
        status = get_automatic_territories_job_status(argv[2]);
    else if (!strcmp(argv[1], "job-result"))
        status = get_automatic_territories_job_result(argv[2]);
    else if (!strcmp(argv[1], "list"))
        status = get_all_territories();
    else
        status = get_territories_with_addresses();

    if (!status && !strcmp(argv[1], "list") && !json_object_is_type(getJSONResponse(), json_type_array)) {
        fputs("Expected a list of territories.\n", stderr);
        status = ERR_JSON;
    }
    if (status != 0)
        fprintf(stderr, "Territory request failed (SDK error %d).\n", status);
    else if (getRawResponse())
        puts(getRawResponse());
    cleanUp();
    return status == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
