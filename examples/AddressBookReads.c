#include <route4me.h>
#include <errno.h>
#include <inttypes.h>
#include <limits.h>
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

static int remove_contacts(int count, char **values)
{
    json_object *ids = json_object_new_array_ext(count);
    if (!ids)
        return ERR_CURL;
    int result = ERR_PARAM;
    for (int i = 0; i < count; ++i) {
        int64_t value;
        if (!positive_id(values[i], &value))
            goto done;
        json_object *id = json_object_new_int64(value);
        if (!id || json_object_array_add(ids, id)) {
            json_object_put(id);
            result = ERR_CURL;
            goto done;
        }
    }
    size_t confirmed;
    result = fast_remove_address_book_contacts_v5(ids, 0, 0, &confirmed);
    printf("IDs in confirmed batches: %zu\n", confirmed);
done:
    json_object_put(ids);
    return result;
}

static int page_value(const char *text, int *out)
{
    char *end;
    errno = 0;
    long value = strtol(text, &end, 10);
    if (end == text || *end || errno == ERANGE || value < 0 || value > INT_MAX)
        return 0;
    *out = (int)value;
    return 1;
}

static int submit_job(const char *operation, const char *authentication, const char *body)
{
    static const struct { const char *name; enum AddressBookJobOperation value; } operations[] = {
        {"export-ids", ADDRESS_BOOK_EXPORT_IDS}, {"export-area-ids", ADDRESS_BOOK_EXPORT_AREA_IDS},
        {"export-areas", ADDRESS_BOOK_EXPORT_AREAS}, {"update-areas", ADDRESS_BOOK_UPDATE_AREAS}
    };
    if (strcmp(authentication, "key") && strcmp(authentication, "bearer"))
        return ERR_PARAM;
    enum AddressJobAuth auth = !strcmp(authentication, "key") ? ADDRESS_JOB_QUERY_KEY : ADDRESS_JOB_BEARER;
    for (size_t i = 0; i < sizeof(operations) / sizeof(operations[0]); ++i) {
        if (strcmp(operation, operations[i].name))
            continue;
        struct AddressBookJobResult job;
        int result = submit_address_book_job_v5(operations[i].value, auth, body, &job);
        if (job.http_status)
            fprintf(stderr, "HTTP %ld\n", job.http_status);
        if (job.location)
            fprintf(stderr, "Location: %s\n", job.location);
        return result;
    }
    return ERR_PARAM;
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
    long http_status = 0;
    int64_t id;
    if (argc == 2 && !strcmp(argv[1], "fields"))
        result = get_address_custom_fields_v5();
    else if (argc == 3 && !strcmp(argv[1], "create-v4") && *argv[2])
        result = add_address_book_contact(argv[2]);
    else if (argc == 3 && !strcmp(argv[1], "get-v4") && *argv[2])
        result = get_address_book_contacts(argv[2]);
    else if (argc == 3 && !strcmp(argv[1], "get-v5") && positive_id(argv[2], &id))
        result = get_address_book_contact_v5(id);
    else if (argc == 3 && !strcmp(argv[1], "delete-v4") && *argv[2])
        result = remove_address_book_contact(argv[2]);
    else if (argc == 3 && !strcmp(argv[1], "update-v4"))
        result = update_address_book_contact(NULL, argv[2]);
    else if (argc == 4 && !strcmp(argv[1], "update-v4") && *argv[2] && *argv[3])
        result = update_address_book_contact(argv[2], argv[3]);
    else if (argc == 3 && !strcmp(argv[1], "search-v4"))
        result = get_address_book_by_text(argv[2], NULL);
    else if (argc == 5 && !strcmp(argv[1], "search-v4")) {
        struct Limit page;
        if (page_value(argv[3], &page.offset) && page_value(argv[4], &page.limit))
            result = get_address_book_by_text(argv[2], &page);
    }
    else if (argc == 3 && !strcmp(argv[1], "customers"))
        result = list_customers_v5(argv[2]);
    else if ((argc == 2 || argc == 3) && !strcmp(argv[1], "customer-contacts-v4")) {
        const struct CustomerContactQueryV4 options = {.limit = 25, .query = argc == 3 ? argv[2] : NULL};
        result = list_customer_contacts_v4(&options);
    }
    else if (argc == 3 && !strcmp(argv[1], "save-geocoded"))
        result = save_geocoded_addresses(argv[2]);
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
    else if (argc == 3 && !strcmp(argv[1], "by-ids-bearer"))
        result = get_address_book_contacts_by_ids_bearer_v5(argv[2]);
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
    else if (argc == 4 && (!strcmp(argv[1], "job-status") || !strcmp(argv[1], "job-result")) &&
             (!strcmp(argv[2], "key") || !strcmp(argv[2], "bearer"))) {
        enum AddressJobAuth auth = !strcmp(argv[2], "key") ? ADDRESS_JOB_QUERY_KEY : ADDRESS_JOB_BEARER;
        result = !strcmp(argv[1], "job-status") ? get_address_job_status_v5(auth, argv[3], &http_status) :
                 get_address_job_result_with_status_v5(auth, argv[3], &http_status);
        if (http_status)
            fprintf(stderr, "HTTP %ld\n", http_status);
    }
    else if (argc >= 2 && argc <= 4 && !strcmp(argv[1], "clusters"))
        result = get_address_clusters_v5(argc >= 3 ? argv[2] : NULL, argc == 4 ? argv[3] : NULL);
    else if (argc == 3 && !strcmp(argv[1], "clusters-json"))
        result = query_address_clusters_v5(argv[2]);
    else if (argc == 3 && !strcmp(argv[1], "add-address"))
        result = add_address_book_contact_v5(argv[2]);
    else if (argc == 3 && !strcmp(argv[1], "batch-create"))
        result = batch_create_address_book_contacts_v5(argv[2]);
    else if (argc == 3 && !strcmp(argv[1], "batch-update"))
        result = batch_update_address_book_contacts_v5(argv[2]);
    else if (argc >= 3 && !strcmp(argv[1], "batch-remove"))
        result = remove_contacts(argc - 2, argv + 2);
    else if (argc == 4 && !strcmp(argv[1], "add-for-member-v4") && positive_id(argv[2], &id))
        result = add_address_book_contact_for_member_v4(id, argv[3]);
    else if (argc == 4 && !strcmp(argv[1], "update-address") && positive_id(argv[2], &id))
        result = update_address_book_contact_v5(id, argv[3]);
    else if (argc == 3 && !strcmp(argv[1], "remove-by-areas"))
        result = remove_address_book_contacts_by_areas_v5(argv[2]);
    else if (argc == 3 && !strcmp(argv[1], "export-by-area-ids"))
        result = export_address_book_by_area_ids_v5(argv[2]);
    else if (argc == 5 && !strcmp(argv[1], "submit"))
        result = submit_job(argv[2], argv[3], argv[4]);
    else if (argc == 3 && !strcmp(argv[1], "export-by-areas"))
        result = export_address_book_by_areas_v5(argv[2]);

    if (result == ERR_PARAM)
        fputs("Usage: AddressBookReads locations-v4 [COMMA_SEPARATED_IDS] (first 25 locations)\n"
              "       AddressBookReads create-v4 CONTACT_JSON | get-v4 ID | get-v5 ID | delete-v4 ID\n"
              "       AddressBookReads update-v4 [ID] CONTACT_JSON (include address_id in JSON when omitting ID)\n"
              "       AddressBookReads search-v4 QUERY [OFFSET LIMIT]\n"
              "       V4 IDs and search terms accept existing URL escapes (use %2B for a literal plus).\n"
              "       AddressBookReads customers '{\"page\":1,\"per_page\":20}' | customer-contacts-v4 [SEARCH]\n"
              "       AddressBookReads fields | job JOB_ID | clusters [DISPLAY [QUERY]] | clusters-json JSON\n"
              "       AddressBookReads job-status|job-result key|bearer JOB_ID\n"
              "       AddressBookReads save-geocoded TEMPORARY_OPTIMIZATION_ID\n"
              "       AddressBookReads by-ids-bearer '{\"address_ids\":[12,42]}'\n"
              "       AddressBookReads depots | index [SEARCH] (first 25 addresses)\n"
              "       AddressBookReads page [SEARCH] | search-index JSON | search-page JSON | by-ids JSON\n"
              "       AddressBookReads add-address CONTACT_JSON | batch-create CREATE_JSON | batch-update UPDATE_JSON\n"
              "       AddressBookReads batch-remove CONTACT_ID [CONTACT_ID ...]\n"
              "       AddressBookReads add-for-member-v4 MEMBER_ID JSON | update-address ADDRESS_ID JSON | remove-by-areas JSON\n"
              "       AddressBookReads export-by-area-ids JSON | export-by-areas JSON\n"
              "       AddressBookReads submit export-ids|export-area-ids|export-areas|update-areas key|bearer JSON\n"
              "For batch creation use a data array. For batch updates use address_ids and shared changes.\n", stderr);
    else if (result)
        fprintf(stderr, "Address book request failed (SDK error %d).\n", result);
    else if (getRawResponse())
        puts(getRawResponse());
    cleanUp();
    return result ? EXIT_FAILURE : EXIT_SUCCESS;
}
