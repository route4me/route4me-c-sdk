#include <route4me.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
    int create = argc == 3 && !strcmp(argv[1], "create");
    int get = argc == 3 && !strcmp(argv[1], "get");
    int update = argc == 4 && !strcmp(argv[1], "update");
    int remove = argc == 3 && !strcmp(argv[1], "delete");
    if (!create && !get && !update && !remove) {
        fputs("Usage: CustomerProfile create CUSTOMER.json | get ID | update ID CUSTOMER.json | delete ID\n", stderr);
        return EXIT_FAILURE;
    }
    char *key = getenv("ROUTE4ME_API_KEY");
    if (!key || !*key || strlen(key) >= 100) {
        fputs("Set ROUTE4ME_API_KEY to a nonempty key shorter than 100 bytes.\n", stderr);
        return EXIT_FAILURE;
    }
    char *body = NULL;
    if ((create || update) && deserialize(argv[argc - 1], &body) != 0) {
        fputs("Could not read the customer JSON file.\n", stderr);
        return EXIT_FAILURE;
    }
    init(key, 0);
    int status;
    if (create)
        status = create_customer_v5(body);
    else if (get)
        status = get_customer_v5(argv[2]);
    else if (update)
        status = update_customer_v5(argv[2], body);
    else
        status = delete_customer_v5(argv[2]);
    free(body);
    if (status) {
        fprintf(stderr, "Customer request failed (SDK error %d).\n", status);
    } else if (remove) {
        puts("Customer deleted.");
    } else {
        json_object *id = NULL;
        if (json_object_object_get_ex(getJSONResponse(), "customer_id", &id) &&
            json_object_is_type(id, json_type_string))
            printf("Customer ID: %s\n", json_object_get_string(id));
    }
    cleanUp();
    return status ? EXIT_FAILURE : EXIT_SUCCESS;
}
