#include <curl/curl.h>
#include <route4me.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static curl_write_callback write_response;
static void *response_data;
static void *watched_raw;
static int raw_releases;
static int transfers;
static int status_reads;
static int write_failed;
static int redirect_leg, refuse_resize, resize_requests;
static CURLcode redirect_result;
static const char final_body[] = "{\"sequence\":41}";
static const char *legacy_body;

void __real_free(void *pointer);
void *__real_malloc(size_t);

void *__wrap_malloc(size_t size)
{
    if (redirect_leg == 3 && size == sizeof(final_body)) {
        ++resize_requests;
        if (refuse_resize)
            return NULL;
    }
    return __real_malloc(size);
}

void __wrap_free(void *pointer)
{
    if (pointer && pointer == watched_raw) {
        ++raw_releases;
        watched_raw = NULL;
    }
    __real_free(pointer);
}

CURLcode __wrap_curl_easy_setopt(CURL *handle, CURLoption option, ...)
{
    (void)handle;
    va_list args;
    va_start(args, option);
    if (option == CURLOPT_WRITEFUNCTION)
        write_response = va_arg(args, curl_write_callback);
    else if (option == CURLOPT_WRITEDATA)
        response_data = va_arg(args, void *);
    va_end(args);
    return CURLE_OK;
}

CURLcode __wrap_curl_easy_perform(CURL *handle)
{
    (void)handle;
    if (legacy_body) {
        size_t length = strlen(legacy_body);
        if (!write_response || write_response((char *)legacy_body, 1, length, response_data) != length)
            write_failed = 1;
        return CURLE_OK;
    }
    if (redirect_leg == 1 || redirect_leg == 2) {
        static char first[128 * 1024];
        const char *body = final_body;
        size_t length = sizeof(final_body) - 1;
        if (redirect_leg == 1) {
            memset(first, ' ', sizeof(first));
            first[0] = '[';
            first[1] = ']';
            body = first;
            length = sizeof(first);
        }
        if (!write_response || write_response((char *)body, 1, length, response_data) != length)
            write_failed = 1;
        ++redirect_leg;
        return redirect_leg == 3 ? redirect_result : CURLE_OK;
    }
    char response[48];
    int length = snprintf(response, sizeof(response), "{\"sequence\":%d}", ++transfers);
    if (length < 0 || (size_t)length >= sizeof(response) || !write_response ||
        write_response(response, 1, (size_t)length, response_data) != (size_t)length)
        write_failed = 1;
    return CURLE_OK;
}

CURLcode __wrap_curl_easy_getinfo(CURL *handle, CURLINFO info, ...)
{
    (void)handle;
    va_list args;
    va_start(args, info);
    if (info == CURLINFO_RESPONSE_CODE) {
        ++status_reads;
        *va_arg(args, long *) = 200;
    } else if (info == CURLINFO_REDIRECT_URL)
        *va_arg(args, char **) = redirect_leg == 2 ? (char *)"https://example.invalid/final" : NULL;
    va_end(args);
    return CURLE_OK;
}

static void record_release(json_object *object, void *userdata)
{
    (void)object;
    ++*(int *)userdata;
}

static void watch_response(int *counter)
{
    /* Track the scalar child: json-c 0.19 container deletion reuses userdata
     * and invokes container callbacks differently between build modes. */
    json_object *sequence = json_object_object_get(getJSONResponse(), "sequence");
    json_object_set_userdata(sequence, counter, record_release);
}

static int has_sequence(json_object *object, int sequence)
{
    json_object *value = NULL;
    return object && json_object_object_get_ex(object, "sequence", &value) &&
           json_object_is_type(value, json_type_int) &&
           json_object_get_int(value) == sequence;
}

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "Response lifetime check failed at line %d: %s\n", __LINE__, #condition); \
        result = 1; \
        goto done; \
    } \
} while (0)

