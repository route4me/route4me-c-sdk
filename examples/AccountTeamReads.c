#include <route4me.h>
#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
    int profile = argc == 2 && !strcmp(argv[1], "profile");
    int users = argc == 2 && !strcmp(argv[1], "users");
    int user = argc == 3 && !strcmp(argv[1], "user");
    int users_v4 = argc == 2 && !strcmp(argv[1], "users-v4");
    int user_v4 = argc == 3 && !strcmp(argv[1], "user-v4");
    if (!profile && !users && !user && !users_v4 && !user_v4) {
        fputs("Usage: AccountTeamReads profile | users | user MEMBER_ID | users-v4 | user-v4 MEMBER_ID\n", stderr);
        return EXIT_FAILURE;
    }
    int64_t member_id = 0;
    if (user || user_v4) {
        char *end;
        errno = 0;
        intmax_t parsed = strtoimax(argv[2], &end, 10);
        if (errno || *end || parsed <= 0 || parsed > INT64_MAX) {
            fputs("Supply a positive member ID.\n", stderr);
            return EXIT_FAILURE;
        }
        member_id = (int64_t)parsed;
    }
    char *key = getenv("ROUTE4ME_API_KEY");
    if (!key || !*key || strlen(key) >= 100 || strpbrk(key, "\r\n")) {
        fputs("Set ROUTE4ME_API_KEY to a nonempty single-line key shorter than 100 bytes.\n", stderr);
        return EXIT_FAILURE;
    }
    init(key, 0);
    int status;
    if (profile)
        status = get_account_profile();
    else if (users)
        status = list_team_users();
    else if (users_v4)
        status = list_users_v4();
    else if (user_v4)
        status = get_user_v4(member_id);
    else
        status = get_team_user(member_id);
    if (status != 0) {
        fprintf(stderr, "Request failed (SDK error %d).\n", status);
    } else if (profile) {
        json_object *unit = NULL;
        if (json_object_object_get_ex(getJSONResponse(), "preferred_units", &unit) &&
            json_object_is_type(unit, json_type_string))
            printf("Profile preferred units: %s\n", json_object_get_string(unit));
        else
            puts("Profile received without a preferred unit.");
    } else if (users && json_object_is_type(getJSONResponse(), json_type_array)) {
        printf("Team users: %zu\n", json_object_array_length(getJSONResponse()));
    } else if (users_v4) {
        json_object *results = NULL;
        if (json_object_object_get_ex(getJSONResponse(), "results", &results) && json_object_is_type(results, json_type_array))
            printf("V4 users in this response: %zu\n", json_object_array_length(results));
        else
            puts("V4 user list received.");
    } else {
        puts("Team user response received.");
    }
    cleanUp();
    return status == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
