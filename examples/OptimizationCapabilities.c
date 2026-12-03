#include <route4me.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum command {
    FINAL_STATE,
    HYBRID,
    ADD_ORDER,
    PREDICTION,
    PREDICT_TIME,
    UPDATE_DESTINATION
};

static void usage(void)
{
    fprintf(stderr,
        "Set ROUTE4ME_API_KEY, then run one of these commands manually:\n"
        "  OptimizationCapabilities final-state ID\n"
        "  OptimizationCapabilities hybrid DATE OFFSET\n"
        "  OptimizationCapabilities add-order ID JSON_BODY REDIRECT\n"
        "  OptimizationCapabilities prediction JSON_BODY\n"
        "  OptimizationCapabilities predict-time JSON_BODY\n"
        "  OptimizationCapabilities update-destination ID DEST_ID JSON_BODY\n"
        "DATE uses yyyy-MM-dd; OFFSET is a signed number of minutes.\n"
        "Quote each JSON_BODY as one command-line argument.\n");
}

static int parse_int(const char *text, int *value)
{
    if (!text || !*text)
        return 0;
    char *end;
    errno = 0;
    long number = strtol(text, &end, 10);
    if (errno == ERANGE || end == text || *end || number < INT_MIN || number > INT_MAX)
        return 0;
    *value = (int)number;
    return 1;
}

static void print_first_route_id(void)
{
    json_object *response = getJSONResponse();
    json_object *routes = NULL;
    json_object *route_id = NULL;
    if (response && json_object_is_type(response, json_type_object) &&
        json_object_object_get_ex(response, "routes", &routes) &&
        json_object_is_type(routes, json_type_array) && json_object_array_length(routes) > 0) {
        json_object *route = json_object_array_get_idx(routes, 0);
        if (route && json_object_is_type(route, json_type_object) &&
            json_object_object_get_ex(route, "route_id", &route_id) &&
            json_object_is_type(route_id, json_type_string)) {
            const char *id = json_object_get_string(route_id);
            if (id && *id) {
                printf("First route ID: %s\n", id);
                return;
            }
        }
    }
    puts("The response contains no route ID in its first route.");
}

int main(int argc, char **argv)
{
    enum command command;
    int argument = 0;
    if (argc == 3 && !strcmp(argv[1], "final-state")) {
        command = FINAL_STATE;
    } else if (argc == 4 && !strcmp(argv[1], "hybrid")) {
        command = HYBRID;
        if (!parse_int(argv[3], &argument)) {
            fprintf(stderr, "OFFSET must be an integer in the supported C int range.\n");
            return EXIT_FAILURE;
        }
    } else if (argc == 5 && !strcmp(argv[1], "add-order")) {
        command = ADD_ORDER;
        if (!parse_int(argv[4], &argument) || (argument != 0 && argument != 1)) {
            fprintf(stderr, "REDIRECT must be 0 or 1.\n");
            return EXIT_FAILURE;
        }
    } else if (argc == 3 && !strcmp(argv[1], "prediction")) {
        command = PREDICTION;
    } else if (argc == 3 && !strcmp(argv[1], "predict-time")) {
        command = PREDICT_TIME;
    } else if (argc == 5 && !strcmp(argv[1], "update-destination")) {
        command = UPDATE_DESTINATION;
    } else {
        usage();
        return EXIT_FAILURE;
    }

    for (int i = 2; i < argc; ++i) {
        if (argv[i][0] == '\0') {
            fprintf(stderr, "Command arguments must not be empty.\n");
            return EXIT_FAILURE;
        }
    }

    char *api_key = getenv("ROUTE4ME_API_KEY");
    if (!api_key || !*api_key || strlen(api_key) >= 100) {
        fprintf(stderr, "Set ROUTE4ME_API_KEY to a non-empty value shorter than 100 bytes.\n");
        return EXIT_FAILURE;
    }

    /* Requests are made only when this example is run manually. */
    init(api_key, 0);
    int result;
    switch (command) {
        case FINAL_STATE:
            result = get_optimization_final_state(argv[2]);
            break;
        case HYBRID:
            result = get_hybrid_optimization(argv[2], argument);
            break;
        case ADD_ORDER:
            result = add_order_to_optimization(argv[2], argv[3], argument);
            break;
        case PREDICTION:
            result = get_optimization_prediction(argv[2]);
            break;
        case PREDICT_TIME:
            result = predict_optimization_time(argv[2]);
            break;
        case UPDATE_DESTINATION:
            result = update_optimization_destination(argv[2], argv[3], argv[4]);
            break;
        default:
            result = ERR_PARAM;
            break;
    }

    if (result != 0) {
        fprintf(stderr, "Optimization request failed (SDK error %d).\n", result);
    } else if (command == FINAL_STATE) {
        print_first_route_id();
    } else {
        const char *response = getRawResponse();
        if (response)
            puts(response);
    }
    cleanUp();
    return result == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
