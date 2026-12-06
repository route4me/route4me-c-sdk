#include <route4me.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int positive_id(json_object *id)
{
    return json_object_is_type(id, json_type_int) && json_object_get_int64(id) > 0 &&
           json_object_get_uint64(id) <= INT64_MAX;
}

static int valid_payload(json_object *payload, int update, int remove)
{
    json_object *field = NULL;
    if (!json_object_is_type(payload, json_type_object))
        return 0;
    if (update)
        return json_object_object_get_ex(payload, "order_id", &field) && positive_id(field);
    if (remove) {
        if (!json_object_object_get_ex(payload, "order_ids", &field) ||
            !json_object_is_type(field, json_type_array) || !json_object_array_length(field))
            return 0;
        for (size_t i = 0; i < json_object_array_length(field); ++i)
            if (!positive_id(json_object_array_get_idx(field, i)))
                return 0;
    }
    return 1;
}

int main(int argc, char **argv)
{
    int create = argc == 3 && !strcmp(argv[1], "create");
    int update = argc == 3 && !strcmp(argv[1], "update");
    int remove = argc == 3 && !strcmp(argv[1], "delete");
    if (!create && !update && !remove) {
        fputs("Usage: OrderWritesV4 create|update|delete PAYLOAD_FILE\n", stderr);
        return EXIT_FAILURE;
    }
    char *key = getenv("ROUTE4ME_API_KEY");
    if (!key || !*key || strlen(key) >= 100) {
        fputs("Set ROUTE4ME_API_KEY to a nonempty key shorter than 100 bytes.\n", stderr);
        return EXIT_FAILURE;
    }
    json_object *payload = json_object_from_file(argv[2]);
    if (!valid_payload(payload, update, remove)) {
        fputs("Supply an order object for creation, an object with a positive order_id for update, "
              "or an object with a nonempty array of positive order_ids for deletion.\n", stderr);
        json_object_put(payload);
        return EXIT_FAILURE;
    }
    init(key, 0);
    int result;
    if (create)
        result = add_order(payload);
    else if (update)
        result = update_order(payload, 0);
    else
        result = remove_order(payload, 0);
    json_object_put(payload);

    json_object *reply = getJSONResponse(), *field = NULL;
    if (result) {
        fprintf(stderr, "Order request failed (SDK error %d).\n", result);
    } else if (json_object_object_get_ex(reply, "errors", &field) && field) {
        fputs("The service returned order errors.\n", stderr);
        result = ERR_API;
    } else if (remove && json_object_object_get_ex(reply, "status", &field) &&
               json_object_is_type(field, json_type_boolean) && json_object_get_boolean(field)) {
        puts("Order deletion acknowledged.");
    } else if (!remove && json_object_object_get_ex(reply, "order_id", &field) && positive_id(field)) {
        puts(json_object_get_string(field));
    } else {
        fputs("The service did not confirm the requested order change.\n", stderr);
        result = ERR_API;
    }
    cleanUp();
    return result ? EXIT_FAILURE : EXIT_SUCCESS;
}
