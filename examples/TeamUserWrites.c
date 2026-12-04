#include <route4me.h>
#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
    int create = argc == 3 && !strcmp(argv[1], "create");
    int update = argc == 4 && !strcmp(argv[1], "update");
    int remove = argc == 3 && !strcmp(argv[1], "remove");
    int bulk = (argc == 3 || argc == 4) && !strcmp(argv[1], "bulk");
    int create_v4 = argc == 3 && !strcmp(argv[1], "create-v4");
    int update_v4 = argc == 3 && !strcmp(argv[1], "update-v4");
    int remove_v4 = argc == 3 && !strcmp(argv[1], "remove-v4");
    if (!create && !update && !remove && !bulk && !create_v4 && !update_v4 && !remove_v4) {
        fputs("TeamUserWrites create PAYLOAD_FILE\n"
              "TeamUserWrites update MEMBER_ID PAYLOAD_FILE\n"
              "TeamUserWrites remove MEMBER_ID\n"
              "TeamUserWrites bulk PAYLOAD_FILE [fail|overwrite|skip]\n"
              "TeamUserWrites create-v4 PAYLOAD_FILE\n"
              "TeamUserWrites update-v4 PAYLOAD_FILE (include member_id in the JSON)\n"
              "TeamUserWrites remove-v4 MEMBER_ID\n", stderr);
        return EXIT_FAILURE;
    }
    int64_t id = 0;
    if (update || remove || remove_v4) {
        char *end;
        errno = 0;
        intmax_t value = strtoimax(argv[2], &end, 10);
        if (errno || *end || value <= 0 || value > INT64_MAX) {
            fputs("Supply a positive member ID.\n", stderr);
            return EXIT_FAILURE;
        }
        id = (int64_t)value;
    }
    char *key = getenv("ROUTE4ME_API_KEY");
    if (!key || !*key || strlen(key) >= 100) {
        fputs("Set ROUTE4ME_API_KEY to a nonempty key shorter than 100 bytes.\n", stderr);
        return EXIT_FAILURE;
    }
    char *payload = NULL;
    if (!remove && !remove_v4 && deserialize(update ? argv[3] : argv[2], &payload) != 0) {
        fputs("Could not read the JSON payload file.\n", stderr);
        return EXIT_FAILURE;
    }
    init(key, 0);
    int status;
    if (create)
        status = create_team_user(payload);
    else if (update)
        status = update_team_user(id, payload);
    else if (remove)
        status = remove_team_user(id);
    else if (create_v4)
        status = create_user_v4(payload);
    else if (update_v4)
        status = update_user_v4(payload);
    else if (remove_v4)
        status = remove_user_v4(id);
    else
        status = bulk_create_team_users(payload, argc == 4 ? argv[3] : NULL);
    if (status)
        fprintf(stderr, "Team user request failed (SDK error %d).\n", status);
    else
        puts("Team user response received.");
    cleanUp();
    free(payload);
    return status == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
