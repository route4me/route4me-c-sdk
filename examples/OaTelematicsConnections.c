#include <route4me.h>
#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int read_number(const char *text, int64_t *value)
{
    char *end;
    errno = 0;
    intmax_t n = strtoimax(text, &end, 10);
    if (text == end || *end || errno == ERANGE || n < INT64_MIN || n > INT64_MAX)
        return 0;
    *value = (int64_t)n;
    return 1;
}

static int read_u32(const char *text, uint32_t *value)
{
    int64_t n;
    if (!read_number(text, &n) || n < 0 || n > UINT32_MAX)
        return 0;
    *value = (uint32_t)n;
    return 1;
}

int main(int argc, char **argv)
{
    const char *mode = argc > 1 ? argv[1] : "";
    int create = !strcmp(mode, "create") && argc == 4;
    int update = !strcmp(mode, "update") && argc == 5;
    int get = !strcmp(mode, "get") && argc == 4;
    int remove = !strcmp(mode, "delete") && argc == 4;
    int list = !strcmp(mode, "list") && argc >= 2 && argc <= 4;
    int participants = !strcmp(mode, "draw-participants") && argc == 5;
    int connections = !strcmp(mode, "draw-connections") && argc == 5;
    uint32_t offset, limit;
    int64_t start, length, draw;
    if ((!create && !update && !get && !remove && !list && !participants && !connections) ||
        (list && argc >= 3 && !read_u32(argv[2], &offset)) ||
        (list && argc == 4 && !read_u32(argv[3], &limit)) ||
        ((participants || connections) && (!read_number(argv[2], &start) || !read_number(argv[3], &length) ||
                                            !read_number(argv[4], &draw)))) {
        fputs("Usage: OaTelematicsConnections create PARTICIPANT_ID FILE.json\n"
              "       OaTelematicsConnections update PARTICIPANT_ID CONNECTION_ID FILE.json\n"
              "       OaTelematicsConnections get|delete PARTICIPANT_ID CONNECTION_ID\n"
              "       OaTelematicsConnections list [OFFSET [LIMIT]]\n"
              "       OaTelematicsConnections draw-participants|draw-connections START LENGTH DRAW\n", stderr);
        return EXIT_FAILURE;
    }
    char *key = getenv("ROUTE4ME_API_KEY");
    if (!key || !*key || strlen(key) >= 100) {
        fputs("Set ROUTE4ME_API_KEY to a nonempty key shorter than 100 bytes.\n", stderr);
        return EXIT_FAILURE;
    }
    char *body = NULL;
    if ((create || update) && deserialize(argv[argc - 1], &body)) {
        fputs("Could not read the JSON request file.\n", stderr);
        return EXIT_FAILURE;
    }
    init(key, 0);
    int result;
    if (create)
        result = create_oa_participant_connection(argv[2], body);
    else if (update)
        result = update_oa_participant_connection(argv[2], argv[3], body);
    else if (get)
        result = get_oa_participant_connection(argv[2], argv[3]);
    else if (remove)
        result = delete_oa_participant_connection(argv[2], argv[3]);
    else if (list)
        result = list_oa_telematics_connections(argc >= 3 ? &offset : NULL, argc == 4 ? &limit : NULL);
    else
        result = draw_oa_user_directory(participants ? OA_DRAW_PLAIN_PARTICIPANTS : OA_DRAW_TELEMATICS_CONNECTIONS,
                                        start, length, draw);
    free(body);
    if (result)
        fprintf(stderr, "Directory request failed (SDK error %d).\n", result);
    else if (list || participants || connections) {
        json_object *data = NULL;
        json_object_object_get_ex(getJSONResponse(), "data", &data);
        size_t count = json_object_array_length(data);
        printf("%zu record%s returned.\n", count, count == 1 ? "" : "s");
    } else
        puts(remove ? "Connection removed." : "Connection received.");
    cleanUp();
    return result ? EXIT_FAILURE : EXIT_SUCCESS;
}
