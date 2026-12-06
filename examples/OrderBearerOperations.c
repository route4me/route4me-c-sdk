#include <route4me.h>
#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void usage(void)
{
    fputs("Usage: OrderBearerOperations archived [QUERY.json]\n"
          "       OrderBearerOperations history [ORDER_ID [TRACKING_NUMBER]]\n"
          "       OrderBearerOperations tracking-history TRACKING_NUMBER\n"
          "       OrderBearerOperations delete-field FIELD_UUID\n"
          "       OrderBearerOperations groups FILTERS.json\n", stderr);
}

static int read_order_id(const char *value, int64_t *id)
{
    char *end;
    errno = 0;
    intmax_t n = strtoimax(value, &end, 10);
    if (end == value || *end || errno == ERANGE || n <= 0 || n > INT64_MAX)
        return 0;
    *id = (int64_t)n;
    return 1;
}

int main(int argc, char **argv)
{
    if (argc < 2) {
        usage();
        return EXIT_FAILURE;
    }
    char *key = getenv("ROUTE4ME_API_KEY");
    if (!key || !*key || strlen(key) >= 100) {
        fputs("Set ROUTE4ME_API_KEY to a nonempty key shorter than 100 bytes.\n", stderr);
        return EXIT_FAILURE;
    }
    int archive = !strcmp(argv[1], "archived") && (argc == 2 || argc == 3);
    int groups = !strcmp(argv[1], "groups") && argc == 3;
    char *body = NULL;
    if ((groups || (archive && argc == 3)) && deserialize(argv[2], &body)) {
        fputs("Unable to read the request file.\n", stderr);
        return EXIT_FAILURE;
    }
    init(key, 0);
    size_t size = 0;
    int result = ERR_PARAM;
    if (archive)
        result = list_archived_orders_bearer_v5(body);
    else if (groups)
        result = get_grouped_order_items_bearer_v5(body, &size);
    else if (!strcmp(argv[1], "history") && argc >= 2 && argc <= 4) {
        int64_t id;
        if (argc == 2 || read_order_id(argv[2], &id))
            result = get_order_history_bearer_v5(argc == 2 ? NULL : &id, argc == 4 ? argv[3] : NULL);
    } else if (!strcmp(argv[1], "tracking-history") && argc == 3)
        result = get_order_history_bearer_v5(NULL, argv[2]);
    else if (!strcmp(argv[1], "delete-field") && argc == 3)
        result = remove_orders_platform_custom_field_bearer_v5(argv[2]);

    if (result == ERR_PARAM)
        usage();
    else if (result)
        fprintf(stderr, "Order request failed (SDK error %d).\n", result);
    else if (groups && getJSONResponse())
        puts(json_object_to_json_string_ext(getJSONResponse(), JSON_C_TO_STRING_PLAIN));
    else if (groups && getRawResponse())
        fwrite(getRawResponse(), 1, size, stdout);
    else if (getRawResponse())
        puts(getRawResponse());
    free(body);
    cleanUp();
    return result ? EXIT_FAILURE : EXIT_SUCCESS;
}
