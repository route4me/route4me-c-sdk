#include <route4me.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int parse_int(const char *text, int *out)
{
    errno = 0;
    char *end;
    long n = strtol(text, &end, 10);
    if (!*text || end == text || *end || errno == ERANGE || n < INT_MIN || n > INT_MAX)
        return 0;
    *out = (int)n;
    return 1;
}

int main(int argc, char **argv)
{
    char *key = getenv("ROUTE4ME_API_KEY");
    if (!key || !*key || strlen(key) >= 100) {
        fputs("Set ROUTE4ME_API_KEY to a key shorter than 100 bytes.\n", stderr);
        return EXIT_FAILURE;
    }

    int result = ERR_PARAM;
    init(key, 0);
    if ((argc == 8 || argc == 9) && !strcmp(argv[1], "calendar")) {
        struct ScheduleCalendarQuery q = {
            .date_from_string = argv[2], .date_to_string = argv[3],
            .member_id = argc == 9 ? argv[8] : NULL
        };
        if (parse_int(argv[4], &q.timezone_offset_minutes) &&
            parse_int(argv[5], &q.orders) && parse_int(argv[6], &q.ab) &&
            parse_int(argv[7], &q.routes_count))
            result = get_schedule_calendar(&q);
    } else if (argc == 2 && !strcmp(argv[1], "list"))
        result = get_route_schedules();
    else if (argc == 2 && !strcmp(argv[1], "schedules"))
        result = list_schedules();
    else if ((argc == 2 || argc == 4) && !strcmp(argv[1], "page")) {
        if (argc == 2)
            result = list_schedules_page(NULL, NULL);
        else {
            int page, size;
            if (parse_int(argv[2], &page) && parse_int(argv[3], &size) && page > 0 && size > 0) {
                uint32_t number = (uint32_t)page, per_page = (uint32_t)size;
                result = list_schedules_page(&number, &per_page);
            }
        }
    } else if (argc == 3 && !strcmp(argv[1], "schedule"))
        result = get_schedule(argv[2]);
    else if (argc == 3 && !strcmp(argv[1], "route"))
        result = get_route_schedule(argv[2]);
    else if (argc == 5 && !strcmp(argv[1], "preview"))
        result = get_route_schedule_preview(argv[2], argv[3], argv[4]);
    else if (argc == 3 && !strcmp(argv[1], "is-copy"))
        result = is_scheduled_route_copy(argv[2]);
    else if (argc == 3 && !strcmp(argv[1], "copies"))
        result = get_scheduled_route_copies(argv[2]);
    else if (argc == 3 && !strcmp(argv[1], "copies-bearer"))
        result = get_scheduled_route_copies_bearer_v5(argv[2]);
    else if (argc == 4 && !strcmp(argv[1], "update-schedule"))
        result = update_schedule(argv[2], argv[3]);
    else if (argc == 4 && !strcmp(argv[1], "update-route"))
        result = update_route_schedule(argv[2], argv[3]);
    else if (argc == 3 && !strcmp(argv[1], "delete-route"))
        result = delete_route_schedule(argv[2]);
    else if (argc == 3 && !strcmp(argv[1], "delete-items"))
        result = delete_route_schedule_items(argv[2]);
    else if (argc == 3 && !strcmp(argv[1], "create-schedule"))
        result = create_schedule(argv[2]);
    else if (argc == 3 && !strcmp(argv[1], "create-route-schedule"))
        result = create_route_schedule(argv[2]);
    else if (argc == 3 && !strcmp(argv[1], "create-master-route"))
        result = create_master_route(argv[2]);
    else if (argc == 4 && !strcmp(argv[1], "replace-route-schedule"))
        result = replace_route_schedule(argv[2], argv[3]);
    else if (argc == 4 && !strcmp(argv[1], "replace-route-schedule-bearer"))
        result = replace_route_schedule_bearer_v5(argv[2], argv[3]);
    else if (argc == 4 && !strcmp(argv[1], "delete-schedule")) {
        int with_routes;
        if (parse_int(argv[3], &with_routes))
            result = delete_schedule(argv[2], with_routes);
    }

    if (result == ERR_PARAM)
        fputs("Usage: RouteSchedules calendar FROM_DATE TO_DATE TZ_MINUTES ORDERS CONTACTS ROUTES_COUNT [MEMBER_ID]\n"
              "       RouteSchedules list\n"
              "       RouteSchedules schedules | page [PAGE PER_PAGE] | schedule UID | route ROUTE_ID\n"
              "       RouteSchedules preview ROUTE_ID START_DATE END_DATE | is-copy ROUTE_ID | copies JSON\n"
              "       RouteSchedules copies-bearer JSON\n"
              "       RouteSchedules update-schedule SCHEDULE_UID SCHEDULE_JSON\n"
              "       RouteSchedules update-route ROUTE_ID ROUTE_SCHEDULE_JSON\n"
              "       RouteSchedules delete-route ROUTE_ID\n"
              "       RouteSchedules delete-items ROUTE_ID\n"
              "       RouteSchedules create-schedule JSON | create-route-schedule JSON | create-master-route JSON\n"
              "       RouteSchedules replace-route-schedule ROUTE_ID JSON | delete-schedule SCHEDULE_UID WITH_ROUTES\n"
              "       RouteSchedules replace-route-schedule-bearer ROUTE_ID JSON\n"
              "For copies, the PHP request uses schedule_uid and the .NET bearer request uses schedule_id.\n"
              "WITH_ROUTES takes 0 to keep associated routes or 1 to delete them.\n"
              "Dates use YYYY-MM-DD. ORDERS, CONTACTS and ROUTES_COUNT each take 0 or 1.\n", stderr);
    else if (result)
        fprintf(stderr, "Schedule request failed (SDK error %d).\n", result);
    else if (getRawResponse())
        puts(getRawResponse());
    cleanUp();
    return result == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
