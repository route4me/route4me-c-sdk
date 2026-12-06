#include <route4me.h>
#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int page_number(const char *text, int64_t *result)
{
    char *end;
    errno = 0;
    intmax_t value = strtoimax(text, &end, 10);
    if (end == text || *end || errno == ERANGE || value < INT64_MIN || value > INT64_MAX)
        return 0;
    *result = (int64_t)value;
    return 1;
}

int main(int argc, char **argv)
{
    int list = (argc == 3 || argc == 5) && !strcmp(argv[1], "list");
    int create = argc == 4 && !strcmp(argv[1], "create") && *argv[3];
    if ((!list && !create) || (strcmp(argv[2], "token") && strcmp(argv[2], "key"))) {
        fputs("Usage: OaApiKeys list token|key [OFFSET LIMIT]\n"
              "       OaApiKeys create token|key USER_ID\n", stderr);
        return EXIT_FAILURE;
    }
    int64_t offset = 0, limit = 0;
    if (list && argc == 5 && (!page_number(argv[3], &offset) || !page_number(argv[4], &limit))) {
        fputs("OFFSET and LIMIT must be signed 64-bit integers.\n", stderr);
        return EXIT_FAILURE;
    }
    enum OaApiKeyAuth auth = !strcmp(argv[2], "key") ? OA_API_KEY_QUERY : OA_API_KEY_SESSION_TOKEN;
    char *key = auth == OA_API_KEY_QUERY ? getenv("ROUTE4ME_API_KEY") : "";
    const char *token = auth == OA_API_KEY_SESSION_TOKEN ? getenv("ROUTE4ME_OA_SESSION_TOKEN") : NULL;
    if ((auth == OA_API_KEY_QUERY && (!key || !*key || strlen(key) >= 100)) ||
        (auth == OA_API_KEY_SESSION_TOKEN && (!token || !*token))) {
        fputs("Supply the selected credential in ROUTE4ME_API_KEY (under 100 bytes) or ROUTE4ME_OA_SESSION_TOKEN.\n", stderr);
        return EXIT_FAILURE;
    }
    init(key, 0);
    int result = ERR_CURL;
    if (list) {
        result = list_oa_api_keys(auth, token, argc == 5 ? &offset : NULL, argc == 5 ? &limit : NULL);
    } else {
        json_object *fields = json_object_new_object(), *id = json_object_new_string(argv[3]);
        if (fields && id && json_object_object_add(fields, "user_id", id) == 0)
            result = create_oa_api_key(auth, token, json_object_to_json_string_ext(fields, JSON_C_TO_STRING_PLAIN));
        else
            json_object_put(id);
        json_object_put(fields);
    }
    if (result)
        fprintf(stderr, "OA API key operation failed (SDK error %d).\n", result);
    else if (create)
        puts("API key created.");
    else {
        json_object *data = NULL;
        json_object_object_get_ex(getJSONResponse(), "data", &data);
        printf("%zu API key records returned.\n", json_object_array_length(data));
    }
    cleanUp();
    return result ? EXIT_FAILURE : EXIT_SUCCESS;
}
