#include <route4me.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
    enum PodWorkflowAuth auth = POD_WORKFLOW_BEARER;
    if (argc > 1 && !strcmp(argv[1], "--query-key")) {
        auth = POD_WORKFLOW_QUERY_KEY;
        --argc;
        ++argv;
    }
    int list = (argc == 2 || argc == 3) && !strcmp(argv[1], "list");
    int get = argc == 3 && !strcmp(argv[1], "get");
    int create = argc == 3 && !strcmp(argv[1], "create");
    int update = argc == 4 && !strcmp(argv[1], "update");
    int remove = argc == 3 && !strcmp(argv[1], "delete");
    if (!(list || get || create || update || remove)) {
        fputs("Usage: PodWorkflows [--query-key] list [CURSOR] | get GUID | create WORKFLOW.json\n"
              "       PodWorkflows [--query-key] update GUID WORKFLOW.json | delete GUID\n", stderr);
        return EXIT_FAILURE;
    }
    char *key = getenv("ROUTE4ME_API_KEY");
    if (!key || !*key || strlen(key) >= 100) {
        fputs("Set ROUTE4ME_API_KEY to a nonempty key shorter than 100 bytes.\n", stderr);
        return EXIT_FAILURE;
    }
    char *body = NULL;
    if ((create || update) && deserialize(argv[argc - 1], &body)) {
        fputs("Could not read the workflow JSON file.\n", stderr);
        return EXIT_FAILURE;
    }

    init(key, 0);
    int result;
    if (list) {
        struct PodWorkflowListQuery query = {0};
        query.per_page = 25;
        query.cursor = argc == 3 ? argv[2] : NULL;
        result = list_pod_workflows_v5(auth, &query);
    } else if (get) {
        result = get_pod_workflow_v5(auth, argv[2]);
    } else if (create) {
        result = create_pod_workflow_v5(auth, body);
    } else if (update) {
        result = update_pod_workflow_v5(auth, argv[2], body);
    } else {
        result = delete_pod_workflow_v5(auth, argv[2]);
    }
    free(body);

    if (result) {
        fprintf(stderr, "Workflow request failed (SDK error %d).\n", result);
    } else if (list) {
        json_object *data = NULL;
        json_object_object_get_ex(getJSONResponse(), "data", &data);
        printf("Workflows returned: %zu\n", json_object_array_length(data));
        json_object *cursor = NULL;
        if (json_object_object_get_ex(getJSONResponse(), "next_page_cursor", &cursor) &&
            json_object_is_type(cursor, json_type_string))
            printf("Next cursor: %s\n", json_object_get_string(cursor));
    } else if (remove) {
        json_object *status = NULL;
        if (json_object_object_get_ex(getJSONResponse(), "status", &status) &&
            json_object_is_type(status, json_type_boolean) && !json_object_get_boolean(status)) {
            fputs("The service declined the deletion.\n", stderr);
            result = 1;
        } else {
            puts("Workflow deletion acknowledged.");
        }
    } else {
        json_object *data = NULL, *guid = NULL;
        if (json_object_object_get_ex(getJSONResponse(), "data", &data) &&
            json_object_object_get_ex(data, "workflow_guid", &guid) && json_object_is_type(guid, json_type_string))
            printf("Workflow GUID: %s\n", json_object_get_string(guid));
        else
            puts("Workflow response received.");
    }
    cleanUp();
    return result ? EXIT_FAILURE : EXIT_SUCCESS;
}
