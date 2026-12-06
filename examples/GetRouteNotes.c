#include <route4me.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
    if ((argc != 3 && argc != 4) || !*argv[1] || !*argv[2] ||
        (argc == 4 && strcmp(argv[3], "1") && strcmp(argv[3], "True"))) {
        fputs("Usage: GetRouteNotes ROUTE_ID DESTINATION_ID [1|True]\n", stderr);
        return EXIT_FAILURE;
    }
    char *key = getenv("ROUTE4ME_API_KEY");
    if (!key || !*key || strlen(key) >= 100) {
        fputs("Set ROUTE4ME_API_KEY to a nonempty key shorter than 100 bytes.\n", stderr);
        return EXIT_FAILURE;
    }
    enum RouteAddressNotesFlag flag = argc == 4 && !strcmp(argv[3], "True")
                                    ? ROUTE_ADDRESS_NOTES_TRUE : ROUTE_ADDRESS_NOTES_ONE;
    init(key, 0);
    int result = get_route_address_notes_v4(argv[1], argv[2], flag);
    if (result) {
        fprintf(stderr, "Address note lookup failed (SDK error %d).\n", result);
    } else {
        json_object *notes = NULL;
        json_object_object_get_ex(getJSONResponse(), "notes", &notes);
        if (notes) {
            const char *text = json_object_to_json_string_ext(notes, JSON_C_TO_STRING_PLAIN);
            if (text)
                puts(text);
            else
                result = ERR_JSON;
        } else {
            puts("No notes were returned.");
        }
    }
    cleanUp();
    return result ? EXIT_FAILURE : EXIT_SUCCESS;
}
