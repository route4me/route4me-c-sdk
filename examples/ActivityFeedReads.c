#include <route4me.h>
#include <errno.h>
#include <inttypes.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int number(const char *text, intmax_t max, intmax_t *out)
{
    if (!*text || strspn(text, "0123456789") != strlen(text))
        return 0;
    errno = 0;
    char *end;
    intmax_t value = strtoimax(text, &end, 10);
    if (errno == ERANGE || *end || value > max)
        return 0;
    *out = value;
    return 1;
}

static int hidden_flag(const char *text)
{
    if (!strcmp(text, "true"))
        return 1;
    if (!strcmp(text, "false"))
        return 0;
    return -1;
}

static int visibility_list(int argc, char **argv)
{
    int64_t times[2];
    const int64_t *bounds[2] = {NULL, NULL};
    for (int i = 3; i < argc; ++i) {
        if (!strcmp(argv[i], "-"))
            continue;
        const char *digits = argv[i] + (argv[i][0] == '-');
        if (!*digits || digits[strspn(digits, "0123456789")])
            return ERR_PARAM;
        errno = 0;
        char *end;
        intmax_t value = strtoimax(argv[i], &end, 10);
        if (errno == ERANGE || *end || value < INT64_MIN || value > INT64_MAX)
            return ERR_PARAM;
        times[i - 3] = (int64_t)value;
        bounds[i - 3] = &times[i - 3];
    }
    return get_oa_activity_feed_by_visibility(hidden_flag(argv[2]), bounds[0], bounds[1]);
}

int main(int argc, char **argv)
{
    char *api_key = getenv("ROUTE4ME_API_KEY");
    if (!api_key || !*api_key || strlen(api_key) >= 100) {
        fputs("Set ROUTE4ME_API_KEY to a key shorter than 100 bytes.\n", stderr);
        return EXIT_FAILURE;
    }

    int result = ERR_PARAM;
    intmax_t first, second;
    init(api_key, 0);
    int account = argc >= 2 && strcmp(argv[1], "account-v5") == 0;
    int set_hidden = argc >= 2 && !strcmp(argv[1], "oa-set-event-hidden");
    int list_by_visibility = argc >= 2 && !strcmp(argv[1], "oa-list-by-visibility");
    if (account && argc == 2)
        result = get_account_activities_v5(0, 40);
    else if (account && argc == 4 && number(argv[2], INT64_MAX, &first) && number(argv[3], INT64_MAX, &second))
        result = get_account_activities_v5((int64_t)first, (int64_t)second);
    else if (argc == 4 && strcmp(argv[1], "list") == 0 &&
        number(argv[2], INT_MAX, &first) && number(argv[3], INT_MAX, &second))
        result = get_activity_feed((int)first, (int)second);
    else if (argc == 5 && strcmp(argv[1], "type") == 0 &&
             number(argv[3], INT_MAX, &first) && number(argv[4], INT_MAX, &second))
        result = get_activity_feed_by_type(argv[2], (int)first, (int)second);
    else if (argc == 6 && strcmp(argv[1], "route") == 0 &&
             number(argv[4], INT_MAX, &first) && number(argv[5], INT_MAX, &second))
        result = get_activity_feed_by_route(argv[2], argv[3], (int)first, (int)second);
    else if (argc == 4 && strcmp(argv[1], "oa-range") == 0 &&
             number(argv[2], INT64_MAX, &first) && number(argv[3], INT64_MAX, &second))
        result = get_oa_activity_feed((int64_t)first, (int64_t)second);
    else if (argc == 3 && strcmp(argv[1], "oa-event") == 0)
        result = get_oa_activity_feed_event(argv[2]);
    else if (set_hidden && argc == 4)
        result = set_oa_activity_feed_event_hidden(argv[2], hidden_flag(argv[3]));
    else if (list_by_visibility && argc >= 3 && argc <= 5)
        result = visibility_list(argc, argv);

    if (result == ERR_PARAM)
        fputs("Usage: ActivityFeedReads list LIMIT OFFSET\n"
              "       ActivityFeedReads account-v5 [OFFSET LIMIT]\n"
              "       ActivityFeedReads type ACTIVITY_TYPE LIMIT OFFSET\n"
              "       ActivityFeedReads route ROUTE_ID ACTIVITY_TYPE LIMIT OFFSET\n"
              "       ActivityFeedReads oa-range FROM_UNIX_SECONDS THROUGH_UNIX_SECONDS\n"
              "       ActivityFeedReads oa-event EVENT_ID\n"
              "       ActivityFeedReads oa-set-event-hidden EVENT_ID true|false\n"
              "       ActivityFeedReads oa-list-by-visibility true|false [FROM_UNIX_SECONDS|- [THROUGH_UNIX_SECONDS|-]]\n", stderr);
    else if (result != 0)
        fprintf(stderr, "Activity feed request failed (SDK error %d).\n", result);
    else if (set_hidden)
        puts("Event visibility request accepted.");
    else if (list_by_visibility) {
        json_object *rows = NULL;
        if (json_object_is_type(getJSONResponse(), json_type_object))
            json_object_object_get_ex(getJSONResponse(), "data", &rows);
        if (json_object_is_type(rows, json_type_array)) {
            size_t count = json_object_array_length(rows);
            printf("%zu event%s returned.\n", count, count == 1 ? "" : "s");
        } else
            puts("Activity feed received.");
    } else if (account) {
        json_object *rows = NULL;
        json_object_object_get_ex(getJSONResponse(), "results", &rows);
        size_t count = rows ? json_object_array_length(rows) : 0;
        printf("%zu account activit%s returned.\n", count, count == 1 ? "y" : "ies");
    } else if (getRawResponse())
        puts(getRawResponse());
    cleanUp();
    return result == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
