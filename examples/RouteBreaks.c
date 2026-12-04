#include <route4me.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int read_int(const char *text, int *number)
{
    char *end;
    errno = 0;
    long value = strtol(text, &end, 10);
    if (errno || end == text || *end || value < INT_MIN || value > INT_MAX)
        return 0;
    *number = (int)value;
    return 1;
}

int main(int argc, char **argv)
{
    enum RouteBreakAuth auth = ROUTE_BREAK_BEARER;
    if (argc > 1 && !strcmp(argv[1], "--query-key")) {
        auth = ROUTE_BREAK_QUERY_KEY;
        --argc;
        ++argv;
    }
    int from_file = argc == 3 && !strcmp(argv[1], "json");
    enum RouteBreakRule rule = ROUTE_BREAK_AFTER_LOCATIONS;
    int duration = 0, amount = 0, replace = 0;
    if (!from_file) {
        if (argc != 6 || !read_int(argv[3], &duration) || !read_int(argv[4], &amount) ||
            (strcmp(argv[5], "keep") && strcmp(argv[5], "replace")))
            goto usage;
        replace = !strcmp(argv[5], "replace");
        if (!strcmp(argv[1], "elapsed"))
            rule = ROUTE_BREAK_AFTER_ELAPSED_TIME;
        else if (!strcmp(argv[1], "service"))
            rule = ROUTE_BREAK_AFTER_SERVICE_TIME;
        else if (!strcmp(argv[1], "travel"))
            rule = ROUTE_BREAK_AFTER_TRAVEL_TIME;
        else if (strcmp(argv[1], "locations"))
            goto usage;
    }
    char *key = getenv("ROUTE4ME_API_KEY");
    if (!key || !*key || strlen(key) >= 100) {
        fputs("Set ROUTE4ME_API_KEY to a nonempty key shorter than 100 bytes.\n", stderr);
        return EXIT_FAILURE;
    }
    char *body = NULL;
    if (from_file && deserialize(argv[2], &body)) {
        fputs("Could not read the route breaks JSON file.\n", stderr);
        return EXIT_FAILURE;
    }
    init(key, 0);
    const char *route_ids[] = {argv[2]};
    int result = from_file ? create_route_breaks_v5(auth, body) :
                             insert_route_break_v5(auth, rule, duration, amount, replace, route_ids, 1);
    free(body);
    if (result) {
        fprintf(stderr, "Route break request failed (SDK error %d).\n", result);
    } else {
        json_object *status = NULL;
        if (json_object_object_get_ex(getJSONResponse(), "status", &status) && !json_object_get_boolean(status)) {
            fputs("The service declined the route break request.\n", stderr);
            result = 1;
        } else {
            puts("Route break response received.");
        }
    }
    cleanUp();
    return result ? EXIT_FAILURE : EXIT_SUCCESS;

usage:
    fputs("Usage: RouteBreaks [--query-key] json REQUEST.json\n"
          "       RouteBreaks [--query-key] elapsed|locations|service|travel ROUTE_ID DURATION AMOUNT keep|replace\n", stderr);
    return EXIT_FAILURE;
}
