#include <route4me.h>
#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
    int profile = argc == 2 && !strcmp(argv[1], "profile");
    int preferred = argc == 2 && !strcmp(argv[1], "preferred-unit");
    int capabilities = argc == 2 && !strcmp(argv[1], "capabilities");
    int settings = argc == 2 && !strcmp(argv[1], "settings");
    int users = argc == 2 && !strcmp(argv[1], "users");
    int user = argc == 3 && !strcmp(argv[1], "user");
    int users_v4 = argc == 2 && !strcmp(argv[1], "users-v4");
    int user_v4 = argc == 3 && !strcmp(argv[1], "user-v4");
    if (!profile && !preferred && !capabilities && !settings && !users && !user && !users_v4 && !user_v4) {
        fputs("Usage: AccountTeamReads profile | preferred-unit | capabilities | settings | users | user MEMBER_ID"
              " | users-v4 | user-v4 MEMBER_ID\n", stderr);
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
    if (profile || preferred)
        status = get_account_profile();
    else if (capabilities)
        status = get_member_capabilities();
    else if (settings)
        status = get_member_configuration_settings_v5();
    else if (users)
        status = list_team_users();
    else if (users_v4)
        status = list_users_v4();
    else if (user_v4)
        status = get_user_v4(member_id);
    else
        status = get_team_user(member_id);
    if (!status && preferred) {
        json_object *owner = NULL;
        if (!json_object_object_get_ex(getJSONResponse(), "root_member_id", &owner) ||
            !json_object_is_type(owner, json_type_int) || json_object_get_int64(owner) <= 0) {
            fputs("The profile did not supply a positive root member ID.\n", stderr);
            cleanUp();
            return EXIT_FAILURE;
        }
        status = get_user_v4(json_object_get_int64(owner));
    }
    if (status != 0) {
        fprintf(stderr, "Request failed (SDK error %d).\n", status);
    } else if (profile || preferred) {
        json_object *unit = NULL;
        if (json_object_object_get_ex(getJSONResponse(), "preferred_units", &unit) &&
            json_object_is_type(unit, json_type_string))
            printf("%s preferred units: %s\n", preferred ? "Root member" : "Profile", json_object_get_string(unit));
        else if (preferred) {
            fputs("The root member did not supply preferred units.\n", stderr);
            cleanUp();
            return EXIT_FAILURE;
        } else
            puts("Profile received without a preferred unit.");
    } else if (capabilities) {
        puts("Member capabilities received.");
    } else if (settings) {
        json_object *items = NULL;
        if (json_object_object_get_ex(getJSONResponse(), "data", &items) && json_object_is_type(items, json_type_array))
            printf("Member settings returned: %zu\n", json_object_array_length(items));
        else {
            fputs("Expected a data array in the member settings response.\n", stderr);
            status = ERR_JSON;
        }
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
