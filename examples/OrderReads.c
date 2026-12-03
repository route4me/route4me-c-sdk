#include <route4me.h>
#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int read_page(const char *text, uint32_t *value)
{
    if (*text < '0' || *text > '9')
        return 0;
    char *end;
    errno = 0;
    uintmax_t number = strtoumax(text, &end, 10);
    if (*end || errno == ERANGE || number > UINT32_MAX)
        return 0;
    *value = (uint32_t)number;
    return 1;
}

static int read_int64(const char *text, int64_t *value)
{
    char *end;
    errno = 0;
    intmax_t n = strtoimax(text, &end, 10);
    if (end == text || *end || errno == ERANGE || n < INT64_MIN || n > INT64_MAX)
        return 0;
    *value = (int64_t)n;
    return 1;
}

int main(int argc, char **argv)
{
    char *key = getenv("ROUTE4ME_API_KEY");
    if (!key || !*key || strlen(key) >= 100) {
        fputs("Set ROUTE4ME_API_KEY to a nonempty key shorter than 100 bytes.\n", stderr);
        return EXIT_FAILURE;
    }
    int result = ERR_PARAM;
    init(key, 0);
    if (argc >= 3 && argc <= 5 && !strcmp(argv[1], "filter")) {
        uint32_t limit, offset;
        if ((argc < 4 || read_page(argv[3], &limit)) && (argc < 5 || read_page(argv[4], &offset)))
            result = filter_orders(argv[2], argc > 3 ? &limit : NULL, argc > 4 ? &offset : NULL);
    } else if (argc == 2 && !strcmp(argv[1], "changes")) {
        result = get_orders_updates(NULL);
    } else if (argc == 3 && !strcmp(argv[1], "changes")) {
        int64_t timestamp;
        if (read_int64(argv[2], &timestamp))
            result = get_orders_updates(&timestamp);
    } else if ((argc == 2 || argc == 3) && !strcmp(argv[1], "archived")) {
        result = list_archived_orders_v5(argc == 3 ? argv[2] : NULL);
    } else if (argc == 3 && !strcmp(argv[1], "search")) {
        result = search_orders_v5(argv[2]);
    } else if (argc == 3 && !strcmp(argv[1], "groups")) {
        result = get_grouped_orders_v5(argv[2]);
    } else if (argc == 2 && !strcmp(argv[1], "history")) {
        result = get_order_history_v5(NULL, NULL);
    } else if ((argc == 3 || argc == 4) && !strcmp(argv[1], "history")) {
        int64_t id;
        if (read_int64(argv[2], &id))
            result = get_order_history_v5(&id, argc == 4 ? argv[3] : NULL);
    } else if (argc == 3 && !strcmp(argv[1], "tracking-history")) {
        result = get_order_history_v5(NULL, argv[2]);
    }
    if (result == ERR_PARAM)
        fputs("Usage: OrderReads filter JSON [LIMIT [OFFSET]] | changes [UNIX_SECONDS]\n"
              "       OrderReads archived [JSON] | search JSON | groups JSON\n"
              "       OrderReads history [ORDER_ID [TRACKING_NUMBER]] | tracking-history TRACKING_NUMBER\n", stderr);
    else if (result)
        fprintf(stderr, "Order request failed (SDK error %d).\n", result);
    else if (getRawResponse())
        puts(getRawResponse());
    cleanUp();
    return result ? EXIT_FAILURE : EXIT_SUCCESS;
}
