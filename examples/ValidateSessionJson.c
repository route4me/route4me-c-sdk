#include <route4me.h>
#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
    if (argc != 3 || (strcmp(argv[1], "member") && strcmp(argv[1], "authenticated"))) {
        fputs("Usage: ValidateSessionJson member|authenticated MEMBER_ID\n", stderr);
        return EXIT_FAILURE;
    }
    char *end;
    errno = 0;
    intmax_t id = strtoimax(argv[2], &end, 10);
    if (end == argv[2] || *end || errno == ERANGE || id <= 0 || id > INT64_MAX) {
        fputs("MEMBER_ID must be a positive 64-bit integer.\n", stderr);
        return EXIT_FAILURE;
    }
    char *key = getenv("ROUTE4ME_API_KEY");
    const char *session = getenv("ROUTE4ME_SESSION_GUID");
    if (!key || !*key || strlen(key) >= 100 || !session || !*session) {
        fputs("Set ROUTE4ME_API_KEY and ROUTE4ME_SESSION_GUID. The key must be shorter than 100 bytes.\n", stderr);
        return EXIT_FAILURE;
    }
    enum SessionValidationProfile profile = !strcmp(argv[1], "member") ? SESSION_VALIDATION_MEMBER_RESPONSE
                                                                        : SESSION_VALIDATION_AUTHENTICATED_MEMBER;
    init(key, 0);
    int result = validate_session_json(profile, session, (int64_t)id);
    if (result)
        fprintf(stderr, "Session validation failed (SDK error %d).\n", result);
    else if (profile == SESSION_VALIDATION_AUTHENTICATED_MEMBER)
        puts("The service confirmed the session.");
    else {
        json_object *status = NULL;
        if (json_object_object_get_ex(getJSONResponse(), "status", &status) && status) {
            puts(json_object_get_boolean(status) ? "Session status is true." : "Session status is false.");
            if (!json_object_get_boolean(status))
                result = ERR_API;
        } else
            puts("The member response did not include a status.");
    }
    cleanUp();
    return result ? EXIT_FAILURE : EXIT_SUCCESS;
}
