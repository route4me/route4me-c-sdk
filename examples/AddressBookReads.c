#include <route4me.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
    char *key = getenv("ROUTE4ME_API_KEY");
    if (!key || !*key || strlen(key) >= 100) {
        fputs("Set ROUTE4ME_API_KEY to a nonempty key shorter than 100 bytes.\n", stderr);
        return EXIT_FAILURE;
    }
    init(key, 0);
    int result = ERR_PARAM;
    if (argc == 2 && !strcmp(argv[1], "fields"))
        result = get_address_custom_fields_v5();
    else if ((argc == 2 || argc == 3) && !strcmp(argv[1], "locations-v4")) {
        const int offset = 0, limit = 25;
        const struct AddressBookLocationQuery options = {
            .address_ids = argc == 3 ? argv[2] : NULL, .offset = &offset, .limit = &limit,
            .fields = "address_id,address_alias"
        };
        result = get_address_book_locations_v4(&options);
    }
    else if (argc == 2 && !strcmp(argv[1], "depots"))
        result = get_address_book_depots_v5();
    else if ((argc == 2 || argc == 3) && !strcmp(argv[1], "page")) {
        const uint32_t first = 1, size = 25;
        const struct AddressBookPageQuery page = {
            .page = &first, .per_page = &size, .query = argc == 3 ? argv[2] : NULL
        };
        result = get_address_book_page_v5(&page);
    }
    else if (argc == 3 && !strcmp(argv[1], "search-index"))
        result = search_address_book_index_v5(argv[2]);
    else if (argc == 3 && !strcmp(argv[1], "search-page"))
        result = search_address_book_page_v5(argv[2]);
    else if (argc == 3 && !strcmp(argv[1], "by-ids"))
        result = get_address_book_contacts_by_ids_v5(argv[2]);
    else if ((argc == 2 || argc == 3) && !strcmp(argv[1], "index")) {
        const int offset = 0, limit = 25;
        const struct AddressBookIndexQuery page = {
            .offset = &offset, .limit = &limit, .display = "all",
            .fields = "address_id,address_alias", .query = argc == 3 ? argv[2] : NULL
        };
        result = get_address_book_index_v5(&page);
    }
    else if (argc == 3 && !strcmp(argv[1], "job"))
        result = get_address_job_result_v5(argv[2]);
    else if (argc >= 2 && argc <= 4 && !strcmp(argv[1], "clusters"))
        result = get_address_clusters_v5(argc >= 3 ? argv[2] : NULL, argc == 4 ? argv[3] : NULL);
    else if (argc == 3 && !strcmp(argv[1], "clusters-json"))
        result = query_address_clusters_v5(argv[2]);
    else if (argc == 3 && !strcmp(argv[1], "batch-create"))
        result = batch_create_address_book_contacts_v5(argv[2]);
    else if (argc == 3 && !strcmp(argv[1], "batch-update"))
        result = batch_update_address_book_contacts_v5(argv[2]);
    else if (argc == 3 && !strcmp(argv[1], "export-by-area-ids"))
        result = export_address_book_by_area_ids_v5(argv[2]);
    else if (argc == 3 && !strcmp(argv[1], "export-by-areas"))
        result = export_address_book_by_areas_v5(argv[2]);

    if (result == ERR_PARAM)
        fputs("Usage: AddressBookReads locations-v4 [COMMA_SEPARATED_IDS] (first 25 locations)\n"
              "       AddressBookReads fields | job JOB_ID | clusters [DISPLAY [QUERY]] | clusters-json JSON\n"
              "       AddressBookReads depots | index [SEARCH] (first 25 addresses)\n"
              "       AddressBookReads page [SEARCH] | search-index JSON | search-page JSON | by-ids JSON\n"
              "       AddressBookReads batch-create CREATE_JSON | batch-update UPDATE_JSON\n"
              "       AddressBookReads export-by-area-ids JSON | export-by-areas JSON\n"
              "Use a data array for creation, or address_ids and shared changes for updates.\n", stderr);
    else if (result)
        fprintf(stderr, "Address book request failed (SDK error %d).\n", result);
    else if (getRawResponse())
        puts(getRawResponse());
    cleanUp();
    return result ? EXIT_FAILURE : EXIT_SUCCESS;
}
