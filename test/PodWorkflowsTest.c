#include <curl/curl.h>
#include <route4me.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#define WORKFLOWS "https://wh.route4me.com/modules/api/v5.0/workflows"
#define ITEM WORKFLOWS "/guid%20%2F%3F%25"
#define KEY "api_key=offline%2B%26"
#define FILTERS "per_page=2&cursor=next%2F%2B&search_query=Door%20%26%20Dock" \
                "&order_by%5B0%5D%5B0%5D=title&order_by%5B0%5D%5B1%5D=asc" \
                "&order_by%5B1%5D%5B0%5D=last_updated_timestamp&order_by%5B1%5D%5B1%5D=desc"
#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "POD workflow check failed at line %d: %s\n", __LINE__, #expr); \
    return 1; \
} } while (0)

static const char *expected_url, *expected_method, *expected_body, *reply;
static const char *url, *method, *body;
static enum PodWorkflowAuth expected_auth;
static long status;
static struct curl_slist *headers;
static curl_write_callback writer;
static void *writer_data;
static int mismatch, transfers;

static void expect(enum PodWorkflowAuth auth, const char *endpoint, const char *verb,
                   const char *payload, long code, const char *response)
{
    expected_auth = auth;
    expected_url = endpoint;
    expected_method = verb;
    expected_body = payload;
    status = code;
    reply = response;
    url = body = NULL;
    method = "GET";
    writer = NULL;
    writer_data = NULL;
    mismatch = transfers = 0;
}

CURLcode __wrap_curl_easy_setopt(CURL *handle, CURLoption option, ...)
{
    (void)handle;
    va_list args;
    va_start(args, option);
    switch (option) {
        case CURLOPT_URL: url = va_arg(args, const char *); break;
        case CURLOPT_CUSTOMREQUEST: method = va_arg(args, const char *); break;
        case CURLOPT_POST: if (va_arg(args, long)) method = "POST"; break;
        case CURLOPT_POSTFIELDS: body = va_arg(args, const char *); break;
        case CURLOPT_HTTPHEADER: headers = va_arg(args, struct curl_slist *); break;
        case CURLOPT_WRITEFUNCTION: writer = va_arg(args, curl_write_callback); break;
        case CURLOPT_WRITEDATA: writer_data = va_arg(args, void *); break;
        case CURLOPT_FOLLOWLOCATION: if (va_arg(args, long)) mismatch = 1; break;
        case CURLOPT_MIMEPOST: mismatch = 1; break;
        default: break;
    }
    va_end(args);
    return CURLE_OK;
}

CURLcode __wrap_curl_easy_getinfo(CURL *handle, CURLINFO info, ...)
{
    (void)handle;
    va_list args;
    va_start(args, info);
    switch (info) {
        case CURLINFO_RESPONSE_CODE: *va_arg(args, long *) = status; break;
        case CURLINFO_REDIRECT_URL: *va_arg(args, char **) = transfers == 1 && status == 303 ?
                                            "https://example.invalid/redirect" : NULL; break;
        default: va_end(args); return CURLE_UNKNOWN_OPTION;
    }
    va_end(args);
    return CURLE_OK;
}

CURLcode __wrap_curl_easy_perform(CURL *handle)
{
    (void)handle;
    ++transfers;
    if (!expected_url || !url || strcmp(expected_url, url) || !method || strcmp(expected_method, method) ||
        (expected_body ? !body || strcmp(expected_body, body) : body != NULL))
        mismatch = 1;
    int bearer = 0, accept = 0, content_type = 0;
    for (const struct curl_slist *p = headers; p; p = p->next) {
        if (!strcmp(p->data, "Accept: application/json")) ++accept;
        else if (!strcmp(p->data, "Authorization: Bearer offline+&")) ++bearer;
        else if (!strcmp(p->data, "Content-Type: application/json")) ++content_type;
        else mismatch = 1;
    }
    if (accept != 1 || bearer != (expected_auth == POD_WORKFLOW_BEARER) || content_type != (expected_body != NULL))
        mismatch = 1;
    size_t size = strlen(reply);
    return writer && writer((char *)reply, 1, size, writer_data) == size ? CURLE_OK : CURLE_WRITE_ERROR;
}

static int matched(void)
{
    return transfers == 1 && !mismatch && !headers;
}

