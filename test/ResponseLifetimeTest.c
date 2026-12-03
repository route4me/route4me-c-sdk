#include <curl/curl.h>
#include <route4me.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

static curl_write_callback write_response;
static void *response_data;
static void *watched_raw;
static int raw_releases;
static int transfers;
static int write_failed;

void __real_free(void *pointer);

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
    char response[48];
    int length = snprintf(response, sizeof(response), "{\"sequence\":%d}", ++transfers);
    if (length < 0 || (size_t)length >= sizeof(response) || !write_response ||
        write_response(response, 1, (size_t)length, response_data) != (size_t)length)
        write_failed = 1;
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
    json_object_put(retained);
    retained = NULL;
    CHECK(released[1] == 1 && transfers == 3);

done:
    if (initialized)
        cleanUp();
    json_object_put(retained);
    json_object_put(props);
    return result;
}
