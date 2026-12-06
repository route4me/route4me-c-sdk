#include <route4me.h>
#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int gateway_command(const char *operation, const char *vehicle_id)
{
    const char *api_token = getenv("ROUTE4ME_API_TOKEN");
    const char *connection = getenv("ROUTE4ME_CONNECTION_TOKEN");
    int list_accounts = !strcmp(operation, "accounts");
    int list_errors = !strcmp(operation, "errors");
    int one_connection = !strcmp(operation, "connection");
    int connection_vendor = !strcmp(operation, "connection-vendor");
    int all_vehicle_info = !strcmp(operation, "info-vehicles");
    int needs_connection = !list_accounts && !list_errors && !all_vehicle_info && !vehicle_id;
    if (!api_token || !*api_token || (needs_connection && (!connection || !*connection))) {
        fputs("Set ROUTE4ME_API_TOKEN. Connection commands also require ROUTE4ME_CONNECTION_TOKEN.\n", stderr);
        return EXIT_FAILURE;
    }
    char empty_key[] = "";
    init(empty_key, 0);
    int status;
    if (list_accounts)
        status = list_gateway_connections(api_token);
    else if (one_connection)
        status = get_gateway_connection(api_token, connection);
    else if (connection_vendor)
        status = get_gateway_connection_vendor(api_token, connection);
    else if (list_errors)
        status = list_gateway_errors(api_token, 25, 1);
    else if (all_vehicle_info)
        status = list_gateway_vehicle_info(api_token);
    else if (!strcmp(operation, "vehicle-info"))
        status = get_gateway_vehicle_info(api_token, vehicle_id);
    else if (!strcmp(operation, "vehicle-track"))
        status = get_gateway_vehicle_track(api_token, vehicle_id);
    else if (!strcmp(operation, "vehicles"))
        status = list_gateway_vehicles(api_token, connection);
    else if (!strcmp(operation, "vehicle-locations"))
        status = get_gateway_vehicle_locations(api_token, connection);
    else
        status = resync_gateway_vehicles(api_token, connection);
    if (status)
        fprintf(stderr, "Gateway request failed (SDK error %d).\n", status);
    else if (one_connection)
        puts(getJSONResponse() ? "Connection found." : "Connection not found.");
    else if (connection_vendor)
        puts("Vendor details received for the connection.");
    else if (list_errors) {
        json_object *items = NULL;
        if (json_object_object_get_ex(getJSONResponse(), "data", &items) && json_object_is_type(items, json_type_array))
            printf("Errors on page 1: %zu\n", json_object_array_length(items));
        else {
            fputs("Expected a data array in the error history.\n", stderr);
            status = ERR_JSON;
        }
    } else if (json_object_is_type(getJSONResponse(), json_type_array)) {
        printf("Records returned: %zu\n", json_object_array_length(getJSONResponse()));
    } else
        puts("Gateway response received.");
    cleanUp();
    return status ? EXIT_FAILURE : EXIT_SUCCESS;
}

int main(int argc, char **argv)
{
    if (argc == 2 && (!strcmp(argv[1], "accounts") || !strcmp(argv[1], "errors") ||
                      !strcmp(argv[1], "connection") || !strcmp(argv[1], "connection-vendor") ||
                      !strcmp(argv[1], "info-vehicles") || !strcmp(argv[1], "vehicles") ||
                      !strcmp(argv[1], "vehicle-locations") || !strcmp(argv[1], "resync-vehicles")))
        return gateway_command(argv[1], NULL);
    if (argc == 3 && *argv[2] && (!strcmp(argv[1], "vehicle-info") || !strcmp(argv[1], "vehicle-track")))
        return gateway_command(argv[1], argv[2]);
    int registration = argc == 3 && !strcmp(argv[1], "register-member");
    int vendor_registration = argc == 4 && !strcmp(argv[1], "register-vendor") &&
                              (!strcmp(argv[3], "virtual") || !strcmp(argv[3], "standard"));
    int create = argc == 2 && !strcmp(argv[1], "create");
    int update = argc == 2 && !strcmp(argv[1], "update");
    int remove = argc == 2 && !strcmp(argv[1], "delete");
    int list = argc == 2 && !strcmp(argv[1], "list-v5");
    int sync = argc == 2 && !strcmp(argv[1], "sync-pending");
    if (!(registration || vendor_registration || create || update || remove || list || sync)) {
        fputs("TelematicsGateway register-member MEMBER_ID | create | update | delete | list-v5 | sync-pending\n"
              "                 register-vendor MEMBER_ID virtual|standard\n"
              "                 accounts | connection | connection-vendor | errors | vehicles | vehicle-locations | resync-vehicles\n"
              "                 info-vehicles | vehicle-info VEHICLE_ID | vehicle-track VEHICLE_ID\n", stderr);
        return EXIT_FAILURE;
    }

    char empty_key[] = "";
    int needs_key = registration || vendor_registration || list || sync;
    char *key = needs_key ? getenv("ROUTE4ME_API_KEY") : empty_key;
    const char *api_token = getenv("ROUTE4ME_API_TOKEN");
    const char *connection_token = getenv("ROUTE4ME_CONNECTION_TOKEN");
    const char *body = getenv(sync ? "ROUTE4ME_VEHICLE_JSON" : "ROUTE4ME_CONNECTION_JSON");
    int64_t member_id = 0;
    if (registration || vendor_registration) {
        char *end;
        errno = 0;
        intmax_t parsed = strtoimax(argv[2], &end, 10);
        if (errno || *end || parsed < 1 || parsed > INT64_MAX) {
            fputs("Supply a positive member ID.\n", stderr);
            return EXIT_FAILURE;
        }
        member_id = (int64_t)parsed;
    }
    if (needs_key) {
        if (!key || !*key || strlen(key) >= 100) {
            fputs("Set ROUTE4ME_API_KEY to a nonempty key shorter than 100 bytes.\n", stderr);
            return EXIT_FAILURE;
        }
        if (sync && (!body || !*body)) {
            fputs("Set ROUTE4ME_VEHICLE_JSON to the pending vehicle's sync payload.\n", stderr);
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
    else if (vendor_registration)
        status = register_telematics_vendor_account(member_id, !strcmp(argv[3], "virtual"));
    else if (list)
        status = list_telematics_connections_v5(1, 10, connection_token);
    else if (sync)
        status = sync_pending_vehicle_v5(body);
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
