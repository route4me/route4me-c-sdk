#include <route4me.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int execute_at(const char *auth, const char *id, const char *lat, const char *lng)
{
    if (strcmp(auth, "query-key") && strcmp(auth, "bearer"))
        return ERR_PARAM;
    char *end;
    errno = 0;
    double latitude = strtod(lat, &end);
    if (errno || end == lat || *end)
        return ERR_PARAM;
    double longitude = strtod(lng, &end);
    if (errno || end == lng || *end)
        return ERR_PARAM;
    return execute_vehicle_order_at_v5(!strcmp(auth, "bearer") ? VEHICLE_ORDER_BEARER : VEHICLE_ORDER_QUERY_KEY,
                                       id, latitude, longitude);
}

static int submit_bulk_action(const char *action, int count, char **args)
{
    json_object *ids = NULL;
    if (count > 1 && !strcmp(args[0], "--ids")) {
        ids = json_object_new_array_ext(count - 1);
        if (!ids)
            return ERR_CURL;
        for (int i = 1; i < count; ++i) {
            json_object *id = json_object_new_string(args[i]);
            if (!id || json_object_array_add(ids, id) != 0) {
                json_object_put(id);
                json_object_put(ids);
                return ERR_CURL;
            }
        }
    } else if (count != 1 || strcmp(args[0], "--unfiltered")) {
        return ERR_PARAM;
    }
    int result = ERR_PARAM;
    if (!strcmp(action, "bulk-activate"))
        result = bulk_activate_vehicles_v5(ids);
    else if (!strcmp(action, "bulk-activate-query"))
        result = activate_vehicles_query_v5(ids);
    else if (!strcmp(action, "bulk-activate-json"))
        result = activate_vehicles_json_v5(ids);
    else if (!strcmp(action, "bulk-deactivate"))
        result = bulk_deactivate_vehicles_v5(ids);
    else if (!strcmp(action, "bulk-delete"))
        result = bulk_delete_vehicles_v5(ids);
    else if (!strcmp(action, "bulk-restore"))
        result = bulk_restore_vehicles_v5(ids);
    else if (!strcmp(action, "bulk-deactivate-query"))
        result = deactivate_vehicles_query_v5(ids);
    else if (!strcmp(action, "bulk-deactivate-json"))
        result = deactivate_vehicles_json_v5(ids);
    else if (!strcmp(action, "bulk-delete-query"))
        result = delete_vehicles_query_v5(ids);
    else if (!strcmp(action, "bulk-delete-json"))
        result = delete_vehicles_json_v5(ids);
    else if (!strcmp(action, "bulk-restore-query"))
        result = restore_vehicles_query_v5(ids);
    else if (!strcmp(action, "bulk-restore-json"))
        result = restore_vehicles_json_v5(ids);
    json_object_put(ids);
    return result;
}

int main(int argc, char **argv)
{
    char *key = getenv("ROUTE4ME_API_KEY");
    if (!key || !*key || strlen(key) >= 100) {
        fputs("Set ROUTE4ME_API_KEY to a nonempty key shorter than 100 bytes.\n", stderr);
        return EXIT_FAILURE;
    }

    init(key, 0);
    int result = ERR_PARAM;
    if (argc == 3 && !strcmp(argv[1], "create"))
        result = create_vehicle_v5(argv[2]);
    else if (argc == 3 && !strcmp(argv[1], "legacy-create"))
        result = create_legacy_vehicle(argv[2]);
    else if (argc == 3 && !strcmp(argv[1], "create-v4"))
        result = create_vehicle_v4(argv[2]);
    else if (argc == 3 && !strcmp(argv[1], "legacy-get"))
        result = get_legacy_vehicle(argv[2]);
    else if (argc == 4 && !strcmp(argv[1], "legacy-update"))
        result = update_legacy_vehicle(argv[2], argv[3]);
    else if (argc == 3 && !strcmp(argv[1], "legacy-delete"))
        result = delete_legacy_vehicle(argv[2]);
    else if (argc == 3 && !strcmp(argv[1], "get"))
        result = get_vehicle_v5(argv[2]);
    else if (argc == 4 && !strcmp(argv[1], "update"))
        result = update_vehicle_v5(argv[2], argv[3]);
    else if (argc == 3 && !strcmp(argv[1], "delete"))
        result = delete_vehicle_v5(argv[2]);
    else if (argc == 3 && !strcmp(argv[1], "search"))
        result = search_vehicles_v5(argv[2]);
    else if (argc == 3 && !strcmp(argv[1], "assign-member"))
        result = assign_vehicle_to_member_v5(argv[2]);
    else if (argc == 4 && !strcmp(argv[1], "assign-route-v4"))
        result = assign_vehicle_to_route_v4(argv[2], argv[3]);
    else if (argc == 3 && !strcmp(argv[1], "bulk-update"))
        result = bulk_update_vehicles_v5(argv[2]);
    else if (argc == 3 && !strcmp(argv[1], "execute"))
        result = execute_vehicle_order_v5(argv[2]);
    else if (argc == 6 && !strcmp(argv[1], "execute-at"))
        result = execute_at(argv[2], argv[3], argv[4], argv[5]);
    else if (argc >= 3 && !strncmp(argv[1], "bulk-", 5))
        result = submit_bulk_action(argv[1], argc - 2, argv + 2);

    if (result == ERR_PARAM)
        fputs("Usage: VehicleOperations create JSON | get ID | update ID JSON | delete ID\n"
              "       VehicleOperations legacy-create JSON | legacy-get ID | legacy-delete ID\n"
              "       VehicleOperations create-v4 '{\"vehicle_name\":\"Van\",\"vehicle_alias\":\"Van\"}'\n"
              "       VehicleOperations legacy-update ID VEHICLE_JSON\n"
              "       VehicleOperations search JSON | assign-member JSON\n"
              "       VehicleOperations assign-route-v4 ROUTE_ID VEHICLE_ID\n"
              "       VehicleOperations bulk-update VEHICLES_JSON | execute ORDER_JSON\n"
              "       VehicleOperations execute-at query-key|bearer VEHICLE_ID LAT LNG\n"
              "       VehicleOperations bulk-activate|bulk-deactivate|bulk-delete|bulk-restore --ids ID [ID ...]\n"
              "       VehicleOperations bulk-{activate,deactivate,delete,restore}-{query,json} --ids ID [ID ...]\n"
              "       VehicleOperations bulk-activate|bulk-deactivate|bulk-restore --unfiltered\n", stderr);
    else if (result)
        fprintf(stderr, "Vehicle request failed (SDK error %d).\n", result);
    else if (getRawResponse())
        puts(getRawResponse());
    cleanUp();
    return result ? EXIT_FAILURE : EXIT_SUCCESS;
}
