#include <route4me.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
    int list = argc == 2 && !strcmp(argv[1], "list");
    int create = argc >= 3 && !strcmp(argv[1], "create");
    if (!list && !create) {
        fputs("Usage: CustomNoteTypes list | create TYPE [VALUE ...]\n", stderr);
        return EXIT_FAILURE;
    }
    char *key = getenv("ROUTE4ME_API_KEY");
    if (!key || !*key || strlen(key) >= 100) {
        fputs("Set ROUTE4ME_API_KEY to a nonempty key shorter than 100 bytes.\n", stderr);
        return EXIT_FAILURE;
    }
    json_object *values = NULL;
    if (create) {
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
    int result = list ? list_custom_note_types_v5() : create_custom_note_type_v5(argv[2], values);
    json_object_put(values);
    if (result)
        fprintf(stderr, "Custom note type request failed (SDK error %d).\n", result);
    else if (getRawResponse())
        puts(getRawResponse());
    cleanUp();
    return result ? EXIT_FAILURE : EXIT_SUCCESS;
}
