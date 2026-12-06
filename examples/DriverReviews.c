#include <route4me.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int usage(void)
{
    fputs("Usage: DriverReviews key|bearer list [TRACKING_NUMBER]\n"
          "       DriverReviews key|bearer get RATING_ID\n"
          "       DriverReviews key|bearer create REVIEW.json\n"
          "       DriverReviews key|bearer put|patch RATING_ID REVIEW.json\n"
          "       DriverReviews key settings TRACKING_NUMBER | key member-settings\n"
          "       DriverReviews key upload-settings SETTINGS.json\n"
          "Example settings JSON: {\"question\":\"How was delivery?\",\"logo_background_color\":\"#ffffff\"}\n"
          "Example create JSON: {\"tracking_number\":\"YOUR_TRACKING_NUMBER\","
          "\"review\":\"Delivered on time\",\"rating\":5}\n", stderr);
    return EXIT_FAILURE;
}

int main(int argc, char **argv)
{
    if (argc < 3)
        return usage();
    enum DriverReviewAuth auth;
    if (!strcmp(argv[1], "key"))
        auth = DRIVER_REVIEW_QUERY_KEY;
    else if (!strcmp(argv[1], "bearer"))
        auth = DRIVER_REVIEW_BEARER;
    else
        return usage();

    const char *command = argv[2];
    int list = !strcmp(command, "list") && (argc == 3 || argc == 4);
    int get = !strcmp(command, "get") && argc == 4;
    int create = !strcmp(command, "create") && argc == 4;
    int put = !strcmp(command, "put") && argc == 5;
    int patch = !strcmp(command, "patch") && argc == 5;
    int settings = auth == DRIVER_REVIEW_QUERY_KEY && !strcmp(command, "settings") && argc == 4;
    int member_settings = auth == DRIVER_REVIEW_QUERY_KEY && !strcmp(command, "member-settings") && argc == 3;
    int upload = auth == DRIVER_REVIEW_QUERY_KEY && !strcmp(command, "upload-settings") && argc == 4;
    if (!list && !get && !create && !put && !patch && !settings && !member_settings && !upload)
        return usage();

    char *key = getenv("ROUTE4ME_API_KEY");
    if (!key || !*key || strlen(key) >= 100) {
        fputs("Set ROUTE4ME_API_KEY to a nonempty key shorter than 100 bytes.\n", stderr);
        return EXIT_FAILURE;
    }
    char *payload = NULL;
    if ((create || put || patch || upload) && deserialize(argv[argc - 1], &payload) != 0) {
        fputs("Could not read the JSON file.\n", stderr);
        return EXIT_FAILURE;
    }

    init(key, 0);
    int result;
    long http_status = 0;
    if (list) {
        struct DriverReviewQuery query = {
            .tracking_number = argc == 4 ? argv[3] : NULL,
            .page = 1,
            .per_page = 20
        };
        result = list_driver_reviews_v5(auth, &query);
    } else if (get) {
        result = get_driver_review_v5(auth, argv[3]);
    } else if (create) {
        result = create_driver_review_v5(auth, payload);
    } else if (put || patch) {
        result = update_driver_review_v5(auth, argv[3], put ? REQ_PUT : REQ_PATCH, payload);
    } else if (settings) {
        result = get_driver_review_settings_v5(argv[3]);
    } else if (upload) {
        result = upload_driver_review_settings_v5(payload, &http_status);
    } else {
        result = get_member_driver_review_settings_v5();
    }

    if (upload && (result == 0 || result == ERR_API)) {
        json_object *status = NULL, *messages = NULL;
        json_object *ack = getJSONResponse();
        json_object_object_get_ex(ack, "status", &status);
        json_object_object_get_ex(ack, "messages", &messages);
        printf("HTTP %ld, settings status %s, %zu validation fields\n", http_status,
               status ? (json_object_get_boolean(status) ? "true" : "false") : "unspecified",
               messages ? (size_t)json_object_object_length(messages) : (size_t)0);
    } else if (result)
        fprintf(stderr, "Driver review request failed (SDK error %d).\n", result);
    else if (getRawResponse())
        puts(getRawResponse());
    cleanUp();
    free(payload);
    return result ? EXIT_FAILURE : EXIT_SUCCESS;
}
