#include <route4me.h>
#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int read_member_id(const char *text, int64_t *member_id)
{
    char *end;
    if (*text < '0' || *text > '9')
        return 0;
    errno = 0;
    intmax_t value = strtoimax(text, &end, 10);
    if (*end || errno == ERANGE || value <= 0 || value > INT64_MAX)
        return 0;
    *member_id = (int64_t)value;
    return 1;
}

int main(int argc, char **argv)
{
    int64_t member_id = 0;
    int list = argc == 4 && !strcmp(argv[1], "list") && *argv[2] && read_member_id(argv[3], &member_id);
    int get = argc == 3 && !strcmp(argv[1], "get") && *argv[2];
    if (!list && !get) {
        fputs("Usage: OaDepots list ALGO_ID MEMBER_ID | get DEPOT_ID\n", stderr);
        return EXIT_FAILURE;
    }
    char *key = getenv("ROUTE4ME_API_KEY");
    if (!key || !*key || strlen(key) >= 100) {
        fputs("Set ROUTE4ME_API_KEY to a nonempty key shorter than 100 bytes.\n", stderr);
        return EXIT_FAILURE;
    }

    init(key, 0);
    int result = list ? list_oa_depots(argv[2], member_id) : get_oa_depot(argv[2]);
    if (result) {
        fprintf(stderr, "Depot request failed (SDK error %d).\n", result);
    } else if (list) {
        json_object *data = NULL;
        if (json_object_object_get_ex(getJSONResponse(), "data", &data) && json_object_is_type(data, json_type_array)) {
            printf("Depots returned: %zu\n", json_object_array_length(data));
        } else {
            fputs("Expected a depot list in the data field.\n", stderr);
            result = ERR_JSON;
        }
    } else if (getRawResponse()) {
        puts(getRawResponse());
    }
    cleanUp();
    return result ? EXIT_FAILURE : EXIT_SUCCESS;
}
