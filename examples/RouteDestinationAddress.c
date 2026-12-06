#include <route4me.h>
#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int positive_id(const char *text, int64_t *out)
{
    char *end;
    errno = 0;
    intmax_t value = strtoimax(text, &end, 10);
    if (end == text || *end || errno == ERANGE || value <= 0 || value > INT64_MAX)
        return 0;
    *out = (int64_t)value;
    return 1;
}

static int visit_raw(char *key, char **argv)
{
    char *end;
    errno = 0;
    intmax_t member = strtoimax(argv[5], &end, 10);
    if (end == argv[5] || *end || errno == ERANGE || member < INT64_MIN || member > INT64_MAX ||
        !*argv[2] || !*argv[3] || (strcmp(argv[4], "0") && strcmp(argv[4], "1"))) {
        fputs("Supply nonempty IDs, a flag of 0 or 1, and a signed 64-bit member ID.\n", stderr);
        return EXIT_FAILURE;
    }
    FILE *file = fopen(argv[6], "wb");
    if (!file) {
        perror("Opening response file");
        return EXIT_FAILURE;
    }
    size_t size = 0;
    long status = 0;
    init(key, 0);
    int result = update_route_address_visited_raw(argv[2], argv[3], argv[4][0] == '1',
                                                  (int64_t)member, &size, &status);
    if (status)
        fprintf(stderr, "HTTP %ld\n", status);
    if (result)
        fprintf(stderr, "Destination request failed (SDK error %d).\n", result);
    if (size && fwrite(getRawResponse(), 1, size, file) != size) {
        perror("Writing response");
        result = 1;
    }
    if (fclose(file) != 0) {
        perror("Closing response file");
        result = 1;
    }
    cleanUp();
    return result ? EXIT_FAILURE : EXIT_SUCCESS;
}

