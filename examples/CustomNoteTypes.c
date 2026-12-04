#include <route4me.h>
#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
    int list = argc == 2 && !strcmp(argv[1], "list");
    int create = argc >= 3 && !strcmp(argv[1], "create");
    int list_v4 = argc == 2 && !strcmp(argv[1], "list-v4");
    int create_v4 = argc >= 3 && !strcmp(argv[1], "create-v4");
    int delete_v4 = argc == 3 && !strcmp(argv[1], "delete-v4");
    if (!list && !create && !list_v4 && !create_v4 && !delete_v4) {
        fputs("Usage: CustomNoteTypes list | create TYPE [VALUE ...]\n"
              "       CustomNoteTypes list-v4 | create-v4 TYPE [VALUE ...] | delete-v4 TYPE_ID\n", stderr);
        return EXIT_FAILURE;
    }
    int64_t id = 0;
    if (delete_v4) {
        char *end;
        errno = 0;
        intmax_t number = strtoimax(argv[2], &end, 10);
        if (*argv[2] < '0' || *argv[2] > '9' || *end || errno == ERANGE || number <= 0 || number > INT64_MAX) {
            fputs("Supply a positive numeric custom note type ID.\n", stderr);
            return EXIT_FAILURE;
        }
        id = (int64_t)number;
    }
    char *key = getenv("ROUTE4ME_API_KEY");
    if (!key || !*key || strlen(key) >= 100) {
        fputs("Set ROUTE4ME_API_KEY to a nonempty key shorter than 100 bytes.\n", stderr);
        return EXIT_FAILURE;
    }
    json_object *values = NULL;
    if (create || create_v4) {
        values = json_object_new_array();
        if (!values)
            return EXIT_FAILURE;
        for (int i = 3; i < argc; ++i) {
            json_object *value = json_object_new_string(argv[i]);
            if (!value || json_object_array_add(values, value) != 0) {
                json_object_put(value);
                json_object_put(values);
                return EXIT_FAILURE;
            }
        }
    }
    init(key, 0);
    int result;
    if (list_v4)
        result = list_custom_note_types_v4();
    else if (create_v4)
        result = create_custom_note_type_v4(argv[2], values);
    else if (delete_v4)
        result = delete_custom_note_type_v4(id);
    else if (list)
        result = list_custom_note_types_v5();
    else
        result = create_custom_note_type_v5(argv[2], values);
    json_object_put(values);
    if (result)
        fprintf(stderr, "Custom note type request failed (SDK error %d).\n", result);
    else if (getRawResponse())
        puts(getRawResponse());
    cleanUp();
    return result ? EXIT_FAILURE : EXIT_SUCCESS;
}