int main(void)
{
    int result = 0;
    int initialized = 0;
    int released[3] = {0};
    json_object *retained = NULL;
    json_object *props = json_object_new_object();
    char key[] = "offline";
    CHECK(props != NULL);
    init(key, 0);
    initialized = 1;

    for (refuse_resize = 0; refuse_resize < 2; ++refuse_resize) {
        resize_requests = 0;
        redirect_leg = 1;
        CHECK(update_route_destination_address("offline", 17, "{}") == 0);
        CHECK(redirect_leg == 3 && !write_failed && resize_requests == 1);
        CHECK(getRawResponse() && !memcmp(getRawResponse(), final_body, sizeof(final_body)));
        CHECK(has_sequence(getJSONResponse(), 41));
        redirect_leg = 0;
        if (!refuse_resize)
            retained = json_object_get(getJSONResponse());
    }
    CHECK(has_sequence(retained, 41));
    const CURLcode interruptions[] = {CURLE_OPERATION_TIMEDOUT, CURLE_ABORTED_BY_CALLBACK};
    for (size_t i = 0; i < sizeof(interruptions) / sizeof(interruptions[0]); ++i) {
        redirect_leg = 1;
        redirect_result = interruptions[i];
        CHECK(update_route_destination_address("offline", 17, "{}") == ERR_CURL_RESP);
        CHECK(redirect_leg == 3 && transfers == 0 && !write_failed);
        CHECK(getErrorCode() == ERR_CURL_RESP && has_sequence(getJSONResponse(), 41));
    }
    redirect_result = CURLE_OK;
    redirect_leg = 0;
    json_object_put(retained);
    retained = NULL;
    CHECK(set_gps(props) == 0);
    CHECK(!write_failed && has_sequence(getJSONResponse(), 1));
    CHECK(getRawResponse() != NULL);
    watch_response(&released[0]);
    watched_raw = getRawResponse();

    CHECK(set_gps(props) == 0);
    CHECK(!write_failed && has_sequence(getJSONResponse(), 2));
    CHECK(released[0] == 1 && raw_releases == 1);
    watch_response(&released[1]);
    retained = json_object_get(getJSONResponse());
    CHECK(getRawResponse() != NULL);
    watched_raw = getRawResponse();

    CHECK(set_gps(props) == 0);
    CHECK(!write_failed && has_sequence(getJSONResponse(), 3));
    CHECK(released[1] == 0 && raw_releases == 2);
    CHECK(has_sequence(retained, 2));
    watch_response(&released[2]);
    CHECK(getRawResponse() != NULL);
    watched_raw = getRawResponse();

    cleanUp();
    initialized = 0;
    CHECK(released[0] == 1 && released[1] == 0 && released[2] == 1);
    CHECK(raw_releases == 3 && watched_raw == NULL);
    CHECK(has_sequence(retained, 2));
    CHECK(getRawResponse() == NULL && getJSONResponse() == NULL);
    CHECK(getErrorMessage() == NULL && getErrorCode() == 0);
    struct response_data response = getCurrentResponse();
    CHECK(response.m_raw_resp == NULL && response.m_json_resp == NULL &&
          response.m_err_msg == NULL && response.m_err_code == 0);

    init(key, 0);
    initialized = 1;
    CHECK(!getRawResponse() && !getJSONResponse() && !getErrorMessage() && getErrorCode() == 0);
    CHECK(set_gps(props) == 0 && !write_failed && has_sequence(getJSONResponse(), 4));
    watched_raw = getRawResponse();
    CHECK(watched_raw && has_sequence(retained, 2));
    cleanUp();
    initialized = 0;
    CHECK(!getRawResponse() && !getJSONResponse() && !getErrorMessage() && getErrorCode() == 0);
    CHECK(raw_releases == 4 && !watched_raw && has_sequence(retained, 2));
    json_object_put(retained);
    retained = NULL;
    CHECK(released[1] == 1 && transfers == 4);
    CHECK(status_reads == 0);

    init(key, 0);
    initialized = 1;
    legacy_body = "\t{\"sequence\":7}";
    CHECK(get_route_path_points("offline", "Points") == 0 && !strcmp(getRawResponse(), legacy_body));
    CHECK(has_sequence(getJSONResponse(), 7));
    retained = json_object_get(getJSONResponse());
    legacy_body = json_object_to_json_string(retained);
    CHECK(get_route_path_points("offline", "Points") == ERR_JSON && has_sequence(getJSONResponse(), 7));
    CHECK(!strcmp(getRawResponse(), legacy_body));
    legacy_body = "\n[1] trailing";
    CHECK(get_route_path_points("offline", "Points") == 0 && !strcmp(getRawResponse(), legacy_body));
    CHECK(json_object_is_type(getJSONResponse(), json_type_array));
    legacy_body = "true";
    CHECK(get_route_path_points("offline", "Points") == ERR_JSON && json_object_get_boolean(getJSONResponse()));
    legacy_body = " broken";
    CHECK(get_route_path_points("offline", "Points") == ERR_JSON && !getJSONResponse() && !write_failed);
    cleanUp();
    initialized = 0;
    CHECK(!getRawResponse() && !getJSONResponse() && has_sequence(retained, 7));

done:
    if (initialized)
        cleanUp();
    json_object_put(retained);
    json_object_put(props);
    return result;
}