int main(int argc, char **argv)
{
    char *key = getenv("ROUTE4ME_API_KEY");
    if (!key || !*key || strlen(key) >= 100) {
        fputs("Set ROUTE4ME_API_KEY to a nonempty key shorter than 100 bytes.\n", stderr);
        return EXIT_FAILURE;
    }
    int set_visited = argc > 1 && !strcmp(argv[1], "set-visited");
    if (argc == 7 && !strcmp(argv[1], "visit-raw"))
        return visit_raw(key, argv);
    int set_departed = argc > 1 && !strcmp(argv[1], "set-departed");
    int v4_visited = argc == 5 && !strcmp(argv[1], "visit-v4");
    int v4_departed = argc == 5 && !strcmp(argv[1], "depart-v4");
    int member_departure = argc == 6 && !strcmp(argv[1], "depart-member");
    int member_visit = argc == 6 && !strcmp(argv[1], "visit-member");
    int go_visit = (argc == 5 || argc == 6) && !strcmp(argv[1], "mark-visited");
    int detected_visit = argc == 5 && !strcmp(argv[1], "detect-visit");
    int detected_departure = argc == 5 && !strcmp(argv[1], "detect-departure");
    int remove = argc == 4 && !strcmp(argv[1], "remove-from-optimization");
    int remove_from_route = argc == 4 && !strcmp(argv[1], "remove-from-route");
    int update_address = argc == 3 && !strcmp(argv[1], "update-address-v4");
    int move = (argc == 4 || argc == 5) && !strcmp(argv[1], "move");
    int resequence = (argc == 4 || argc == 5) && !strcmp(argv[1], "resequence");
    if (!(remove || remove_from_route || update_address || move || resequence || v4_visited || v4_departed || member_departure || member_visit ||
          go_visit || detected_visit || detected_departure ||
          (argc == 4 && !strcmp(argv[1], "get")) || (argc == 5 && !strcmp(argv[1], "update")) ||
          ((set_visited || set_departed) && (argc == 5 || argc == 6)))) {
        fputs("Usage: RouteDestinationAddress get ROUTE_ID DESTINATION_ID\n"
              "       RouteDestinationAddress visit-raw ROUTE_ID ADDRESS_ID 0|1 MEMBER_ID RESPONSE_FILE\n"
              "       RouteDestinationAddress update ROUTE_ID DESTINATION_ID JSON\n"
              "       RouteDestinationAddress update-address-v4 ADDRESS_JSON\n"
              "       RouteDestinationAddress remove-from-optimization OPTIMIZATION_ID DESTINATION_ID\n"
              "       RouteDestinationAddress remove-from-route ROUTE_ID DESTINATION_ID\n"
              "       RouteDestinationAddress move TO_ROUTE_ID DESTINATION_ID [AFTER_DESTINATION_ID]\n"
              "       RouteDestinationAddress resequence ROUTE_ID JSON [DESTINATION_ID]\n"
              "       RouteDestinationAddress visit-v4|depart-v4 ROUTE_ID DESTINATION_ID 0|1\n"
              "       RouteDestinationAddress mark-visited ROUTE_ID ADDRESS_ID 0|1 [MEMBER_ID]\n"
              "       RouteDestinationAddress visit-member|depart-member ROUTE_ID ADDRESS_ID 0|1 MEMBER_ID\n"
              "       RouteDestinationAddress detect-visit|detect-departure ROUTE_ID DESTINATION_ID 0|1\n"
              "       RouteDestinationAddress set-visited|set-departed ROUTE_ID DESTINATION_ID 0|1 [MEMBER_ID]\n", stderr);
        return EXIT_FAILURE;
    }
    int64_t id, member, after;
    if ((!resequence && !remove_from_route && !update_address && !go_visit && !positive_id(argv[3], &id)) ||
        (resequence && argc == 5 && !positive_id(argv[4], &id)) ||
        (argc == 6 && !positive_id(argv[5], &member)) || (move && argc == 5 && !positive_id(argv[4], &after))) {
        fputs("Destination and member IDs must be positive 64-bit integers.\n", stderr);
        return EXIT_FAILURE;
    }
    if ((set_visited || set_departed || v4_visited || v4_departed || member_departure || member_visit ||
         go_visit || detected_visit || detected_departure) &&
        strcmp(argv[4], "0") && strcmp(argv[4], "1")) {
        fputs("Supply 0 to clear the flag or 1 to set it.\n", stderr);
        return EXIT_FAILURE;
    }
    init(key, 0);
    const int64_t *member_id = argc == 6 ? &member : NULL;
    int result, marked = 0;
    if (remove)
        result = remove_optimization_destination_v4(argv[2], id);
    else if (remove_from_route)
        result = remove_address_from_route(argv[2], argv[3]);
    else if (update_address) {
        struct json_tokener *tok = json_tokener_new();
        result = ERR_CURL;
        if (tok) {
            json_tokener_set_flags(tok, JSON_TOKENER_STRICT);
            json_object *address = json_tokener_parse_ex(tok, argv[2], -1);
            result = json_tokener_get_error(tok) == json_tokener_success &&
                     json_tokener_get_parse_end(tok) == strlen(argv[2]) ? update_route_address_v4(address) : ERR_PARAM;
            json_object_put(address);
            json_tokener_free(tok);
        }
    }
    else if (move)
        result = move_route_destination(argv[2], id, argc == 5 ? &after : NULL);
    else if (resequence)
        result = resequence_route_v4(argv[2], argc == 5 ? &id : NULL, argv[3]);
    else if (v4_visited)
        result = set_route_destination_visited_v4(argv[2], id, argv[4][0] == '1');
    else if (v4_departed)
        result = set_route_destination_departed_v4(argv[2], id, argv[4][0] == '1');
    else if (member_departure)
        result = update_route_address_departure(argv[2], id, argv[4][0] == '1', member);
    else if (member_visit)
        result = update_route_address_visit(argv[2], id, argv[4][0] == '1', member);
    else if (go_visit)
        result = mark_route_address_visited(argv[2], argv[3], argv[4][0] == '1', member_id ? *member_id : 0, &marked);
    else if (detected_visit)
        result = mark_route_destination_detected_visited_v4(argv[2], id, argv[4][0] == '1');
    else if (detected_departure)
        result = mark_route_destination_detected_departed_v4(argv[2], id, argv[4][0] == '1');
    else if (set_visited)
        result = set_route_address_visited(argv[2], id, argv[4][0] == '1', member_id);
    else if (set_departed)
        result = set_route_address_departed(argv[2], id, argv[4][0] == '1', member_id);
    else if (argc == 4)
        result = get_route_destination_address(argv[2], id);
    else
        result = update_route_destination_address(argv[2], id, argv[4]);
    if (result)
        fprintf(stderr, "Destination request failed (SDK error %d).\n", result);
    else if (go_visit)
        puts(marked ? "Visit acknowledged." : "Service returned a false visit status.");
    else if (member_visit) {
        json_object *status = NULL;
        json_object_object_get_ex(getJSONResponse(), "status", &status);
        if (json_object_get_boolean(status))
            puts("Destination visit update acknowledged.");
        else {
            fputs("The service declined the destination visit update.\n", stderr);
            result = 1;
        }
    } else if (getRawResponse())
        puts(getRawResponse());
    cleanUp();
    return result ? EXIT_FAILURE : EXIT_SUCCESS;
}
