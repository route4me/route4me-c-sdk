#include <route4me.h>
#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int add_to_route(const char *route, char **ids, int count)
{
    json_object *body = json_object_new_object(), *addresses = json_object_new_array();
    int result = ERR_CURL;
    if (!body || !addresses || json_object_object_add(body, "addresses", addresses) != 0) {
        json_object_put(addresses);
        goto done;
    }
    for (int i = 0; i < count; ++i) {
        if (!ids[i][0] || ids[i][strspn(ids[i], "0123456789")]) {
            result = ERR_PARAM;
            goto done;
        }
        char *end;
        errno = 0;
        intmax_t id = strtoimax(ids[i], &end, 10);
        if (errno == ERANGE || *end || id <= 0 || id > INT64_MAX) {
            result = ERR_PARAM;
            goto done;
        }
        json_object *address = json_object_new_object(), *number = json_object_new_int64((int64_t)id);
        if (!address || !number || json_object_object_add(address, "order_id", number) != 0) {
            json_object_put(number);
            json_object_put(address);
            goto done;
        }
        if (json_object_array_add(addresses, address) != 0) {
            json_object_put(address);
            goto done;
        }
    }
    result = add_order_to_route(route, body, 0);
    if (result == 0) {
        json_object *id = NULL;
        if (!json_object_is_type(getJSONResponse(), json_type_object) ||
            !json_object_object_get_ex(getJSONResponse(), "route_id", &id) ||
            !json_object_is_type(id, json_type_string) || !json_object_get_string_len(id))
            result = ERR_JSON;
        else
            puts(getRawResponse());
    }
done:
    json_object_put(body);
    return result;
}

int main(int argc, char **argv)
{
    int create = argc == 3 && !strcmp(argv[1], "create");
    int remove = argc == 3 && !strcmp(argv[1], "delete");
    int update = argc == 3 && !strcmp(argv[1], "update");
    int filter = argc == 3 && !strcmp(argv[1], "update-by-filter");
    int add = argc >= 4 && !strcmp(argv[1], "add-to-route") && *argv[2];
    if (!create && !remove && !update && !filter && !add) {
        fputs("Usage: OrderBatch create|delete|update|update-by-filter PAYLOAD_FILE\n"
              "       OrderBatch add-to-route ROUTE_ID ORDER_ID [ORDER_ID ...]\n", stderr);
        return EXIT_FAILURE;
    }
    char *key = getenv("ROUTE4ME_API_KEY");
    if (!key || !*key || strlen(key) >= 100) {
        fputs("Set ROUTE4ME_API_KEY to a nonempty key shorter than 100 bytes.\n", stderr);
        return EXIT_FAILURE;
    }
    char *payload = NULL;
    if (add) {
        init(key, 0);
        int result = add_to_route(argv[2], argv + 3, argc - 3);
        if (result)
            fprintf(stderr, "Adding orders failed (SDK error %d).\n", result);
        cleanUp();
        return result ? EXIT_FAILURE : EXIT_SUCCESS;
    }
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
