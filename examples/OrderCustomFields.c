#include <route4me.h>
#include <errno.h>
#include <inttypes.h>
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

    init(key, 0);
    int result = ERR_PARAM;
    if (argc == 2 && !strcmp(argv[1], "list"))
        result = list_order_custom_user_fields();
    else if (argc == 3 && !strcmp(argv[1], "create"))
        result = create_order_custom_user_field(argv[2]);
    else if (argc == 3 && !strcmp(argv[1], "update"))
        result = update_order_custom_user_field(argv[2]);
    else if (argc == 3 && !strcmp(argv[1], "delete")) {
        char *end;
        errno = 0;
        intmax_t id = strtoimax(argv[2], &end, 10);
        if (end != argv[2] && !*end && errno != ERANGE && id > 0 && id <= INT64_MAX)
            result = remove_order_custom_user_field((int64_t)id);
    } else if (argc == 2 && !strcmp(argv[1], "platform-list"))
        result = list_orders_platform_custom_fields();
    else if (argc == 3 && !strcmp(argv[1], "platform-create"))
        result = create_orders_platform_custom_field(argv[2]);
    else if (argc == 4 && !strcmp(argv[1], "platform-update"))
        result = update_orders_platform_custom_field(argv[2], argv[3]);
    else if (argc == 3 && !strcmp(argv[1], "platform-delete"))
        result = remove_orders_platform_custom_field(argv[2]);
    else if (argc == 2 && !strcmp(argv[1], "catalog"))
        result = list_order_custom_fields_catalog();

    if (result == ERR_PARAM)
        fputs("Usage: OrderCustomFields list | create JSON | update JSON | delete FIELD_ID\n"
              "       OrderCustomFields platform-list | platform-create JSON | platform-update FIELD_UUID JSON\n"
              "       OrderCustomFields platform-delete FIELD_UUID | catalog\n", stderr);
    else if (result)
        fprintf(stderr, "Order custom field request failed (SDK error %d).\n", result);
    else if (getRawResponse())
        puts(getRawResponse());
    cleanUp();
    return result ? EXIT_FAILURE : EXIT_SUCCESS;
}
