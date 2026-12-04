#include <route4me.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int read_integer(const char *text, int *out)
{
    char *end;
    errno = 0;
    long value = strtol(text, &end, 10);
    if (end == text || *end || errno == ERANGE || value < INT_MIN || value > INT_MAX)
        return 0;
    *out = (int)value;
    return 1;
}

static int list_facilities(int count, char **args)
{
    if (count % 2)
        return ERR_PARAM;
    struct FacilityListQuery query = {0};
    struct {
        const char *name;
        int value;
        const int **field;
    } numbers[] = {
        {"--page", 0, &query.page},
        {"--per-page", 0, &query.per_page},
        {"--status", 0, &query.status},
        {"--type-id", 0, &query.facility_type_id}
    };
    for (int i = 0; i < count; i += 2) {
        if (!strcmp(args[i], "--search")) {
            query.search_query = args[i + 1];
            continue;
        }
        size_t j = 0;
        size_t number_count = sizeof(numbers) / sizeof(numbers[0]);
        while (j < number_count && strcmp(args[i], numbers[j].name))
            ++j;
        if (j == number_count || !read_integer(args[i + 1], &numbers[j].value))
            return ERR_PARAM;
        *numbers[j].field = &numbers[j].value;
    }
    return list_facilities_v5(&query);
}

int main(int argc, char **argv)
{
    char *key = getenv("ROUTE4ME_API_KEY");
    if (!key || !*key || strlen(key) >= 100) {
        fputs("Set ROUTE4ME_API_KEY to a nonempty key shorter than 100 bytes.\n", stderr);
        return EXIT_FAILURE;
    }
    char *body = NULL;
    int update = argc == 4 && !strcmp(argv[1], "update");
    if (update && deserialize(argv[3], &body) != 0) {
        fputs("Could not read the facility JSON file.\n", stderr);
        return EXIT_FAILURE;
    }

    init(key, 0);
    int result = ERR_PARAM;
    int type_id;
    if (argc >= 2 && !strcmp(argv[1], "list"))
        result = list_facilities(argc - 2, argv + 2);
    else if (argc == 3 && !strcmp(argv[1], "get"))
        result = get_facility_v5(argv[2]);
    else if (update)
        result = update_facility_v5(argv[2], body);
    else if (argc == 3 && !strcmp(argv[1], "delete"))
        result = delete_facility_v5(argv[2]);
    else if (argc == 2 && !strcmp(argv[1], "types"))
        result = list_facility_types_v5();
    else if (argc == 3 && !strcmp(argv[1], "type") && read_integer(argv[2], &type_id) && type_id > 0)
        result = get_facility_type_v5(type_id);

    if (result == ERR_PARAM)
        fputs("Usage: FacilityResources list [--page N] [--per-page N] [--status N] [--type-id N] [--search TEXT]\n"
              "       FacilityResources get FACILITY_ID | update FACILITY_ID JSON_FILE | delete FACILITY_ID\n"
              "       FacilityResources types | type TYPE_ID\n", stderr);
    else if (result)
        fprintf(stderr, "Facility request failed (SDK error %d).\n", result);
    else if (getRawResponse())
        puts(getRawResponse());
    cleanUp();
    free(body);
    return result ? EXIT_FAILURE : EXIT_SUCCESS;
}
