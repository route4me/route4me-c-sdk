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
    if (!profile && !users && !user) {
        fputs("Usage: AccountTeamReads profile | users | user MEMBER_ID\n", stderr);
        return EXIT_FAILURE;
    }
    int64_t member_id = 0;
    if (user) {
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
    int status = profile ? get_account_profile() : (users ? list_team_users() : get_team_user(member_id));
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
    } else {
        puts("Team user response received.");
    }
    cleanUp();
    return status == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
