#include <route4me.h>
#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
    int registration = argc == 3 && !strcmp(argv[1], "register-member");
    int create = argc == 2 && !strcmp(argv[1], "create");
    int update = argc == 2 && !strcmp(argv[1], "update");
    int remove = argc == 2 && !strcmp(argv[1], "delete");
    if (!(registration || create || update || remove)) {
        fputs("TelematicsGateway register-member MEMBER_ID | create | update | delete\n", stderr);
        return EXIT_FAILURE;
    }

    char empty_key[] = "";
    char *key = registration ? getenv("ROUTE4ME_API_KEY") : empty_key;
    const char *api_token = getenv("ROUTE4ME_API_TOKEN");
    const char *connection_token = getenv("ROUTE4ME_CONNECTION_TOKEN");
    const char *body = getenv("ROUTE4ME_CONNECTION_JSON");
    int64_t member_id = 0;
    if (registration) {
        char *end;
        errno = 0;
        intmax_t parsed = strtoimax(argv[2], &end, 10);
        if (errno || *end || parsed < 1 || parsed > INT64_MAX) {
            fputs("Supply a positive member ID.\n", stderr);
            return EXIT_FAILURE;
        }
        member_id = (int64_t)parsed;
        if (!key || !*key || strlen(key) >= 100) {
            fputs("Set ROUTE4ME_API_KEY to a nonempty key shorter than 100 bytes.\n", stderr);
            return EXIT_FAILURE;
        }
    } else {
        if (!api_token || !*api_token) {
            fputs("Set ROUTE4ME_API_TOKEN.\n", stderr);
            return EXIT_FAILURE;
        }
        if (!create && (!connection_token || !*connection_token)) {
            fputs("Set ROUTE4ME_CONNECTION_TOKEN for this connection.\n", stderr);
            return EXIT_FAILURE;
        }
        if (!remove && (!body || !*body)) {
            fputs("Set ROUTE4ME_CONNECTION_JSON to the connection's JSON object.\n", stderr);
            return EXIT_FAILURE;
        }
    }

    init(key, 0);
    int status;
    if (registration)
        status = register_telematics_member(member_id);
    else if (create)
        status = create_telematics_connection(api_token, body);
    else if (update)
        status = update_telematics_connection(api_token, connection_token, body);
    else
        status = delete_telematics_connection(api_token, connection_token);
    if (status)
        fprintf(stderr, "Gateway request failed (SDK error %d).\n", status);
    else
        puts("Gateway response received.");
    cleanUp();
    return status ? EXIT_FAILURE : EXIT_SUCCESS;
}
