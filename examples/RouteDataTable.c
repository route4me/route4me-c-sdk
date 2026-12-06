#include <route4me.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
    if (argc < 3 || (strcmp(argv[1], "default") && strcmp(argv[1], "fallback"))) {
        fputs("Usage: RouteDataTable default|fallback config|page|filter [JSON]\n"
              "       RouteDataTable fallback filter-with-query-key FILTER_JSON\n", stderr);
        return EXIT_FAILURE;
    }
    char *key = getenv("ROUTE4ME_API_KEY");
    if (!key || !*key || strlen(key) >= 100) {
        fputs("Set ROUTE4ME_API_KEY to a nonempty key shorter than 100 bytes.\n", stderr);
        return EXIT_FAILURE;
    }
    enum RouteDataTableSource source = !strcmp(argv[1], "default") ?
        ROUTE_DATA_TABLE_DEFAULT : ROUTE_DATA_TABLE_FALLBACK;
    int result = ERR_PARAM;
    init(key, 0);
    if (argc == 3 && !strcmp(argv[2], "config"))
        result = get_route_data_table_config(source);
    else if (!strcmp(argv[2], "page") && argc == 3)
        result = get_route_data_table_page(source, NULL);
    else if (!strcmp(argv[2], "page") && argc == 4) {
        json_object *query = json_tokener_parse(argv[3]);
        if (json_object_is_type(query, json_type_object))
            result = get_route_data_table_page(source, query);
        json_object_put(query);
    } else if (argc == 4 && !strcmp(argv[2], "filter"))
        result = get_route_data_table(source, argv[3]);
    else if (source == ROUTE_DATA_TABLE_FALLBACK && argc == 4 && !strcmp(argv[2], "filter-with-query-key"))
        result = get_fallback_route_data_table_query_key_v5(argv[3]);

    if (result == ERR_PARAM)
        fputs("Use config, page, page QUERY_JSON, filter FILTER_JSON, or fallback filter-with-query-key FILTER_JSON.\n"
              "Page example: {\"page\":1,\"per_page\":20}\n"
              "Filter example: {\"filters\":{\"created_date\":[\"2024-07-23\",\"2024-07-24\"]}}\n", stderr);
    else if (result)
        fprintf(stderr, "Route data table request failed (SDK error %d).\n", result);
    else if (getRawResponse())
        puts(getRawResponse());
    cleanUp();
    return result ? EXIT_FAILURE : EXIT_SUCCESS;
}
