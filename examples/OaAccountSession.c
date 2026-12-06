#include <route4me.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
    int registration = argc == 2 && !strcmp(argv[1], "register");
    int login = argc == 2 && !strcmp(argv[1], "login");
    int logout = argc == 2 && !strcmp(argv[1], "logout");
    int session = argc == 2 && !strcmp(argv[1], "login-logout");
    if (!registration && !login && !logout && !session) {
        fputs("Usage: OaAccountSession register|login|logout|login-logout\n", stderr);
        return EXIT_FAILURE;
    }
    char *key = registration ? getenv("ROUTE4ME_API_KEY") : "";
    const char *profile = getenv("ROUTE4ME_OA_PARTICIPANT_JSON");
    const char *email = getenv("ROUTE4ME_OA_EMAIL");
    const char *password = getenv("ROUTE4ME_OA_PASSWORD");
    if (registration && (!key || !*key || strlen(key) >= 100 || !profile || !*profile)) {
        fputs("Supply ROUTE4ME_API_KEY (under 100 bytes) and ROUTE4ME_OA_PARTICIPANT_JSON in the environment.\n", stderr);
        return EXIT_FAILURE;
    }
    if ((login || session) && (!email || !*email || !password || !*password)) {
        fputs("Supply ROUTE4ME_OA_EMAIL and ROUTE4ME_OA_PASSWORD in the environment.\n", stderr);
        return EXIT_FAILURE;
    }

    init(key, 0);
    int result;
    if (registration)
        result = register_oa_participant(profile);
    else if (logout)
        result = logout_oa_user();
    else {
        result = login_oa_user(email, password);
        if (!result && session)
            result = logout_oa_user();
    }
    if (result)
        fprintf(stderr, "OA account operation failed (SDK error %d).\n", result);
    else
        puts("OA account operation completed.");
    cleanUp();
    return result ? EXIT_FAILURE : EXIT_SUCCESS;
}
