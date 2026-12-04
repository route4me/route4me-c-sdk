#include <route4me.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
    if ((argc != 4 && argc != 5) ||
        (strcmp(argv[1], "multipart") && strcmp(argv[1], "urlencoded")) ||
        (strcmp(argv[3], "accept-terms") && strcmp(argv[3], "decline-terms"))) {
        fputs("AccountRegistration multipart|urlencoded PLAN accept-terms|decline-terms [MEMBER_TYPE]\n"
              "Supply the JSON object of string form fields on standard input.\n", stderr);
        return EXIT_FAILURE;
    }
    enum AccountRegistrationEncoding encoding = !strcmp(argv[1], "multipart") ?
        REGISTRATION_MULTIPART : REGISTRATION_URLENCODED;
    int selector;
    if (argc == 5) {
        char *end;
        errno = 0;
        long value = strtol(argv[4], &end, 10);
        if (encoding != REGISTRATION_URLENCODED || errno || end == argv[4] || *end ||
            value < INT_MIN || value > INT_MAX)
            return EXIT_FAILURE;
        selector = (int)value;
    }
    char *key = encoding == REGISTRATION_URLENCODED ? getenv("ROUTE4ME_API_KEY") : NULL;
    if (key && strlen(key) >= 100)
        return EXIT_FAILURE;
    json_object *fields = json_object_from_fd(0);
    if (!fields) {
        fputs("Could not read the registration fields.\n", stderr);
        return EXIT_FAILURE;
    }
    init(key ? key : "", 0);
    int rc = register_account(encoding, argv[2], argc == 5 ? &selector : NULL,
                              !strcmp(argv[3], "accept-terms"), fields);
    json_object *status = NULL;
    int success = rc == 0 && json_object_object_get_ex(getJSONResponse(), "status", &status) &&
                  json_object_get_boolean(status);
    puts(success ? "Registration succeeded." : "Registration was not confirmed.");
    json_object_put(fields);
    cleanUp();
    return success ? EXIT_SUCCESS : EXIT_FAILURE;
}
