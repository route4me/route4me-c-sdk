#include <route4me.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
    int create = argc == 3 && !strcmp(argv[1], "create");
    int remove = argc == 3 && !strcmp(argv[1], "delete");
    int update = argc == 3 && !strcmp(argv[1], "update");
    int filter = argc == 3 && !strcmp(argv[1], "update-by-filter");
    if (!create && !remove && !update && !filter) {
        fputs("Usage: OrderBatch create|delete|update|update-by-filter PAYLOAD_FILE\n", stderr);
        return EXIT_FAILURE;
    }
    char *key = getenv("ROUTE4ME_API_KEY");
    if (!key || !*key || strlen(key) >= 100) {
        fputs("Set ROUTE4ME_API_KEY to a nonempty key shorter than 100 bytes.\n", stderr);
        return EXIT_FAILURE;
    }
    char *payload = NULL;
    if (deserialize(argv[2], &payload) != 0) {
        fputs("Could not read the JSON payload file.\n", stderr);
        return EXIT_FAILURE;
    }
    const char *organization_key = getenv("ROUTE4ME_ORGANIZATION_API_KEY");
    init(key, 0);
    int result;
    if (create)
        result = batch_create_orders_v5(payload, organization_key);
    else if (remove)
        result = batch_delete_orders_v5(payload);
    else if (update)
        result = batch_update_orders_v5(payload);
    else
        result = batch_update_orders_by_filter_v5(payload, organization_key);
    if (result)
        fprintf(stderr, "Batch order request failed (SDK error %d).\n", result);
    else
        puts("Batch order response received.");
    cleanUp();
    free(payload);
    return result ? EXIT_FAILURE : EXIT_SUCCESS;
}
