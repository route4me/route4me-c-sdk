#include <route4me.h>
#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int choice(const char *value, const char *const *names, size_t count)
{
    for (size_t i = 0; i < count; ++i)
        if (!strcmp(value, names[i]))
            return (int)i;
    return -1;
}

int main(int argc, char **argv)
{
    static const char *const groups[] = {"admins", "affiliates", "participants", "vendors"};
    static const char *const views[] = {"all", "active", "plain", "inactive"};
    int list = (argc == 4 || argc == 5) && !strcmp(argv[1], "list");
    int get = argc == 4 && !strcmp(argv[1], "get");
    int create = argc == 4 && !strcmp(argv[1], "create");
    int update = argc == 5 && !strcmp(argv[1], "update");
    int set_active = argc == 5 && !strcmp(argv[1], "set-active");
    if (!list && !get && !create && !update && !set_active) {
        fputs("Usage: OaDirectory list admins|affiliates|vendors all|active\n"
              "       OaDirectory list affiliates all [LIMIT]\n"
              "       OaDirectory list participants plain|inactive\n"
              "       OaDirectory get admins|affiliates|participants|vendors USER_ID\n"
              "       OaDirectory create admins|participants|vendors PAYLOAD_FILE\n"
              "       OaDirectory update GROUP USER_ID PAYLOAD_FILE\n"
              "       OaDirectory set-active GROUP USER_ID 0|1\n", stderr);
        return EXIT_FAILURE;
    }
    int group = choice(argv[2], groups, sizeof(groups) / sizeof(groups[0]));
    int view = list ? choice(argv[3], views, sizeof(views) / sizeof(views[0])) : 0;
    if (group < 0 || view < 0) {
        fputs("Unknown directory group or view.\n", stderr);
        return EXIT_FAILURE;
    }
    uint32_t limit = 0;
    if (list && argc == 5) {
        errno = 0;
        char *end;
        uintmax_t value = strtoumax(argv[4], &end, 10);
        if (!*argv[4] || argv[4][strspn(argv[4], "0123456789")] || *end || errno == ERANGE || value > UINT32_MAX) {
            fputs("Supply an unsigned 32-bit limit.\n", stderr);
            return EXIT_FAILURE;
        }
        limit = (uint32_t)value;
    }
    char *key = getenv("ROUTE4ME_API_KEY");
    if (!key || !*key || strlen(key) >= 100) {
        fputs("Set ROUTE4ME_API_KEY to a nonempty key shorter than 100 bytes.\n", stderr);
        return EXIT_FAILURE;
    }
    if (set_active && strcmp(argv[4], "0") && strcmp(argv[4], "1")) {
        fputs("Supply 0 for inactive or 1 for active.\n", stderr);
        return EXIT_FAILURE;
    }
    char *payload = NULL;
    if ((create || update) && deserialize(argv[argc - 1], &payload) != 0) {
        fputs("Could not read the JSON payload file.\n", stderr);
        return EXIT_FAILURE;
    }
    init(key, 0);
    int result;
    if (list)
        result = list_oa_directory_users((enum OaDirectoryGroup)group, (enum OaDirectoryView)view,
                                         argc == 5 ? &limit : NULL);
    else if (get)
        result = get_oa_directory_user((enum OaDirectoryGroup)group, argv[3]);
    else if (create)
        result = create_oa_directory_user((enum OaDirectoryGroup)group, payload);
    else if (update)
        result = update_oa_directory_user((enum OaDirectoryGroup)group, argv[3], payload);
    else
        result = set_oa_directory_user_active((enum OaDirectoryGroup)group, argv[3], argv[4][0] == '1');
    free(payload);
    if (result) {
        fprintf(stderr, "Directory request failed (SDK error %d).\n", result);
    } else {
        json_object *data = NULL, *id = NULL;
        json_object_object_get_ex(getJSONResponse(), "data", &data);
        if (list)
            printf("%zu directory users returned.\n", json_object_array_length(data));
        else if (json_object_object_get_ex(data, "user_id", &id) && json_object_is_type(id, json_type_string))
            printf("Directory user ID: %s\n", json_object_get_string(id));
        else
            puts("Directory user received.");
    }
    cleanUp();
    return result ? EXIT_FAILURE : EXIT_SUCCESS;
}
