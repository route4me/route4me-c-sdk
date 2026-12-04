#include <route4me.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int delete_contacts(int count, char **ids)
{
    json_object *values = json_object_new_array_ext(count);
    if (!values)
        return ERR_CURL;
    for (int i = 0; i < count; ++i) {
        json_object *id = json_object_new_string(ids[i]);
        if (!id || json_object_array_add(values, id) != 0) {
            json_object_put(id);
            json_object_put(values);
            return ERR_CURL;
        }
    }
    int result = remove_address_book_contacts_v4(values);
    json_object_put(values);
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
    if (argc == 2 && !strcmp(argv[1], "contacts"))
        result = get_all_address_book_contacts(NULL);
    else if (argc >= 3 && !strcmp(argv[1], "delete-contacts"))
        result = delete_contacts(argc - 2, argv + 2);
    else if (argc == 2 && !strcmp(argv[1], "list"))
        result = list_address_book_groups(NULL);
    else if (argc == 2 && !strcmp(argv[1], "list-v5"))
        result = list_address_book_groups_v5();
    else if (argc == 3 && !strcmp(argv[1], "filter-v5"))
        result = filter_addresses_by_group_rules_v5(argv[2]);
    else if (argc == 3 && !strcmp(argv[1], "get"))
        result = get_address_book_group(argv[2]);
    else if (argc == 3 && !strcmp(argv[1], "search-contacts"))
        result = search_address_book_group_contacts(argv[2]);
    else if ((argc == 3 || argc == 4) && !strcmp(argv[1], "search-v4")) {
        char *filters = NULL;
        result = deserialize(argv[2], &filters);
        if (!result)
            result = search_address_book_groups_v4(filters, argc == 4 ? argv[3] : NULL);
        free(filters);
    }
    else if (argc == 3 && !strcmp(argv[1], "create"))
        result = create_address_book_group(argv[2]);
    else if (argc == 3 && !strcmp(argv[1], "update"))
        result = update_address_book_group(argv[2]);
    else if (argc == 3 && !strcmp(argv[1], "delete"))
        result = remove_address_book_group(argv[2]);

    if (result == ERR_PARAM)
        fputs("Usage: AddressBookGroups contacts | list | get GROUP_ID\n"
              "       AddressBookGroups list-v5 | filter-v5 FILTER_JSON\n"
              "       AddressBookGroups search-v4 FILTER_JSON_FILE [APP_VERSION]\n"
              "       AddressBookGroups delete-contacts CONTACT_ID [CONTACT_ID ...]\n"
              "       AddressBookGroups search-contacts '{\"group_id\":\"7\",\"fields\":[\"address_id\"]}'\n"
              "       AddressBookGroups create GROUP_JSON | update GROUP_JSON | delete GROUP_ID\n"
              "Include group_id in the JSON object for an update.\n", stderr);
    else if (result)
        fprintf(stderr, "Address book request failed (SDK error %d).\n", result);
    else if (getRawResponse())
        puts(getRawResponse());
    cleanUp();
    return result == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
