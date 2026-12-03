#include <route4me.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int positive_int(const char *value, int *number)
{
    char *end;
    errno = 0;
    long n = strtol(value, &end, 10);
    if (!*value || *end || errno == ERANGE || n < 1 || n > INT_MAX)
        return 0;
    *number = (int)n;
    return 1;
}

static int read_filters(struct VendorQuery *q, int argc, char **argv, int *integrated)
{
    if (argc % 2)
        return 0;
    for (int i = 0; i < argc; i += 2) {
        const char *flag = argv[i], *value = argv[i + 1];
        if (!*value) return 0;
        if (!strcmp(flag, "--id")) q->vendor_id = value;
        else if (!strcmp(flag, "--compare")) q->vendor_ids = value;
        else if (!strcmp(flag, "--search")) q->search = value;
        else if (!strcmp(flag, "--feature")) q->feature = value;
        else if (!strcmp(flag, "--size")) q->size = value;
        else if (!strcmp(flag, "--country")) q->country = value;
        else if (!strcmp(flag, "--page")) {
            if (!positive_int(value, &q->page)) return 0;
        } else if (!strcmp(flag, "--per-page")) {
            if (!positive_int(value, &q->per_page)) return 0;
        } else if (!strcmp(flag, "--integrated")) {
            if (strcmp(value, "0") && strcmp(value, "1")) return 0;
            *integrated = value[0] - '0';
            q->is_integrated = integrated;
        } else return 0;
    }
    return 1;
}

int main(int argc, char **argv)
{
    struct VendorQuery q = {0};
    int integrated = 0;
    int catalog = argc >= 2 && !strcmp(argv[1], "catalog");
    int oa = argc == 2 && !strcmp(argv[1], "oa");
    int connections = argc == 2 && !strcmp(argv[1], "connections");
    if (!(catalog || oa || connections) ||
        (catalog && !read_filters(&q, argc - 2, argv + 2, &integrated))) {
        fputs("TelematicsVendors catalog [--id ID | --compare ID,ID] [--search KEYWORD]\n"
              "  [--feature SLUG] [--size SIZE] [--country CODE] [--integrated 0|1]\n"
              "  [--page N] [--per-page N]\n"
              "TelematicsVendors oa\n"
              "TelematicsVendors connections\n", stderr);
        return EXIT_FAILURE;
    }
    char *key = getenv("ROUTE4ME_API_KEY");
    if (!key || !*key || strlen(key) >= 100) {
        fputs("Set ROUTE4ME_API_KEY to a nonempty key shorter than 100 bytes.\n", stderr);
        return EXIT_FAILURE;
    }
    const char *token = connections ? getenv("ROUTE4ME_API_TOKEN") : NULL;
    if (connections && (!token || !*token)) {
        fputs("Set ROUTE4ME_API_TOKEN to list telematics connections.\n", stderr);
        return EXIT_FAILURE;
    }
    init(key, 0);
    int status = catalog ? get_telematics_vendors(&q) :
                 oa ? get_oa_vendors() : get_telematics_connections(token);
    if (status != 0) {
        fprintf(stderr, "Request failed (SDK error %d).\n", status);
    } else if (connections) {
        json_object *list = getJSONResponse();
        if (json_object_is_type(list, json_type_array))
            printf("Connections: %zu\n", json_object_array_length(list));
        else
            puts("Connections response received.");
    } else if (getRawResponse()) {
        puts(getRawResponse());
    }
    cleanUp();
    return status == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
