#include <route4me.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
    if (argc != 2 || !*argv[1]) {
        fputs("Usage: DeleteDepotJob JOB_ID\n", stderr);
        return EXIT_FAILURE;
    }
    char *key = getenv("ROUTE4ME_API_KEY");
    if (!key || !*key || strlen(key) >= 100) {
        fputs("Set ROUTE4ME_API_KEY to a nonempty key shorter than 100 bytes.\n", stderr);
        return EXIT_FAILURE;
    }
    init(key, 0);
    int result = delete_depot_job(argv[1]);
    cleanUp();
    if (result) {
        fprintf(stderr, "Depot job deletion failed (SDK error %d).\n", result);
        return EXIT_FAILURE;
    }
    puts("Depot job deletion acknowledged.");
    return EXIT_SUCCESS;
}