static int check_profile(enum PodWorkflowAuth auth)
{
    const int bearer = auth == POD_WORKFLOW_BEARER;
    const char *collection = bearer ? WORKFLOWS : WORKFLOWS "?" KEY;
    const char *item = bearer ? ITEM : ITEM "?" KEY;
    const char *filtered = bearer ? WORKFLOWS "?" FILTERS : WORKFLOWS "?" KEY "&" FILTERS;
    const char *delete_body = bearer ? "{}" : NULL;
    const char guid[] = "guid /?%";
    const struct PodWorkflowSort sort[] = {{"title", "asc"}, {"last_updated_timestamp", "desc"}};
    const struct PodWorkflowListQuery query = {.per_page = 2, .cursor = "next/+", .search_query = "Door & Dock",
                                              .order_by = sort, .order_by_count = 2};
    const char page[] = "{\"data\":[{\"workflow_guid\":\"guid /?%\"}],\"next_page_cursor\":\"after\","
                        "\"total_items_count\":3}";
    const char record[] = "{\"data\":{\"workflow_guid\":\"guid /?%\",\"workflow_id\":\"photo\","
                          "\"done_actions\":[{\"type\":\"photo\"}]}}";
    const char create[] = "{ \"workflow_id\":\"photo\", \"title\":\"Dock receipt\", \"is_enabled\":true,"
                          " \"is_default\":false, \"done_actions\":[{\"type\":\"photo\",\"required\":true}],"
                          " \"failed_actions\":[] }\n";
    const char update[] = "{ \"title\":\"Updated receipt\", \"done_actions\":[], \"extra\":true }\n";
    json_object *data = NULL, *field = NULL;

    expect(auth, filtered, "GET", NULL, 200, page);
    CHECK(list_pod_workflows_v5(auth, &query) == 0 && matched());
    CHECK(getRawResponse() && !strcmp(getRawResponse(), page));
    CHECK(json_object_object_get_ex(getJSONResponse(), "data", &data) && json_object_is_type(data, json_type_array) &&
          json_object_array_length(data) == 1);
    CHECK(json_object_object_get_ex(getJSONResponse(), "next_page_cursor", &field) &&
          !strcmp(json_object_get_string(field), "after"));
    CHECK(json_object_object_get_ex(getJSONResponse(), "total_items_count", &field) && json_object_get_int(field) == 3);
    expect(auth, collection, "GET", NULL, 200, "{\"data\":[]}");
    CHECK(list_pod_workflows_v5(auth, NULL) == 0 && matched());
    const struct PodWorkflowListQuery sort_only = {.order_by = sort, .order_by_count = 1};
    const char *sort_url = bearer ? WORKFLOWS "?order_by%5B0%5D%5B0%5D=title&order_by%5B0%5D%5B1%5D=asc" :
        WORKFLOWS "?" KEY "&order_by%5B0%5D%5B0%5D=title&order_by%5B0%5D%5B1%5D=asc";
    expect(auth, sort_url, "GET", NULL, 200, "{\"data\":[]}");
    CHECK(list_pod_workflows_v5(auth, &sort_only) == 0 && matched());
    expect(auth, collection, "POST", create, 201, record);
    CHECK(create_pod_workflow_v5(auth, create) == 0 && matched());
    expect(auth, item, "GET", NULL, 200, record);
    CHECK(get_pod_workflow_v5(auth, guid) == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "data", &data) &&
          json_object_object_get_ex(data, "workflow_guid", &field) && !strcmp(json_object_get_string(field), guid));
    expect(auth, item, "PUT", update, 200, record);
    CHECK(update_pod_workflow_v5(auth, guid, update) == 0 && matched());
    expect(auth, item, "DELETE", delete_body, 200, "{\"status\":false}");
    CHECK(delete_pod_workflow_v5(auth, guid) == 0 && matched());
    CHECK(json_object_object_get_ex(getJSONResponse(), "status", &field) &&
          json_object_is_type(field, json_type_boolean) && !json_object_get_boolean(field));
    expect(auth, item, "DELETE", delete_body, 204, "");
    CHECK(delete_pod_workflow_v5(auth, guid) == 0 && matched() && !getJSONResponse() &&
          getRawResponse() && !*getRawResponse());
    expect(auth, item, "DELETE", delete_body, 200, "{}");
    CHECK(delete_pod_workflow_v5(auth, guid) == 0 && matched() &&
          json_object_is_type(getJSONResponse(), json_type_object));
    expect(auth, item, "DELETE", delete_body, 200, "{\"status\":1}");
    CHECK(delete_pod_workflow_v5(auth, guid) == ERR_JSON && matched() && !getJSONResponse());

    expect(auth, item, "PUT", update, 303, "");
    CHECK(update_pod_workflow_v5(auth, guid, update) == ERR_CURL_RESP && matched() && !getJSONResponse());
    expect(auth, item, "DELETE", delete_body, 404, "{\"status\":false}");
    CHECK(delete_pod_workflow_v5(auth, guid) == ERR_CURL_RESP && matched() && !getJSONResponse());
    expect(auth, collection, "GET", NULL, 200, "{\"data\":{}}");
    CHECK(list_pod_workflows_v5(auth, NULL) == ERR_JSON && matched() && !getJSONResponse());
    expect(auth, item, "GET", NULL, 200, "{\"data\":[]}");
    CHECK(get_pod_workflow_v5(auth, guid) == ERR_JSON && matched() && !getJSONResponse());
    expect(auth, collection, "POST", create, 201, "{} trailing");
    CHECK(create_pod_workflow_v5(auth, create) == ERR_JSON && matched() && !getJSONResponse());
    expect(auth, item, "GET", NULL, 200, record);
    CHECK(get_pod_workflow_v5(auth, guid) == 0 && matched() && getRawResponse() && !strcmp(getRawResponse(), record));

    expect(auth, NULL, NULL, NULL, 200, "{}");
    struct PodWorkflowListQuery invalid = {.per_page = -1};
    CHECK(list_pod_workflows_v5(auth, &invalid) == ERR_PARAM);
    invalid = (struct PodWorkflowListQuery){.order_by_count = 1};
    CHECK(list_pod_workflows_v5(auth, &invalid) == ERR_PARAM);
    const struct PodWorkflowSort invalid_sort[] = {{"title", "sideways"}};
    invalid.order_by = invalid_sort;
    CHECK(list_pod_workflows_v5(auth, &invalid) == ERR_PARAM);
    CHECK(get_pod_workflow_v5(auth, "..") == ERR_PARAM);
    CHECK(update_pod_workflow_v5(auth, guid, "[]") == ERR_PARAM);
    CHECK(create_pod_workflow_v5(auth, "{} trailing") == ERR_PARAM);
    CHECK(delete_pod_workflow_v5(auth, NULL) == ERR_PARAM);
    CHECK(list_pod_workflows_v5((enum PodWorkflowAuth)99, NULL) == ERR_PARAM);
    CHECK(!transfers);
    return 0;
}

int main(void)
{
    char key[] = "offline+&";
    init(key, 0);
    int result = check_profile(POD_WORKFLOW_BEARER) || check_profile(POD_WORKFLOW_QUERY_KEY);
    cleanUp();
    return result;
}
