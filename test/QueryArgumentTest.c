#include <curl/curl.h>
#include <route4me.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char text[] = "quote \" and slash \\";
static const char serialized_text[] = "\"quote \\\" and slash \\\\\"";
static const char gps_url[] =
    "https://www.route4me.com/track/set.php?"
    "text=quote \\\" and slash \\\\&empty=&count=42&enabled=true&missing=null&api_key=test";
static void *duplicates[32];
static int tracking, failed, transfers;
static int watch_query, query_keys, released_keys;
static const char *expected_url, *expected_body, *reply;
static int saw_url, saw_post, saw_body;
static curl_write_callback writer;
static void *writer_data;

static void record_release(json_object *object, void *counter)
{
    (void)object;
    ++*(int *)counter;
}

int __real_json_object_object_add(json_object *, const char *, json_object *);
int __wrap_json_object_object_add(json_object *object, const char *key, json_object *value)
{
    /* A scalar child is finalized when the SDK releases its query and its members. */
    if (watch_query && !strcmp(key, "api_key") && value) {
        ++query_keys;
        json_object_set_userdata(value, &released_keys, record_release);
    }
    return __real_json_object_object_add(object, key, value);
}

char *__real_strdup(const char *);
void __real_free(void *);

char *__wrap_strdup(const char *value)
{
    char *copy = __real_strdup(value);
    if (tracking && copy) {
        size_t i;
        for (i = 0; i < sizeof(duplicates) / sizeof(duplicates[0]); ++i) {
            if (!duplicates[i]) {
                duplicates[i] = copy;
                break;
            }
        }
        if (i == sizeof(duplicates) / sizeof(duplicates[0]))
            failed = 1;
    }
    return copy;
}

void __wrap_free(void *value)
{
    for (size_t i = 0; i < sizeof(duplicates) / sizeof(duplicates[0]); ++i) {
        if (duplicates[i] == value)
            duplicates[i] = NULL;
    }
    __real_free(value);
}

CURLcode __wrap_curl_easy_setopt(CURL *handle, CURLoption option, ...)
{
    (void)handle;
    va_list args;
    va_start(args, option);
    switch (option) {
        case CURLOPT_URL: {
            const char *url = va_arg(args, const char *);
            saw_url = url && !strcmp(url, expected_url);
            break;
        }
        case CURLOPT_POST: saw_post = va_arg(args, long) == 1L; break;
        case CURLOPT_POSTFIELDS: {
            const char *body = va_arg(args, const char *);
            saw_body = 1;
            if (!expected_body || !body || strcmp(body, expected_body))
                failed = 1;
            break;
        }
        case CURLOPT_CUSTOMREQUEST:
        case CURLOPT_MIMEPOST: failed = 1; break;
        case CURLOPT_WRITEFUNCTION: writer = va_arg(args, curl_write_callback); break;
        case CURLOPT_WRITEDATA: writer_data = va_arg(args, void *); break;
        default: break;
    }
    va_end(args);
    return CURLE_OK;
}

CURLcode __wrap_curl_easy_perform(CURL *handle)
{
    (void)handle;
    ++transfers;
    if (!saw_url || saw_post != (expected_body != NULL) || saw_body != (expected_body != NULL))
        failed = 1;
    if (reply) {
        size_t length = strlen(reply);
        if (!writer || !writer_data || writer((char *)reply, 1, length, writer_data) != length)
            failed = 1;
    }
    return CURLE_OK;
}

static void expect_request(const char *url, const char *body, const char *response)
{
    expected_url = url;
    expected_body = body;
    reply = response;
    saw_url = saw_post = saw_body = 0;
    writer = NULL;
    writer_data = NULL;
}

static void check_duplicates_released(void)
{
    for (size_t i = 0; i < sizeof(duplicates) / sizeof(duplicates[0]); ++i) {
        if (duplicates[i]) {
            fprintf(stderr, "Request retained a duplicated query parameter\n");
            failed = 1;
            __real_free(duplicates[i]);
            duplicates[i] = NULL;
        }
    }
}

int main(void)
{
    char key[] = "test";
    int gps_releases = 0, address_releases = 0, parameter_releases = 0;
    const char *const replies[] = {"{\"ok\":true}", NULL};
    json_object *props = json_object_new_object();
    json_object *value = json_object_new_string(text);
    json_object_set_userdata(value, &gps_releases, record_release);
    json_object_object_add(props, "text", value);
    json_object_object_add(props, "empty", json_object_new_string(""));
    json_object_object_add(props, "count", json_object_new_int(42));
    json_object_object_add(props, "enabled", json_object_new_boolean(1));
    json_object_object_add(props, "missing", NULL);

    init(key, 0);
    for (int i = 0; i < 32; ++i) {
        const char *response = replies[i % 2];
        expect_request(gps_url, "{}", response);
        tracking = 1;
        int result = set_gps(props);
        tracking = 0;
        check_duplicates_released();
        if (gps_releases) {
            failed = 1;
            break;
        }
        if (result != (response ? 0 : ERR_CURL_EMPTY) || strcmp(json_object_get_string(value), text) != 0 ||
            strcmp(json_object_to_json_string(value), serialized_text) != 0)
            failed = 1;
    }

    json_object *addresses = json_tokener_parse("[7]");
    json_object *parameters = json_tokener_parse("{\"rank\":3}");
    json_object_set_userdata(json_object_array_get_idx(addresses, 0), &address_releases, record_release);
    json_object_set_userdata(json_object_object_get(parameters, "rank"), &parameter_releases, record_release);
    watch_query = 1;
    for (size_t i = 0; i < sizeof(replies) / sizeof(replies[0]); ++i) {
        int expected_result = replies[i] ? 0 : ERR_CURL_EMPTY;
        int previous_keys = query_keys;
        expect_request("https://www.route4me.com/api.v4/optimization_problem.php?api_key=test&offset=3&limit=5",
                       NULL, replies[i]);
        if (get_route_q(3, 5) != expected_result || query_keys != previous_keys + 1 ||
            released_keys != query_keys)
            failed = 1;
        expect_request("https://www.route4me.com/api.v4/optimization_problem.php?api_key=test",
                       "{ \"addresses\": [ 7 ], \"parameters\": { \"rank\": 3 } }", replies[i]);
        if (run_optimization(addresses, parameters) != expected_result ||
            query_keys != previous_keys + 2 || released_keys != query_keys)
            failed = 1;
        if (address_releases || parameter_releases) {
            failed = 1;
            break;
        }
    }
    watch_query = 0;
    cleanUp();
    if (gps_releases || address_releases || parameter_releases)
        failed = 1;
    if (!gps_releases)
        json_object_put(props);
    if (!address_releases)
        json_object_put(addresses);
    if (!parameter_releases)
        json_object_put(parameters);
    if (failed || transfers != 36 || gps_releases != 1 || address_releases != 1 || parameter_releases != 1) {
        fprintf(stderr, "Query ownership or request mismatch: %d transfers, %d of %d query keys released, "
                        "caller values released %d/%d/%d times\n",
                transfers, released_keys, query_keys, gps_releases, address_releases, parameter_releases);
        return 1;
    }
    return 0;
}
