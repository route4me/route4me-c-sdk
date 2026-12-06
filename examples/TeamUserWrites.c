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
    int assign_skills = argc >= 4 && !strcmp(argv[1], "skills");
    int create_v4 = argc == 3 && !strcmp(argv[1], "create-v4");
    int update_v4 = argc == 3 && !strcmp(argv[1], "update-v4");
    int remove_v4 = argc == 3 && !strcmp(argv[1], "remove-v4");
    int legacy_edit = argc == 3 && !strcmp(argv[1], "legacy-edit");
    int legacy_remove = argc == 3 && !strcmp(argv[1], "legacy-remove");
    if (!create && !update && !remove && !bulk && !assign_skills && !create_v4 && !update_v4 && !remove_v4 &&
        !legacy_edit && !legacy_remove) {
        fputs("TeamUserWrites create PAYLOAD_FILE\n"
              "TeamUserWrites update MEMBER_ID PAYLOAD_FILE\n"
              "TeamUserWrites remove MEMBER_ID\n"
              "TeamUserWrites bulk PAYLOAD_FILE [fail|overwrite|skip]\n"
              "TeamUserWrites skills MEMBER_ID SKILL [SKILL ...]\n"
              "TeamUserWrites create-v4 PAYLOAD_FILE\n"
              "TeamUserWrites update-v4 PAYLOAD_FILE (include member_id in the JSON)\n"
              "TeamUserWrites remove-v4 MEMBER_ID\n"
              "TeamUserWrites legacy-edit|legacy-remove MEMBER_JSON_FILE\n", stderr);
        return EXIT_FAILURE;
    }
    int64_t id = 0;
    if (update || remove || remove_v4 || assign_skills) {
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
    if (!remove && !remove_v4 && !assign_skills && deserialize(update ? argv[3] : argv[2], &payload) != 0) {
        fputs("Could not read the JSON payload file.\n", stderr);
        return EXIT_FAILURE;
    }
    init(key, 0);
    int status;
    if (legacy_edit || legacy_remove) {
        status = modify_user(payload, legacy_edit ? REQ_PUT : REQ_DELETE);
        json_object *field = NULL;
        if (!status && (json_object_object_get_ex(getJSONResponse(), "errors", &field) && field))
            status = ERR_API;
        if (!status && json_object_object_get_ex(getJSONResponse(), "status", &field) &&
            json_object_is_type(field, json_type_boolean) && !json_object_get_boolean(field))
            status = ERR_API;
    } else if (create)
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
    else if (assign_skills) {
        size_t count = (size_t)(argc - 3);
        const char **skills = calloc(count, sizeof(*skills));
        if (!skills) {
            fputs("Could not allocate the skill list.\n", stderr);
            cleanUp();
            return EXIT_FAILURE;
        }
        for (size_t i = 0; i < count; ++i)
            skills[i] = argv[3 + i];
        status = add_driver_skills(id, skills, count);
        free(skills);
    } else
        status = bulk_create_team_users(payload, argc == 4 ? argv[3] : NULL);
    if (status)
        fprintf(stderr, "Team user request failed (SDK error %d).\n", status);
    else
        puts("Team user response received.");
    cleanUp();
    free(payload);
    return status == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
