#define _POSIX_C_SOURCE 200809L
#include <curl/curl.h>
#include <route4me.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define AUTH "api_key=off%26line"

static const char *url, *method, *body, *expected_url, *expected_method, *expected_body, *reply;
static struct curl_slist *headers;
static curl_write_callback writer;
static void *writer_data;
static int transfers, mismatch;
static const char *redirect_location;
static long status;

static void expect(const char *endpoint, const char *verb, const char *payload, const char *response)
{
    expected_url = endpoint;
    expected_method = verb;
    expected_body = payload;
    reply = response;
    url = body = NULL;
    method = "GET";
    writer = NULL;
    writer_data = NULL;
    transfers = mismatch = 0;
    redirect_location = NULL;
    status = 200;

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
        case CURLOPT_HTTPGET: if (va_arg(args, long)) { method = "GET"; body = NULL; } break;
        case CURLOPT_POSTFIELDS: body = va_arg(args, const char *); break;
        case CURLOPT_HTTPHEADER: headers = va_arg(args, struct curl_slist *); break;
        case CURLOPT_WRITEFUNCTION: writer = va_arg(args, curl_write_callback); break;
        case CURLOPT_WRITEDATA: writer_data = va_arg(args, void *); break;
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
        case CURLINFO_REDIRECT_URL: *va_arg(args, char **) = transfers == 1 ? (char *)redirect_location : NULL; break;
        case CURLINFO_RESPONSE_CODE: *va_arg(args, long *) = redirect_location && transfers == 1 ? 303 : status; break;
        default: va_end(args); return CURLE_UNKNOWN_OPTION;
    }
    va_end(args);
    return CURLE_OK;
}

static int matches_payload(void)
{
    if (!expected_body || !body)
        return expected_body == body;
    json_object *want = json_tokener_parse(expected_body), *got = json_tokener_parse(body);
    int same = want && got && json_object_equal(want, got);
    json_object_put(want);
    json_object_put(got);
    return same;
}

CURLcode __wrap_curl_easy_perform(CURL *handle)
{
    (void)handle;
    ++transfers;
    int follow = transfers == 2 && redirect_location;
    const char *target = follow ? redirect_location : expected_url;
    if (!target || !url || strcmp(target, url) || !method || strcmp(follow ? "GET" : expected_method, method) ||
        !writer || !reply || (follow ? body != NULL : !matches_payload())) {
        mismatch = 1;
        return CURLE_OK;
    }
    if (expected_body && !follow) {
        if (!headers || !headers->data || strcmp(headers->data, "Content-Type: application/json") || headers->next)
            mismatch = 1;
    } else if (headers) {
        mismatch = 1;
    }
    const char *response = redirect_location && transfers == 1 ? "redirect" : reply;
    size_t size = strlen(response);
    if (writer((char *)response, 1, size, writer_data) != size)
        mismatch = 1;
    return CURLE_OK;
}

static int matched(void)
{
    return transfers == 1 && !mismatch && !headers && getRawResponse() && !strcmp(getRawResponse(), reply);
}

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr, "Add-orders example check failed at line %d: %s\n", __LINE__, #condition); \
    result = 1; goto done; \
} } while (0)

int __real_main(int argc, char **argv);

static int check_add_orders_cli(char *key)
{
    char *add_args[] = {"OrderBatch", "add-to-route", "r/+ &", "9223372036854775807", "4", NULL};
    const char order_endpoint[] = "https://www.route4me.com/api.v4/route.php?" AUTH "&redirect=0&route_id=r%2F%2B%20%26";
    const char order_batch[] = "{\"addresses\":[{\"order_id\":9223372036854775807},{\"order_id\":4}]}";
    const char route_reply[] = "{ \"route_id\": \"r/+ &\", \"addresses\": [ { \"order_id\": 4 } ] }";
    int result = 0;
    CHECK(setenv("ROUTE4ME_API_KEY", key, 1) == 0);
    expect(order_endpoint, "PUT", order_batch, route_reply);

    CHECK(__real_main(5, add_args) == EXIT_SUCCESS && transfers == 1 && !mismatch && !headers);
    const char *bad_replies[] = {"{}", "null", "{\"errors\":[\"declined\"]}", "{\"route_id\":\"r\"} trailing"};
    for (size_t i = 0; i < sizeof(bad_replies) / sizeof(bad_replies[0]); ++i) {
        expect(order_endpoint, "PUT", order_batch, bad_replies[i]);

        CHECK(__real_main(5, add_args) == EXIT_FAILURE && transfers == 1 && !mismatch);
    }
    expect(order_endpoint, "PUT", order_batch, route_reply);

    status = 403;
    CHECK(__real_main(5, add_args) == EXIT_FAILURE && transfers == 1 && !mismatch);
    expect(NULL, NULL, NULL, NULL);
    CHECK(__real_main(3, add_args) == EXIT_FAILURE && !transfers);
    char *bad_ids[] = {"0", "", "-8", "8z", "9223372036854775808"};
    for (size_t i = 0; i < sizeof(bad_ids) / sizeof(bad_ids[0]); ++i) {
        add_args[4] = bad_ids[i];
        CHECK(__real_main(5, add_args) == EXIT_FAILURE && !transfers);
    }
done:
    return result;
}

int __wrap_main(void)
{
    char key[] = "off&line";
    if (check_add_orders_cli(key))
        return 1;
    int result = 0;
    json_object *order_data = NULL, *items = NULL;
    init(key, 0);
    const char with_parameters[] = "{\"addresses\":[{\"order_id\":7,\"alias\":\"Store\"}],\"parameters\":{\"route_name\":\"new\"}}";
    order_data = json_tokener_parse(with_parameters);
    CHECK(order_data);
    expect("https://www.route4me.com/api.v4/route.php?" AUTH "&redirect=1&route_id=r", "PUT", with_parameters,
           "{ \"route_id\": \"r\", \"addresses\": [] }");

    redirect_location = "https://www.route4me.com/api.v4/route.php?route_id=r";
    CHECK(add_order_to_route("r", order_data, 1) == 0 && transfers == 2 && !mismatch && !headers &&
          !strcmp(getRawResponse(), reply) && json_object_object_get_ex(getJSONResponse(), "addresses", &items));
    expect("https://www.route4me.com/api.v4/route.php?" AUTH "&redirect=0&route_id=r", "PUT", with_parameters, "{} trailing");

    CHECK(add_order_to_route("r", order_data, 0) == ERR_JSON && matched() && !getJSONResponse());
    expect("https://www.route4me.com/api.v4/route.php?" AUTH "&redirect=0&route_id=r", "PUT", with_parameters, "{\"route_id\":\"r\"}");

    CHECK(add_order_to_route("r", order_data, 0) == 0 && matched() && !getErrorCode());
    expect(NULL, NULL, NULL, NULL);
    CHECK(add_order_to_route(NULL, order_data, 0) == ERR_PARAM && !transfers);

done:
    json_object_put(order_data);
    cleanUp();
    return result;
}
