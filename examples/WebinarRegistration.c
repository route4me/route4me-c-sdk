#include <route4me.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
    if (argc != 9 || (strcmp(argv[1], "form") && strcmp(argv[1], "json"))) {
        fputs("Usage: WebinarRegistration form|json EMAIL FIRST LAST PHONE COMPANY MEMBER_ID DATE\n", stderr);
        return EXIT_FAILURE;
    }
    char *key = getenv("ROUTE4ME_API_KEY");
    if (!key || !*key || strlen(key) >= 100) {
        fputs("Set ROUTE4ME_API_KEY to a nonempty key shorter than 100 bytes.\n", stderr);
        return EXIT_FAILURE;
    }
    const struct WebinarRegistration registration = {
        .email_address = argv[2], .first_name = argv[3], .last_name = argv[4],
        .phone_number = argv[5], .company_name = argv[6], .member_id = argv[7],
        .webinar_date = argv[8]
    };
    enum WebinarRegistrationEncoding encoding = !strcmp(argv[1], "form")
        ? WEBINAR_REGISTRATION_FORM : WEBINAR_REGISTRATION_JSON;
    init(key, 0);
    int result = register_for_webinar(encoding, &registration);
    if (result)
        fprintf(stderr, "Webinar registration failed (SDK error %d).\n", result);
    else if (getRawResponse())
        puts(getRawResponse());
    cleanUp();
    return result ? EXIT_FAILURE : EXIT_SUCCESS;
}
