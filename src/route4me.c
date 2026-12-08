
#include <json-c/json.h>
#include <json-c/json_c_version.h>

#if JSON_C_VERSION_NUM < (19 << 8)
#error "Route4Me requires json-c 0.19 or newer"
#endif
#include <curl/curl.h>
#include <curl/mprintf.h>
#include <ctype.h>
#include "../include/route4me.h"
#include "string_utils.h"
#include "file_bytes.h"
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <inttypes.h>
#include <limits.h>
#include <math.h>
#include <string.h>

struct byte_buffer
{
    char *memory;
    size_t size;
    size_t capacity;
};

static char szEmptyResponse[] = "empty http response";
static char szParseError[] = "json parse error(s)\n";
static char szAPIError[] = "route4me api errors:";

static struct response_data current_response = {0};

struct response_data getCurrentResponse(void)
{
    return current_response;
}

static void setCurrentResponse(int error_code, const char* error_message, int error_strlen)
{
    current_response.m_err_code = error_code;
    char *message = realloc(current_response.m_err_msg, strlen(error_message) + 1);
    if (message == NULL) {
        free(current_response.m_err_msg);
        current_response.m_err_msg = NULL;
        return;
    }
    current_response.m_err_msg = message;
    strcpy(current_response.m_err_msg, error_message);
}

int getErrorCode(void)
{
    return current_response.m_err_code;
}

char* getErrorMessage(void)
{
    return current_response.m_err_msg;
}

char* getRawResponse(void)
{
    return current_response.m_raw_resp;
}

json_object* getJSONResponse(void)
{
    return current_response.m_json_resp;
}

static void cleanCurrentResponse()
{
    if (current_response.m_err_msg != NULL)
    {
        free(current_response.m_err_msg);
    }
    free(current_response.m_raw_resp);
    json_object_put(current_response.m_json_resp);
    memset(&current_response, 0, sizeof(struct response_data));
}

static const char ROUTE4ME_HOST[] = "https://www.route4me.com/";
static const char VEHICLES_SERVICE[] = "api/vehicles/view_vehicles.php";
static const char R4_API_HOST[] = "api.v4/optimization_problem.php";
static const char HYBRID_OPTIMIZATION_URL[] = "https://api.route4me.com/api.v4/hybrid_date_optimization.php";
static const char PREDICT_OPTIMIZATION_TIME_URL[] = "https://api.route4me.com/api.v4/predict-optimization-time.php";
static const char ROUTE_HOST[] = "api.v4/route.php";
static const char DUPLICATE_ROUTE[] = "actions/duplicate_route.php";
static const char SHARE_HOST[] = "actions/route/share_route.php";
static const char ADD_ROUTE_NOTES[] = "actions/addRouteNotes.php";
static const char ADDRESS_HOST[] = "api.v4/address.php";
static const char GPS_HOST[] = "track/set.php";
static const char ACTIVITIES_HOST[] = "api/get_activities.php";
static const char ACTIVITY_FEED_URL[] = "https://api.route4me.com/api.v4/activity_feed.php";
#define OA_FEED_URL "https://oa.route4me.com/api/v1/feed"
static const char USERS_HOST[] = "api/member/view_users.php";
static const char AUTHENTICATION_HOST[] = "actions/authenticate.php";
static const char TRACKING_HOST[] = "api.v4/status.php";
static const char LOCATION_HOST[] = "api/track/get_device_location.php";
static const char GEOCODER[] = "api/geocoder.php";
static const char STREETS_HOST[] = "https://rapid.route4me.com/street_data/";
static const char AVOIDANCE_HOST[] = "api.v4/avoidance.php";
static const char ORDER_HOST[] = "api.v4/order.php";
static const char CONFIG_SERVICE[] = "api.v4/configuration-settings.php";
static const char PREVIEW_SERVICE[] = "actions/upload/csv-xls-preview.php";
static const char UPLOAD_URL[] = "https://api.route4me.com/actions/upload/upload.php";
static const char UPLOAD_GEOCODING[] = "actions/upload/csv-xls-geocode.php";
static const char VALIDATE_SESSION[] = "datafeed/session/validate_session.php";
static const char TERRITORY_HOST[] = "api.v4/territory.php";
static const char ADDRESS_BOOK_HOST[] = "api.v4/address_book.php";

// TODO: Revise api key length
static char m_key[100];
static void* curl;
static CURL *oa_session_http;
static int verbose;

static void clear_oa_session(void)
{
    if (oa_session_http) {
        curl_easy_cleanup(oa_session_http);
        oa_session_http = NULL;
    }
}

void init(char* szKey, int nVerbose)
{
    clear_oa_session();
    strcpy(m_key, szKey);
    verbose = nVerbose;
    curl_global_init(CURL_GLOBAL_ALL);
    curl = curl_easy_init();
}

void cleanUp(void)
{
    clear_oa_session();
    if (curl)
        curl_easy_cleanup(curl);
    curl_global_cleanup();
    cleanCurrentResponse();
}

static void make_arg(char *url, json_object* params)
{
        int first = 1;

        json_object_object_foreach(params, key, val)
        {
            if (first) {
                strcat(url, "?");
                first = 0;
            }
            else
                strcat(url, "&");
            strcat(url, key);
            strcat(url,"=");

            const char *json = json_object_to_json_string(val);
            size_t length = strlen(json);

            if (json[0] == '"')
            {
                ++json;
                length -= 2;
            }
            strncat(url, json, length);
        }
}

static size_t append_bytes(struct byte_buffer *mem, const char *contents, size_t size, size_t nmemb)
{
    if (size == 0 || nmemb == 0 || nmemb > (SIZE_MAX - mem->size - 1) / size)
        return 0;

    const size_t bytes = size * nmemb;
    const size_t needed = mem->size + bytes + 1;
    if (needed > mem->capacity) {
        size_t capacity = needed;
        if (mem->capacity <= SIZE_MAX / 2 && mem->capacity * 2 > needed)
            capacity = mem->capacity * 2;
        char *buffer = realloc(mem->memory, capacity);
        if (buffer == NULL)
            return 0;
        mem->memory = buffer;
        mem->capacity = capacity;
    }
    memcpy(mem->memory + mem->size, contents, bytes);
    mem->size += bytes;
    mem->memory[mem->size] = '\0';
    return bytes;
}

static size_t read_http_resp(char *contents, size_t size, size_t nmemb, void *userp)
{
    return append_bytes(userp, contents, size, nmemb);
}

static bool append_text(struct byte_buffer *buffer, const char *text)
{
    size_t length = strlen(text);
    return append_bytes(buffer, text, 1, length) == length;
}

static const char *json_payload(json_object *body)
{
    return body ? json_object_to_json_string(body) : NULL;
}

enum response_format { LEGACY_JSON, LEGACY_CONTAINER_JSON, STRICT_JSON, STRICT_2XX_JSON, STRICT_2XX_JSON_OR_EMPTY,
                       RAW_HTTP_BYTES, DEVICE_LICENSE_RESPONSE, ACTIVATION_JSON,
                       ACCOUNT_REGISTRATION_RESPONSE, WEBINAR_FORM_RESPONSE, WEBINAR_JSON_RESPONSE, USER_LICENSE_RESPONSE,
                       BULK_VEHICLE_ACTION_JSON, BARCODE_RESPONSE, VEHICLE_ORDER_RESPONSE,
                       ADDRESS_JOB_SUBMISSION, GROUP_SEARCH_RESPONSE, OA_ANALYSIS_JSON, OA_ANALYSIS_DOWNLOAD,
                       OA_AUDIT_JSON, CUSTOMER_RESPONSE, STRICT_204_EMPTY, STRICT_200_JSON, ROUTE_EXPORT_DOWNLOAD,
                       PHP_JSON_OR_204, ROUTE_RENAME_RESPONSE, V5_STATUS_RESPONSE, GO_MARK_VISIT_RESPONSE,
                       OA_SESSION_JSON, PRIVATE_JSON, PRIVATE_JSON_OR_EMPTY, PRIVATE_OPTIONAL_JSON, PRIVATE_200_BYTES,
                       BULK_ROUTE_MOVE_RESPONSE, ROUTE_DESTINATION_REMOVAL_RESPONSE, ORDER_ROUTE_RESPONSE, PYTHON_GROUPED_ORDERS };

static void set_mark_visit_http_error(const char *body, size_t size);
static int set_python_http_error(const char *body, size_t size, const char *message);
static bool append_query_integer(struct byte_buffer *query, const char *name, int64_t value);

static bool private_response_format(enum response_format format)
{
    return format == OA_SESSION_JSON || format == PRIVATE_JSON ||
           format == PRIVATE_JSON_OR_EMPTY || format == PRIVATE_OPTIONAL_JSON || format == PRIVATE_200_BYTES;
}

static const char *response_status_error(enum response_format format)
{
    switch (format) {
        case STRICT_204_EMPTY: return "Request requires HTTP 204";
        case ROUTE_DESTINATION_REMOVAL_RESPONSE: return "Route destination removal returned an unsuccessful HTTP status";
        case ROUTE_RENAME_RESPONSE: return "Route rename returned an unsuccessful HTTP status";
        case PYTHON_GROUPED_ORDERS: return "Grouped orders request returned an unsuccessful HTTP status";
        case BULK_ROUTE_MOVE_RESPONSE: return "Address move returned an unsuccessful HTTP status";
        case ORDER_ROUTE_RESPONSE: return "Adding orders returned an unsuccessful HTTP status";
        case PHP_JSON_OR_204:
        case STRICT_2XX_JSON: return "Request returned an unsuccessful HTTP status";
        case CUSTOMER_RESPONSE: return "Customer request returned an unsuccessful HTTP status";
        case OA_ANALYSIS_JSON:
        case OA_ANALYSIS_DOWNLOAD: return "Analysis request returned an unsuccessful HTTP status";
        case ROUTE_EXPORT_DOWNLOAD: return "Route export returned an unsuccessful HTTP status";
        case OA_AUDIT_JSON: return "Detected routes request returned an unsuccessful HTTP status";
        case DEVICE_LICENSE_RESPONSE: return "Device license request returned an unsuccessful HTTP status";
        case USER_LICENSE_RESPONSE: return "User license request returned an unsuccessful HTTP status";
        case ACCOUNT_REGISTRATION_RESPONSE: return "Account registration returned an unsuccessful HTTP status";
        case BARCODE_RESPONSE: return "Address barcode request returned an unsuccessful HTTP status";
        case GROUP_SEARCH_RESPONSE: return "Address book group search returned an unsuccessful HTTP status";
        case WEBINAR_FORM_RESPONSE:
        case WEBINAR_JSON_RESPONSE: return "Webinar registration returned an unsuccessful HTTP status";
        default: return NULL;
    }
}

static bool accepts_http_status(enum response_format format, long code)
{
    switch (format) {
        case STRICT_204_EMPTY: return code == 204;
        case ROUTE_DESTINATION_REMOVAL_RESPONSE:
        case ROUTE_RENAME_RESPONSE: return code >= 200 && code <= 303;
        case WEBINAR_JSON_RESPONSE: return code == 200;
        case PHP_JSON_OR_204:
        case GROUP_SEARCH_RESPONSE: return code == 200 || code == 201 || code == 202 || code == 204;
        case STRICT_2XX_JSON:
        case ORDER_ROUTE_RESPONSE:
        case CUSTOMER_RESPONSE:
        case OA_ANALYSIS_JSON:
        case OA_ANALYSIS_DOWNLOAD:
        case ROUTE_EXPORT_DOWNLOAD:
        case OA_AUDIT_JSON:
        case BARCODE_RESPONSE: return code >= 200 && code < 300;
        default: return code >= 200 && code < 400;
    }
}

static bool legacy_response_matches(const char *raw, json_object *parsed)
{
    if (*raw == ' ' || *raw == '\t' || *raw == '\r' || *raw == '\n') {
        /* The default rendering of a freshly parsed container starts with its delimiter. */
        enum json_type type = json_object_get_type(parsed);
        if (type == json_type_object || type == json_type_array)
            return false;
    }
    return !strcmp(raw, json_object_get_string(parsed));
}

static int transfer_request_with_size(enum ReqType method, const char *url, const char *payload,
                                      curl_mime *form, struct curl_slist *headers, enum response_format format,
                                      size_t *download_size)
{
    struct byte_buffer chunk = {0};
    bool session_request = format == OA_SESSION_JSON;
    bool private_request = private_response_format(format);
    bool optional_json = format == PRIVATE_OPTIONAL_JSON;
    bool empty_ack = format == PRIVATE_JSON_OR_EMPTY || format == STRICT_2XX_JSON_OR_EMPTY ||
                     (format == BARCODE_RESPONSE && method == REQ_POST);
    CURL *easy = session_request ? oa_session_http : curl;
    bool python_response = format == BULK_ROUTE_MOVE_RESPONSE || format == PYTHON_GROUPED_ORDERS;
    bool raw_bytes = format == RAW_HTTP_BYTES;
    bool private_200_bytes = format == PRIVATE_200_BYTES;
    if (raw_bytes || private_request)
        format = STRICT_2XX_JSON;
    bool go_mark_visit = format == GO_MARK_VISIT_RESPONSE;
    bool require_http_200 = format == STRICT_200_JSON || go_mark_visit || private_200_bytes;
    bool keep_error_body = format == V5_STATUS_RESPONSE || format == ROUTE_RENAME_RESPONSE ||
                           format == ROUTE_DESTINATION_REMOVAL_RESPONSE || go_mark_visit;
    if (format == STRICT_2XX_JSON_OR_EMPTY || require_http_200 || format == V5_STATUS_RESPONSE)
        format = STRICT_2XX_JSON;
    curl_easy_reset(easy);
    if (session_request && curl_easy_setopt(easy, CURLOPT_COOKIEFILE, "") != CURLE_OK)
        return ERR_CURL;
    if (headers && curl_easy_setopt(easy, CURLOPT_HTTPHEADER, headers) != CURLE_OK)
        return ERR_CURL;
    curl_easy_setopt(easy, CURLOPT_URL, url);
    curl_easy_setopt(easy, CURLOPT_WRITEFUNCTION, read_http_resp);
    curl_easy_setopt(easy, CURLOPT_WRITEDATA, (void *)&chunk);
    curl_easy_setopt(easy, CURLOPT_USERAGENT, "libcurl-agent/1.0");
    if (verbose && !python_response && !private_request)
        curl_easy_setopt(easy, CURLOPT_VERBOSE, 1L);

    switch(method)
    {
        case REQ_GET:
            break;
        case REQ_DELETE:
            curl_easy_setopt(easy, CURLOPT_CUSTOMREQUEST, "DELETE");
            if (!str_empty(payload))
              curl_easy_setopt(easy, CURLOPT_POSTFIELDS, payload);
            break;
        case REQ_PUT:
        case REQ_PATCH:
            curl_easy_setopt(easy, CURLOPT_CUSTOMREQUEST, method == REQ_PATCH ? "PATCH" : "PUT");
            if (payload != NULL)
            {
              curl_easy_setopt(easy, CURLOPT_POSTFIELDS, payload);
            }
            break;
        case REQ_POST:
            curl_easy_setopt(easy, CURLOPT_POST, 1L);
            if (form) {
                if (curl_easy_setopt(easy, CURLOPT_MIMEPOST, form) != CURLE_OK)
                    return ERR_CURL;
            } else if (!str_empty(payload)) {
                curl_easy_setopt(easy, CURLOPT_POSTFIELDS, payload);
            } else if (format != LEGACY_JSON) {
                /* A bodyless POST must not read from libcurl's default input. */
                if (curl_easy_setopt(easy, CURLOPT_POSTFIELDSIZE, 0L) != CURLE_OK)
                    return ERR_CURL;
            }
            break;
    }
    CURLcode res = curl_easy_perform(easy);
    if(res != CURLE_OK)
    {
        free(chunk.memory);
        if (format == STRICT_2XX_JSON || format == STRICT_204_EMPTY || format == PHP_JSON_OR_204 ||
            format == ROUTE_RENAME_RESPONSE || format == ROUTE_DESTINATION_REMOVAL_RESPONSE ||
            python_response || format == ORDER_ROUTE_RESPONSE || format == OA_ANALYSIS_JSON ||
            format == OA_ANALYSIS_DOWNLOAD || format == ROUTE_EXPORT_DOWNLOAD ||
            format == OA_AUDIT_JSON || format == CUSTOMER_RESPONSE) {
            cleanCurrentResponse();
            setCurrentResponse(ERR_CURL_RESP, curl_easy_strerror(res), strlen(curl_easy_strerror(res)));
            return ERR_CURL_RESP;
        }
        current_response.m_err_code = ERR_CURL_RESP;
        current_response.m_err_msg = realloc(current_response.m_err_msg, strlen(curl_easy_strerror(res)));
        strcpy(current_response.m_err_msg, curl_easy_strerror(res));
        return ERR_CURL_RESP;
    }
    if (method == REQ_PUT && format != ADDRESS_JOB_SUBMISSION && format != BULK_ROUTE_MOVE_RESPONSE &&
        format != STRICT_2XX_JSON && format != CUSTOMER_RESPONSE && format != PHP_JSON_OR_204)
    {
        // if server responds with HTTP 303, we should use GET and CURLOPT_FOLLOWLOCATION does not help
        char *redirect_url = 0;
        if(curl_easy_getinfo(easy, CURLINFO_REDIRECT_URL, &redirect_url) == CURLE_OK && redirect_url)
        {
            chunk.size = 0;
            curl_easy_setopt(easy, CURLOPT_URL, redirect_url);
            curl_easy_setopt(easy, CURLOPT_CUSTOMREQUEST, NULL);
            if (format == ORDER_ROUTE_RESPONSE &&
                (curl_easy_setopt(easy, CURLOPT_HTTPGET, 1L) != CURLE_OK ||
                 curl_easy_setopt(easy, CURLOPT_HTTPHEADER, (struct curl_slist *)NULL) != CURLE_OK)) {
                free(chunk.memory);
                return ERR_CURL;
            }
            CURLcode res = curl_easy_perform(easy);
            if(res != CURLE_OK)
            {
                free(chunk.memory);
                setCurrentResponse(ERR_CURL_RESP, curl_easy_strerror(res), strlen(curl_easy_strerror(res)));
                return ERR_CURL_RESP;
            }
            /* A small final reply can inherit a much larger buffer from the first leg. */
            size_t used = chunk.size + 1;
            if (chunk.size && used <= 4096 && chunk.capacity - used >= 64UL * 1024) {
                char *smaller = malloc(used);
                if (smaller) {
                    memcpy(smaller, chunk.memory, used);
                    free(chunk.memory);
                    chunk.memory = smaller;
                    chunk.capacity = used;
                }
            }
        }
    }
    if (format == ACTIVATION_JSON || format == BULK_VEHICLE_ACTION_JSON || format == VEHICLE_ORDER_RESPONSE) {
        long code = 0;
        cleanCurrentResponse();
        if (curl_easy_getinfo(easy, CURLINFO_RESPONSE_CODE, &code) != CURLE_OK || code < 200 || code >= 300 ||
            (format == VEHICLE_ORDER_RESPONSE && code != 200)) {
            current_response.m_raw_resp = chunk.memory;
            const char *message = format == ACTIVATION_JSON ? "Vehicle activation returned an unsuccessful HTTP status" :
                                                            "Bulk vehicle action returned an unsuccessful HTTP status";
            if (format == VEHICLE_ORDER_RESPONSE)
                message = "Vehicle order execution returned an unsuccessful HTTP status";
            setCurrentResponse(ERR_CURL_RESP, message, strlen(message));
            return ERR_CURL_RESP;
        }
        if (code == 202 && chunk.size == 0) {
            free(chunk.memory);
            current_response.m_raw_resp = calloc(1, 1);
            return current_response.m_raw_resp ? CURLE_OK : ERR_CURL;
        }
    }
    const char *status_error = response_status_error(format);
    bool require_json = format == STRICT_2XX_JSON || format == ROUTE_RENAME_RESPONSE || format == BULK_ROUTE_MOVE_RESPONSE ||
                        format == BARCODE_RESPONSE || format == ORDER_ROUTE_RESPONSE ||
                        format == GROUP_SEARCH_RESPONSE || format == PHP_JSON_OR_204 || format == WEBINAR_JSON_RESPONSE ||
                        format == OA_ANALYSIS_JSON || format == OA_AUDIT_JSON || format == CUSTOMER_RESPONSE;
    if (status_error) {
        long http_code = 0L;
        CURLcode info = curl_easy_getinfo(easy, CURLINFO_RESPONSE_CODE, &http_code);
        if (info != CURLE_OK ||
            (require_http_200 && http_code != 200) || !accepts_http_status(format, http_code)) {
            cleanCurrentResponse();
            if (python_response && info == CURLE_OK) {
                const char *message = format == PYTHON_GROUPED_ORDERS ? "Order grouping failed" : "Address move failed";
                int result = set_python_http_error(chunk.memory, chunk.size, message);
                free(chunk.memory);
                return result;
            }
            if (raw_bytes)
                *download_size = chunk.size;
            if (keep_error_body || raw_bytes)
                current_response.m_raw_resp = chunk.memory;
            else
                free(chunk.memory);
            if (go_mark_visit)
                set_mark_visit_http_error(chunk.memory, chunk.size);
            else
                setCurrentResponse(ERR_CURL_RESP, status_error, strlen(status_error));
            return ERR_CURL_RESP;
        }
        if (http_code == 204 && (format == GROUP_SEARCH_RESPONSE ||
                                 (format == CUSTOMER_RESPONSE && method == REQ_DELETE)))
            empty_ack = true;
        if (http_code == 204 && format == PHP_JSON_OR_204)
            format = STRICT_204_EMPTY;
        if (raw_bytes || private_200_bytes || format == OA_ANALYSIS_DOWNLOAD || format == ROUTE_EXPORT_DOWNLOAD) {
            cleanCurrentResponse();
            if (format == OA_ANALYSIS_DOWNLOAD && !chunk.size) {
                free(chunk.memory);
                setCurrentResponse(ERR_CURL_EMPTY, szEmptyResponse, strlen(szEmptyResponse));
                return ERR_CURL_EMPTY;
            }
            if (!chunk.memory) {
                chunk.memory = calloc(1, 1);
                if (!chunk.memory)
                    return ERR_CURL;
            }
            current_response.m_raw_resp = chunk.memory;
            *download_size = chunk.size;
            return CURLE_OK;
        }
        if (!chunk.memory) {
            chunk.memory = calloc(1, 1);
            if (!chunk.memory)
                return ERR_CURL;
        }
        if (format == PYTHON_GROUPED_ORDERS)
            *download_size = chunk.size;
        free(current_response.m_err_msg);
        current_response.m_err_msg = NULL;
        current_response.m_err_code = 0;
    } else if(chunk.size == 0)
    {
        free(chunk.memory);
        setCurrentResponse(ERR_CURL_EMPTY, szEmptyResponse, strlen(szEmptyResponse));
        return ERR_CURL_EMPTY;
    }
    free(current_response.m_raw_resp);
    current_response.m_raw_resp = chunk.memory;
    json_object_put(current_response.m_json_resp);
    if (format == STRICT_204_EMPTY) {
        current_response.m_json_resp = NULL;
        if (chunk.size) {
            const char *message = "Expected an empty HTTP 204 response";
            setCurrentResponse(ERR_CURL_RESP, message, strlen(message));
            return ERR_CURL_RESP;
        }
        return CURLE_OK;
    }
    if (format != LEGACY_JSON && format != LEGACY_CONTAINER_JSON) {
        current_response.m_json_resp = NULL;
        struct json_tokener *tokener = json_tokener_new();
        if (!tokener)
            return ERR_CURL;
        json_tokener_set_flags(tokener, JSON_TOKENER_STRICT);
        if (chunk.size < INT_MAX) {
            json_object *object = json_tokener_parse_ex(tokener, chunk.memory, (int)chunk.size + 1);
            if (json_tokener_get_error(tokener) == json_tokener_success &&
                json_tokener_get_parse_end(tokener) >= chunk.size) {
                current_response.m_json_resp = object;
                json_tokener_free(tokener);
                return CURLE_OK;
            }
            json_object_put(object);
        }
        json_tokener_free(tokener);
        if (empty_ack && chunk.size == 0)
            return CURLE_OK;
        if (status_error && (!require_json || optional_json))
            return CURLE_OK;
        setCurrentResponse(ERR_JSON, szParseError, sizeof(szParseError) - 1);
        return ERR_JSON;
    }
    current_response.m_json_resp = json_tokener_parse(current_response.m_raw_resp);
    if (format == LEGACY_CONTAINER_JSON &&
        (json_object_is_type(current_response.m_json_resp, json_type_object) ||
         json_object_is_type(current_response.m_json_resp, json_type_array))) {
        free(current_response.m_err_msg);
        current_response.m_err_msg = NULL;
        current_response.m_err_code = 0;
        return CURLE_OK;
    }
    if (json_object_is_type(current_response.m_json_resp, json_type_null) ||
        legacy_response_matches(current_response.m_raw_resp, current_response.m_json_resp))
    {
        setCurrentResponse(ERR_JSON, szParseError, strlen(szParseError));
        return ERR_JSON;
    }
    return CURLE_OK;
}

static int transfer_request(enum ReqType method, const char *url, const char *payload,
                            curl_mime *form, struct curl_slist *headers, enum response_format format)
{
    return transfer_request_with_size(method, url, payload, form, headers, format, NULL);
}

static int perform_request(enum ReqType method, const char *service_path, json_object *props,
                           const char *payload, const char *altUrl, curl_mime *form,
                           struct curl_slist *headers)
{
    char url[2048] = "";
    if (str_empty(altUrl)) {
        strcpy(url, ROUTE4ME_HOST);
        strcat(url, service_path);
    } else {
        strcpy(url, altUrl);
    }
    make_arg(url, props);
    return transfer_request(method, url, payload, form, headers, LEGACY_JSON);
}

static int request(enum ReqType method, const char *service_path, json_object *props,
                   const char *payload, const char *altUrl)
{
    return perform_request(method, service_path, props, payload, altUrl, NULL, NULL);
}

/* Takes ownership of the query object. The payload is borrowed until the request returns. */
static int request_with_owned_query(enum ReqType method, const char *service_path,
                                    json_object *query, const char *payload)
{
    int result = request(method, service_path, query, payload, NULL);
    json_object_put(query);
    return result;
}

static int valid_path_id(const char *id)
{
    return !str_empty(id) && strcmp(id, ".") != 0 && strcmp(id, "..") != 0;
}

static char *escape_form_value(const char *value, int length)
{
    char *escaped = curl_easy_escape(curl, value, length);
    if (!escaped)
        return NULL;
    /* Form encoders represent spaces with '+' and literal plus signs with "%2B". */
    char *dst = escaped;
    for (const char *src = escaped; *src; ++src) {
        if (strncmp(src, "%20", 3) == 0) {
            *dst++ = '+';
            src += 2;
        } else {
            *dst++ = *src;
        }
    }
    *dst = '\0';
    return escaped;
}

/* The SDK supplies the prefix and separator; escape caller-provided values. */
static char *url_with_api_key(const char *prefix, const char *id, const char *query_separator)
{
    char *escaped_key = curl_easy_escape(curl, m_key, 0);
    char *escaped_id = id ? curl_easy_escape(curl, id, 0) : NULL;
    char *url = NULL;
    if (escaped_key && (!id || escaped_id))
        url = curl_maprintf("%s%s%sapi_key=%s", prefix, id ? escaped_id : "",
                            query_separator, escaped_key);
    curl_free(escaped_id);
    curl_free(escaped_key);
    return url;
}

static int request_json_url_with_extra_header(enum ReqType method, const char *url, const char *body,
                                              enum response_format format, bool content_type_json,
                                              bool accept_json, const char *extra_header)
{
    struct curl_slist *headers = NULL;
    int result = ERR_CURL;
    if (!url)
        return ERR_CURL;
    if (content_type_json) {
        headers = curl_slist_append(NULL, "Content-Type: application/json");
        if (!headers)
            goto done;
    }
    if (accept_json) {
        struct curl_slist *with_accept = curl_slist_append(headers, "Accept: application/json");
        if (!with_accept)
            goto done;
        headers = with_accept;
    }
    if (extra_header) {
        struct curl_slist *extended = curl_slist_append(headers, extra_header);
        if (!extended)
            goto done;
        headers = extended;
    }
    result = transfer_request(method, url, body, NULL, headers, format);
    CURL *easy = format == OA_SESSION_JSON ? oa_session_http : curl;
    if (headers)
        curl_easy_setopt(easy, CURLOPT_HTTPHEADER, (struct curl_slist *)NULL);
    if (private_response_format(format))
        curl_easy_reset(easy); /* Detach credentials and body pointers; libcurl retains in-memory cookies. */
done:
    curl_slist_free_all(headers);
    return result;
}

static int request_json_url_with_headers(enum ReqType method, const char *url, const char *body,
                                         enum response_format format, bool content_type_json, bool accept_json)
{
    return request_json_url_with_extra_header(method, url, body, format, content_type_json, accept_json, NULL);
}

static int request_json_url(enum ReqType method, const char *url, const char *body,
                            enum response_format format, bool accept_json)
{
    return request_json_url_with_headers(method, url, body, format, body != NULL, accept_json);
}

static int request_with_api_key_format(enum ReqType method, const char *prefix, const char *id,
                                       const char *query_separator, const char *body, enum response_format format)
{
    char *url = url_with_api_key(prefix, id, query_separator);
    int result = request_json_url(method, url, body, format, false);
    curl_free(url);
    return result;
}

static int request_with_api_key(enum ReqType method, const char *prefix, const char *id,
                                const char *query_separator, const char *body)
{
    return request_with_api_key_format(method, prefix, id, query_separator, body, STRICT_JSON);
}

static int get_json_with_api_key_2xx(const char *endpoint, const char *status_error)
{
    cleanCurrentResponse();
    int result = request_with_api_key(REQ_GET, endpoint, NULL, "?", NULL);
    if (result != 0 && result != ERR_CURL_EMPTY && result != ERR_JSON)
        return result;
    long code = 0;
    if (curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &code) != CURLE_OK || code < 200 || code >= 300) {
        cleanCurrentResponse();
        setCurrentResponse(ERR_CURL_RESP, status_error, strlen(status_error));
        return ERR_CURL_RESP;
    }
    return result;
}

struct form_field {
    const char *name;
    const char *value;
    bool is_file;
};

static int post_form(const char *service_path, json_object *props,
                     const struct form_field *fields, size_t count, const char *alt_url)
{
    int result = ERR_CURL;
    curl_mime *form = curl_mime_init(curl);
    if (!form)
        return result;

    for (size_t i = 0; i < count; ++i) {
        curl_mimepart *part = curl_mime_addpart(form);
        if (!part || curl_mime_name(part, fields[i].name) != CURLE_OK)
            goto done;
        CURLcode code = fields[i].is_file ? curl_mime_filedata(part, fields[i].value)
                                         : curl_mime_data(part, fields[i].value, CURL_ZERO_TERMINATED);
        if (code != CURLE_OK)
            goto done;
    }

    result = perform_request(REQ_POST, service_path, props, NULL, alt_url, form, NULL);
    curl_easy_setopt(curl, CURLOPT_MIMEPOST, (curl_mime *)NULL);
done:
    curl_mime_free(form);
    return result;
}

static int post_json_form(const char *service_path, json_object *props, json_object *body)
{
    int result = ERR_CURL;
    curl_mime *form = curl_mime_init(curl);
    if (!form)
        return result;

    json_object_object_foreach(body, name, value) {
        curl_mimepart *part = curl_mime_addpart(form);
        if (!part || curl_mime_name(part, name) != CURLE_OK)
            goto done;
        const char *text;
        size_t length;
        if (json_object_is_type(value, json_type_string)) {
            text = json_object_get_string(value);
            length = (size_t)json_object_get_string_len(value);
        } else {
            text = json_object_to_json_string_length(value, JSON_C_TO_STRING_PLAIN, &length);
            if (!text)
                goto done;
        }
        if (curl_mime_data(part, text, length) != CURLE_OK)
            goto done;
    }

    result = perform_request(REQ_POST, service_path, props, NULL, NULL, form, NULL);
    curl_easy_setopt(curl, CURLOPT_MIMEPOST, (curl_mime *)NULL);
done:
    curl_mime_free(form);
    return result;
}

/* ROUTES */
#define RECURRING_ROUTES_URL "https://wh.route4me.com/modules/api/v5.0/recurring-routes"
#define ROUTES_V5_URL "https://wh.route4me.com/modules/api/v5.0/routes"

static bool append_query_filter(char **url, const char *name, const char *value)
{
    if (!value)
        return true;
    char *escaped = curl_easy_escape(curl, value, 0);
    if (!escaped)
        return false;
    char separator = strchr(*url, '?') ? '&' : '?';
    char *extended = curl_maprintf("%s%c%s=%s", *url, separator, name, escaped);
    curl_free(escaped);
    if (!extended)
        return false;
    curl_free(*url);
    *url = extended;
    return true;
}

static const char *route_table_url(enum RouteDataTableSource source, const char *regular,
                                   const char *fallback)
{
    switch (source) {
        case ROUTE_DATA_TABLE_DEFAULT: return regular;
        case ROUTE_DATA_TABLE_FALLBACK: return fallback;
        default: return NULL;
    }
}

static int parse_object_body_or_empty_array(const char *body, json_object **parsed, bool allow_empty_array)
{
    *parsed = NULL;
    if (str_empty(body))
        return ERR_PARAM;
    size_t length = strlen(body);
    if (length >= INT_MAX)
        return ERR_PARAM;
    struct json_tokener *tokener = json_tokener_new();
    if (!tokener)
        return ERR_CURL;
    json_tokener_set_flags(tokener, JSON_TOKENER_STRICT);
    json_object *object = json_tokener_parse_ex(tokener, body, (int)length + 1);
    bool valid = json_tokener_get_error(tokener) == json_tokener_success &&
                 json_tokener_get_parse_end(tokener) >= length &&
                 (json_object_is_type(object, json_type_object) ||
                  (allow_empty_array && json_object_is_type(object, json_type_array) &&
                   json_object_array_length(object) == 0));
    json_tokener_free(tokener);
    if (!valid) {
        json_object_put(object);
        return ERR_PARAM;
    }
    *parsed = object;
    return 0;
}

static int parse_object_body(const char *body, json_object **parsed)
{
    return parse_object_body_or_empty_array(body, parsed, false);
}

static bool is_nonblank_json_string(json_object *value)
{
    return json_object_is_type(value, json_type_string) &&
           strspn(json_object_get_string(value), " \t\r\n\v\f") < (size_t)json_object_get_string_len(value);
}

static bool has_nonblank_string(const json_object *object, const char *name)
{
    json_object *field = NULL;
    return json_object_object_get_ex(object, name, &field) && is_nonblank_json_string(field);
}

static int validate_object_body(const char *body, const char *required_string)
{
    json_object *object;
    int result = parse_object_body(body, &object);
    if (!result && required_string && !has_nonblank_string(object, required_string))
        result = ERR_PARAM;
    json_object_put(object);
    return result;
}

static int bearer_request_with_accept(enum ReqType method, const char *url, const char *body,
                                      const char *accept_header, enum response_format format, size_t *size)
{
    if (!*m_key || strpbrk(m_key, "\r\n"))
        return ERR_PARAM;
    char *authorization = curl_maprintf("Authorization: Bearer %s", m_key);
    if (!authorization)
        return ERR_CURL;
    struct curl_slist *headers = curl_slist_append(NULL, authorization);
    curl_free(authorization);
    if (!headers)
        return ERR_CURL;
    if (body) {
        struct curl_slist *with_json = curl_slist_append(headers, "Content-Type: application/json");
        if (!with_json) {
            curl_slist_free_all(headers);
            return ERR_CURL;
        }
        headers = with_json;
    }
    if (accept_header) {
        struct curl_slist *with_accept = curl_slist_append(headers, accept_header);
        if (!with_accept) {
            curl_slist_free_all(headers);
            return ERR_CURL;
        }
        headers = with_accept;
    }
    int result = transfer_request_with_size(method, url, body, NULL, headers, format, size);
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, (struct curl_slist *)NULL);
    curl_slist_free_all(headers);
    return result;
}

static int bearer_request_format(enum ReqType method, const char *url, const char *body, bool accept_json,
                                 enum response_format format)
{
    return bearer_request_with_accept(method, url, body, accept_json ? "Accept: application/json" : NULL, format, NULL);
}

static int route_bearer_request(enum ReqType method, const char *url, const char *body, bool accept_json)
{
    return bearer_request_format(method, url, body, accept_json, STRICT_JSON);
}

static int route_table_request(enum ReqType method, const char *url, const char *body)
{
    return route_bearer_request(method, url, body, false);
}

int get_route_data_table_config(enum RouteDataTableSource source)
{
    const char *url = route_table_url(source, ROUTES_V5_URL "/datatable/config",
                                     ROUTES_V5_URL "/fallback/datatable/config");
    if (!url)
        return ERR_PARAM;
    return route_table_request(REQ_GET, url, NULL);
}

static int build_route_query(struct byte_buffer *url, const char *endpoint, const json_object *query)
{
    if (!append_text(url, endpoint))
        return ERR_CURL;
    const char *separator = "?";
    json_object_object_foreach(query, name, value) {
        if (!*name || !strcmp(name, "api_key") ||
            strspn(name, "abcdefghijklmnopqrstuvwxyz0123456789_") != strlen(name))
            return ERR_PARAM;
        enum json_type type = json_object_get_type(value);
        if (type != json_type_string && type != json_type_int && type != json_type_boolean)
            return ERR_PARAM;
        const char *text = type == json_type_boolean ? (json_object_get_boolean(value) ? "1" : "0") :
                                                      json_object_get_string(value);
        if (!text)
            return ERR_CURL;
        if (type == json_type_string && strlen(text) != (size_t)json_object_get_string_len(value))
            return ERR_PARAM;
        char *escaped = curl_easy_escape(curl, text, 0);
        bool added = escaped && append_text(url, separator) && append_text(url, name) &&
                     append_text(url, "=") && append_text(url, escaped);
        curl_free(escaped);
        if (!added)
            return ERR_CURL;
        separator = "&";
    }
    return 0;
}

int get_route_data_table_page(enum RouteDataTableSource source, const json_object *query)
{
    const char *endpoint = route_table_url(source, ROUTES_V5_URL "/paginate",
                                          ROUTES_V5_URL "/fallback/paginate");
    if (!endpoint || (query && !json_object_is_type(query, json_type_object)))
        return ERR_PARAM;
    if (!query || json_object_object_length(query) == 0)
        return route_table_request(REQ_GET, endpoint, NULL);

    struct byte_buffer url = {0};
    int result = build_route_query(&url, endpoint, query);
    if (!result)
        result = route_table_request(REQ_GET, url.memory, NULL);
    free(url.memory);
    return result;
}

static int route_collection_request(enum ReqType method, const char *endpoint, const json_object *query,
                                    const char *body)
{
    if ((body && !*body) || (query && !json_object_is_type(query, json_type_object)))
        return ERR_PARAM;
    if (!query || json_object_object_length(query) == 0)
        return request_with_api_key(method, endpoint, NULL, "?", body);

    struct byte_buffer url = {0};
    int result = build_route_query(&url, endpoint, query);
    if (!result)
        result = request_with_api_key(method, url.memory, NULL, "&", body);
    free(url.memory);
    return result;
}

int get_route_list_v4(const json_object *query)
{
    return route_collection_request(REQ_GET, "https://api.route4me.com/api.v4/route.php", query, NULL);
}

int get_routes_v5(const json_object *query, const char *json_filters)
{
    return route_collection_request(REQ_POST, ROUTES_V5_URL, query, json_filters);
}

int get_fallback_routes_v5(const json_object *query)
{
    return route_collection_request(REQ_GET, ROUTES_V5_URL "/fallback", query, NULL);
}

int get_route_list_v5(const json_object *query, const char *json_filters)
{
    return route_collection_request(REQ_POST, ROUTES_V5_URL "/list", query, json_filters);
}

int get_addon_routes_v5(const json_object *query)
{
    return route_collection_request(REQ_GET, "https://wh.route4me.com/modules/webapi/v5.0/routes", query, NULL);
}

int filter_routes_v51(const char *json_filters)
{
    if (str_empty(json_filters))
        return ERR_PARAM;
    return request_with_api_key(REQ_POST, "https://wh.route4me.com/modules/api/v5.1/routes", NULL, "?", json_filters);
}

int get_route_data_table(enum RouteDataTableSource source, const char *filters_json)
{
    const char *url = route_table_url(source, ROUTES_V5_URL "/datatable",
                                     ROUTES_V5_URL "/fallback/datatable");
    if (!url || str_empty(filters_json))
        return ERR_PARAM;
    return route_table_request(REQ_POST, url, filters_json);
}

static int php_response_result(int result, const char *error_message)
{
    json_object *errors = NULL;
    if (!result && json_object_object_get_ex(getJSONResponse(), "errors", &errors) && errors) {
        setCurrentResponse(ERR_API, error_message, strlen(error_message));
        return ERR_API;
    }
    return result;
}

int get_fallback_route_data_table_query_key_v5(const char *filters_json)
{
    if (!*m_key)
        return ERR_PARAM;
    json_object *filters;
    int result = parse_object_body_or_empty_array(filters_json, &filters, true);
    if (result)
        return result;
    json_object_put(filters);
    char *url = url_with_api_key(ROUTES_V5_URL "/fallback/datatable", NULL, "?");
    result = request_json_url_with_headers(REQ_POST, url, filters_json, PHP_JSON_OR_204, false, false);
    curl_free(url);
    return php_response_result(result, "Fallback route table returned errors");
}

int get_schedule_calendar(const struct ScheduleCalendarQuery *query)
{
    if (!query || (query->date_from_string && !*query->date_from_string) ||
        (query->date_to_string && !*query->date_to_string) ||
        (query->orders != 0 && query->orders != 1) ||
        (query->ab != 0 && query->ab != 1) ||
        (query->routes_count != 0 && query->routes_count != 1))
        return ERR_PARAM;
    char *prefix = curl_maprintf("https://api.route4me.com/api/schedule_calendar_data.php"
                                 "?timezone_offset_minutes=%d&orders=%s&ab=%s&routes_count=%s",
                                 query->timezone_offset_minutes, query->orders ? "true" : "false",
                                 query->ab ? "true" : "false", query->routes_count ? "true" : "false");
    if (!prefix)
        return ERR_CURL;
    int result = ERR_CURL;
    if (append_query_filter(&prefix, "date_from_string", query->date_from_string) &&
        append_query_filter(&prefix, "date_to_string", query->date_to_string) &&
        append_query_filter(&prefix, "member_id", query->member_id))
        result = request_with_api_key(REQ_GET, prefix, NULL, "&", NULL);
    curl_free(prefix);
    return result;
}

static int recurring_route_item(enum ReqType method, const char *prefix, const char *id,
                                const char *suffix, const char *body)
{
    if (str_empty(id) || strcmp(id, ".") == 0 || strcmp(id, "..") == 0 ||
        (method == REQ_PUT && str_empty(body)))
        return ERR_PARAM;
    return request_with_api_key(method, prefix, id, suffix, body);
}

int update_schedule(const char *uid, const char *json_body)
{
    return recurring_route_item(REQ_PUT, RECURRING_ROUTES_URL "/schedules/", uid, "?", json_body);
}

int get_route_schedules(void)
{
    return request_with_api_key(REQ_GET, RECURRING_ROUTES_URL "/route-schedules", NULL, "?", NULL);
}

int list_schedules(void)
{
    return request_with_api_key(REQ_GET, RECURRING_ROUTES_URL "/schedules", NULL, "?", NULL);
}

int list_schedules_page(const uint32_t *page, const uint32_t *per_page)
{
    if ((page && !*page) || (per_page && !*per_page))
        return ERR_PARAM;
    char *url = url_with_api_key(RECURRING_ROUTES_URL "/schedules/pagination?with_pagination=true", NULL, "&");
    if (!url)
        return ERR_CURL;
    char page_number[16], page_size[16];
    if (page)
        snprintf(page_number, sizeof(page_number), "%" PRIu32, *page);
    if (per_page)
        snprintf(page_size, sizeof(page_size), "%" PRIu32, *per_page);
    int result = ERR_CURL;
    if (append_query_filter(&url, "page", page ? page_number : NULL) &&
        append_query_filter(&url, "per_page", per_page ? page_size : NULL))
        result = transfer_request(REQ_GET, url, NULL, NULL, NULL, STRICT_JSON);
    curl_free(url);
    return result;
}

int get_schedule(const char *uid)
{
    return recurring_route_item(REQ_GET, RECURRING_ROUTES_URL "/schedules/", uid, "?", NULL);
}

int get_route_schedule(const char *route_id)
{
    return recurring_route_item(REQ_GET, RECURRING_ROUTES_URL "/route-schedules/", route_id, "?", NULL);
}

int get_route_schedule_preview(const char *route_id, const char *start, const char *end)
{
    if (!valid_path_id(route_id) || str_empty(start) || str_empty(end))
        return ERR_PARAM;
    char *url = url_with_api_key(RECURRING_ROUTES_URL "/route-schedules/", route_id, "/preview?");
    if (!url)
        return ERR_CURL;
    int result = ERR_CURL;
    if (append_query_filter(&url, "start", start) && append_query_filter(&url, "end", end))
        result = transfer_request(REQ_GET, url, NULL, NULL, NULL, STRICT_JSON);
    curl_free(url);
    return result;
}

int is_scheduled_route_copy(const char *route_id)
{
    return recurring_route_item(REQ_GET, RECURRING_ROUTES_URL "/scheduled-routes/is-copy/", route_id, "?", NULL);
}

int get_scheduled_route_copies(const char *json_query)
{
    if (str_empty(json_query))
        return ERR_PARAM;
    return request_with_api_key(REQ_POST, RECURRING_ROUTES_URL "/scheduled-routes/get-copies", NULL, "?", json_query);
}

int update_route_schedule(const char *route_id, const char *json_body)
{
    return recurring_route_item(REQ_PUT, RECURRING_ROUTES_URL "/route-schedules/",
                                route_id, "?", json_body);
}

int delete_route_schedule(const char *route_id)
{
    return recurring_route_item(REQ_DELETE, RECURRING_ROUTES_URL "/route-schedules/",
                                route_id, "?", NULL);
}

int delete_route_schedule_items(const char *route_id)
{
    return recurring_route_item(REQ_DELETE, RECURRING_ROUTES_URL "/route-schedules/",
                                route_id, "/items?", NULL);
}

static int recurring_schedule_write(enum ReqType method, const char *endpoint, const char *id,
                                    const char *query_separator, const char *json_body)
{
    if ((method != REQ_DELETE && str_empty(json_body)) || (method != REQ_POST && !valid_path_id(id)))
        return ERR_PARAM;
    char *url = url_with_api_key(endpoint, id, query_separator);
    int result = request_json_url(method, url, json_body, STRICT_JSON, true);
    curl_free(url);
    return result;
}

int create_schedule(const char *json_body)
{
    return recurring_schedule_write(REQ_POST, RECURRING_ROUTES_URL "/schedules", NULL, "?", json_body);
}

int create_route_schedule(const char *json_body)
{
    return recurring_schedule_write(REQ_POST, RECURRING_ROUTES_URL "/route-schedules", NULL, "?", json_body);
}

int create_master_route(const char *json_body)
{
    return recurring_schedule_write(REQ_POST, RECURRING_ROUTES_URL "/master-routes", NULL, "?", json_body);
}

int delete_schedule(const char *uid, int with_routes)
{
    if (with_routes != 0 && with_routes != 1)
        return ERR_PARAM;
    return recurring_schedule_write(REQ_DELETE, RECURRING_ROUTES_URL "/schedules/", uid,
                                    with_routes ? "?with_routes=true&" : "?with_routes=false&", NULL);
}

int replace_route_schedule(const char *route_id, const char *json_body)
{
    return recurring_schedule_write(REQ_PUT, RECURRING_ROUTES_URL "/route-schedules/replace/",
                                    route_id, "?", json_body);
}

static bool optional_schedule_field(const json_object *record, const char *name, enum json_type type)
{
    json_object *field = NULL;
    return !json_object_object_get_ex(record, name, &field) || json_object_is_type(field, type);
}

static bool valid_schedule_record(const json_object *record, bool copy)
{
    if (!json_object_is_type(record, json_type_object) || !optional_schedule_field(record, "schedule_uid", json_type_string))
        return false;
    if (copy)
        return optional_schedule_field(record, "child_route_id", json_type_string) &&
               optional_schedule_field(record, "route_date", json_type_string);
    return optional_schedule_field(record, "route_id", json_type_string) &&
           optional_schedule_field(record, "route_name", json_type_string) &&
           optional_schedule_field(record, "member_id", json_type_int) &&
           optional_schedule_field(record, "vehicle_id", json_type_string) &&
           optional_schedule_field(record, "schedule", json_type_object);
}

static bool valid_bearer_schedule_reply(const json_object *reply, bool copies)
{
    if (!json_object_is_type(reply, json_type_object))
        return false;
    if (copies && !optional_schedule_field(reply, "parent_route_id", json_type_string))
        return false;
    json_object *items = NULL;
    if (!json_object_object_get_ex(reply, copies ? "scheduled_routes" : "data", &items))
        return copies || valid_schedule_record(reply, false);
    if (!json_object_is_type(items, json_type_array))
        return false;
    size_t count = json_object_array_length(items);
    for (size_t i = 0; i < count; ++i) {
        if (!valid_schedule_record(json_object_array_get_idx(items, i), copies))
            return false;
    }
    return true;
}

static int bearer_schedule_request(enum ReqType method, const char *url, const char *body)
{
    int result = bearer_request_format(method, url, body, true, STRICT_200_JSON);
    if (result || valid_bearer_schedule_reply(getJSONResponse(), method == REQ_POST))
        return result;
    json_object_put(current_response.m_json_resp);
    current_response.m_json_resp = NULL;
    const char *message = "Unexpected recurring schedule response";
    setCurrentResponse(ERR_JSON, message, strlen(message));
    return ERR_JSON;
}

int get_scheduled_route_copies_bearer_v5(const char *json_query)
{
    json_object *query;
    int result = parse_object_body(json_query, &query);
    if (result)
        return result;
    bool valid = optional_schedule_field(query, "route_id", json_type_string) &&
                 optional_schedule_field(query, "schedule_id", json_type_string) &&
                 optional_schedule_field(query, "route_date", json_type_string);
    json_object_put(query);
    if (!valid)
        return ERR_PARAM;
    return bearer_schedule_request(REQ_POST, RECURRING_ROUTES_URL "/scheduled-routes/get-copies", json_query);
}

int replace_route_schedule_bearer_v5(const char *route_id, const char *json_body)
{
    if (!valid_path_id(route_id))
        return ERR_PARAM;
    int result = validate_object_body(json_body, NULL);
    if (result)
        return result;
    char *id = curl_easy_escape(curl, route_id, 0);
    if (!id)
        return ERR_CURL;
    char *url = curl_maprintf(RECURRING_ROUTES_URL "/route-schedules/replace/%s", id);
    curl_free(id);
    if (!url)
        return ERR_CURL;
    result = bearer_schedule_request(REQ_PUT, url, json_body);
    curl_free(url);
    return result;
}

int get_route_q(int offset, int limit)
{
    json_object* props = json_object_new_object();
    json_object_object_add(props, "api_key", json_object_new_string(m_key));
    json_object_object_add(props, "offset", json_object_new_int(offset));
    json_object_object_add(props, "limit", json_object_new_int(limit));

    return request_with_owned_query(REQ_GET, R4_API_HOST, props, NULL);
}

int get_multiple_routes(void)
{
    int limit = 10, offset = 0;

    json_object* props = json_object_new_object();
    json_object_object_add(props, "api_key", json_object_new_string(m_key));
    json_object_object_add(props, "limit", json_object_new_int(limit));
    json_object_object_add(props, "offset", json_object_new_int(offset));
    return request_with_owned_query(REQ_GET, R4_API_HOST, props, NULL);
}

int get_route_by_id(const char *route_id)
{
    json_object* props = json_object_new_object();
    json_object_object_add(props, "api_key", json_object_new_string(m_key));
    json_object_object_add(props, "route_id", json_object_new_string(route_id));
    return request_with_owned_query(REQ_GET, ROUTE_HOST, props, NULL);
}

#define ROUTE_STATUS_URL "https://wh.route4me.com/modules/api/v5.0/route-status/"
#define ROUTE_STOP_STATUS_URL "https://wh.route4me.com/modules/api/v5.0/route-stop-status"

int get_route_status_v5(const char *route_id)
{
    if (!valid_path_id(route_id))
        return ERR_PARAM;
    return request_with_api_key(REQ_GET, ROUTE_STATUS_URL, route_id, "?", NULL);
}

int get_route_status_history_v5(const char *route_id, const struct RouteStatusHistoryQuery *query)
{
    if (!valid_path_id(route_id) ||
        (query && query->order_by && strcmp(query->order_by, "asc") && strcmp(query->order_by, "desc")))
        return ERR_PARAM;
    if (!query)
        return request_with_api_key(REQ_GET, ROUTE_STATUS_URL, route_id, "/history?", NULL);

    char *url = url_with_api_key(ROUTE_STATUS_URL, route_id, "/history?");
    if (!url)
        return ERR_CURL;
    char start[32], end[32];
    if (query->start)
        snprintf(start, sizeof(start), "%" PRId64, *query->start);
    if (query->end)
        snprintf(end, sizeof(end), "%" PRId64, *query->end);
    int result = ERR_CURL;
    if (append_query_filter(&url, "order_by", query->order_by) &&
        append_query_filter(&url, "start", query->start ? start : NULL) &&
        append_query_filter(&url, "end", query->end ? end : NULL))
        result = transfer_request(REQ_GET, url, NULL, NULL, NULL, STRICT_JSON);
    curl_free(url);
    return result;
}

int rollback_route_status_v5(const char *route_id)
{
    if (!valid_path_id(route_id))
        return ERR_PARAM;
    return request_with_api_key(REQ_GET, ROUTE_STATUS_URL, route_id, "/rollback?", NULL);
}

int update_route_status_v5(const char *route_id, const char *json_body)
{
    if (!valid_path_id(route_id) || str_empty(json_body))
        return ERR_PARAM;
    return request_with_api_key(REQ_POST, ROUTE_STATUS_URL, route_id, "?", json_body);
}

int set_planned_route_status_v5(const char *json_body)
{
    if (str_empty(json_body))
        return ERR_PARAM;
    return request_with_api_key(REQ_POST, ROUTE_STATUS_URL "planned", NULL, "?", json_body);
}

int update_route_stop_status_v5(const char *json_body)
{
    if (str_empty(json_body))
        return ERR_PARAM;
    char *url = url_with_api_key(ROUTE_STOP_STATUS_URL, NULL, "?");
    int result = request_json_url(REQ_POST, url, json_body, STRICT_JSON, true);
    curl_free(url);
    return result;
}

static bool valid_v5_status_response(json_object *reply)
{
    json_object *status = NULL, *code = NULL, *success = NULL;
    return json_object_is_type(reply, json_type_object) &&
           (!json_object_object_get_ex(reply, "status", &status) || json_object_is_type(status, json_type_boolean)) &&
           (!json_object_object_get_ex(reply, "status_code", &code) || !code ||
            (json_object_is_type(code, json_type_int) && json_object_get_int64(code) >= INT32_MIN &&
             json_object_get_uint64(code) <= INT32_MAX)) &&
           (!json_object_object_get_ex(reply, "is_success_status_code", &success) ||
            json_object_is_type(success, json_type_boolean));
}

int update_route_stop_status_bearer_v5(const char *json_body, long *http_status)
{
    if (http_status)
        *http_status = 0;
    json_object *payload, *ids = NULL;
    int result = parse_object_body(json_body, &payload);
    if (result)
        return result;
    bool valid = has_nonblank_string(payload, "status") &&
                 json_object_object_get_ex(payload, "destination_ids", &ids) &&
                 json_object_is_type(ids, json_type_array) && json_object_array_length(ids) > 0;
    for (size_t i = 0; valid && i < json_object_array_length(ids); ++i) {
        json_object *id = json_object_array_get_idx(ids, i);
        valid = json_object_is_type(id, json_type_int) && json_object_get_int64(id) > 0 &&
                json_object_get_uint64(id) <= INT64_MAX;
    }
    json_object_put(payload);
    if (!valid)
        return ERR_PARAM;

    result = bearer_request_format(REQ_POST, ROUTE_STOP_STATUS_URL, json_body, true, V5_STATUS_RESPONSE);
    if (http_status && (result == 0 || result == ERR_CURL_RESP || result == ERR_JSON))
        curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, http_status);
    if (result)
        return result;
    json_object *reply = getJSONResponse();
    if (valid_v5_status_response(reply))
        return 0;
    json_object_put(reply);
    current_response.m_json_resp = NULL;
    const char message[] = "Expected a route stop status response object";
    setCurrentResponse(ERR_JSON, message, sizeof(message) - 1);
    return ERR_JSON;
}

int get_route_tracking_history(const char *route_id)
{
    if (str_empty(route_id))
        return ERR_PARAM;
    return request_with_api_key(REQ_GET,
        "https://api.route4me.com/api.v4/route.php?device_tracking_history=1&route_id=",
        route_id, "&", NULL);
}

static char *device_history_url(const char *endpoint, const char *route_id, const char *period,
                                int64_t member_id, bool json, const int64_t *from, const int64_t *to)
{
    char *url = url_with_api_key(endpoint, route_id, "&");
    if (!url)
        return NULL;
    char member[32], start[32], end[32];
    if (member_id)
        snprintf(member, sizeof(member), "%" PRId64, member_id);
    if (from)
        snprintf(start, sizeof(start), "%" PRId64, *from);
    if (to)
        snprintf(end, sizeof(end), "%" PRId64, *to);
    if (append_query_filter(&url, "time_period", period) &&
        append_query_filter(&url, "member_id", member_id ? member : NULL) &&
        append_query_filter(&url, "format", json ? "json" : NULL) &&
        append_query_filter(&url, "start_date", from ? start : NULL) &&
        append_query_filter(&url, "end_date", to ? end : NULL))
        return url;
    curl_free(url);
    return NULL;
}

static int route_device_history_request(const char *endpoint, const char *route_id, const char *period,
                                        const struct DeviceHistoryDateRange *range, int64_t member_id)
{
    if (str_empty(route_id) || str_empty(period) || (strcmp(period, "custom") == 0) != (range != NULL) ||
        (range && range->start_date > range->end_date))
        return ERR_PARAM;
    char *url = device_history_url(endpoint, route_id, period, member_id, member_id != 0,
                                   range ? &range->start_date : NULL, range ? &range->end_date : NULL);
    if (!url)
        return ERR_CURL;
    int result = transfer_request(REQ_GET, url, NULL, NULL, NULL, STRICT_JSON);
    curl_free(url);
    return result;
}

#define DEVICE_HISTORY_ENDPOINT "https://api.route4me.com/api/track/get_device_location.php?route_id="

int get_device_location_history_v4(const char *route_id, const char *period, const int64_t *start_date,
                                   const int64_t *end_date, enum DeviceLocationHistoryResult view)
{
    if (!*m_key || str_empty(route_id) || str_empty(period) ||
        (view != DEVICE_HISTORY_FULL_RESPONSE && view != DEVICE_HISTORY_NONEMPTY_DATA) ||
        (strcmp(period, "custom") == 0) != (start_date != NULL || end_date != NULL) ||
        (start_date && end_date && *start_date > *end_date))
        return ERR_PARAM;
    bool nonempty = view == DEVICE_HISTORY_NONEMPTY_DATA;
    char *url = device_history_url(DEVICE_HISTORY_ENDPOINT, route_id, period, 0, true, start_date, end_date);
    if (!url)
        return ERR_CURL;
    int result = request_json_url_with_headers(REQ_GET, url, NULL, V5_STATUS_RESPONSE, false, nonempty);
    curl_free(url);
    if (result || !nonempty)
        return result;
    json_object *locations = NULL;
    if (!json_object_object_get_ex(getJSONResponse(), "data", &locations) ||
        !json_object_is_type(locations, json_type_array)) {
        json_object_put(current_response.m_json_resp);
        current_response.m_json_resp = NULL;
        setCurrentResponse(ERR_JSON, "Expected a device history data array", sizeof("Expected a device history data array") - 1);
        return ERR_JSON;
    }
    if (!json_object_array_length(locations)) {
        json_object_put(current_response.m_json_resp);
        current_response.m_json_resp = NULL;
    }
    return 0;
}

int get_route_device_history(const char *route_id, const char *time_period,
                             const struct DeviceHistoryDateRange *range)
{
    return route_device_history_request("https://api.route4me.com/get_device_location.php?route_id=",
                                        route_id, time_period, range, 0);
}

int get_member_route_device_history(int64_t member_id, const char *route_id, const char *time_period,
                                    const struct DeviceHistoryDateRange *range)
{
    if (member_id <= 0)
        return ERR_PARAM;
    return route_device_history_request(DEVICE_HISTORY_ENDPOINT,
                                        route_id, time_period, range, member_id);
}

int get_route_path_points(const char *route_id, const char *route_path_output)
{
    json_object* props = json_object_new_object();
    json_object_object_add(props, "api_key", json_object_new_string(m_key));
    json_object_object_add(props, "route_id", json_object_new_string(route_id));
    json_object_object_add(props, "route_path_output", json_object_new_string(route_path_output));
    return request_with_owned_query(REQ_GET, ROUTE_HOST, props, NULL);
}

int get_route_directions(const char *route_id, int directions)
{
    json_object* props = json_object_new_object();
    json_object_object_add(props, "api_key", json_object_new_string(m_key));
    json_object_object_add(props, "route_id", json_object_new_string(route_id));
    json_object_object_add(props, "directions", json_object_new_int(directions));
    return request_with_owned_query(REQ_GET, ROUTE_HOST, props, NULL);
}

#define V4_ROUTE_URL "https://api.route4me.com/api.v4/route.php"

static int route_object_result(int result)
{
    if (result || json_object_is_type(getJSONResponse(), json_type_object))
        return result;
    json_object_put(current_response.m_json_resp);
    current_response.m_json_resp = NULL;
    const char message[] = "Expected a route object";
    setCurrentResponse(ERR_JSON, message, sizeof(message) - 1);
    return ERR_JSON;
}

int request_route_geometry_v4(enum RouteGeometryOperation operation, const char *route_id, const char *json_body)
{
    static const char *const flags[] = {
        [ROUTE_GEOMETRY_POINTS] = "route_path_output=Points",
        [ROUTE_GEOMETRY_COMPRESSED_POINTS] = "route_path_output=Points&compress_path_points=true",
        [ROUTE_GEOMETRY_DIRECTIONS] = "directions=1",
        [ROUTE_GEOMETRY_RECOMPUTE] = "recompute_directions=1"
    };
    if ((unsigned)operation >= sizeof(flags) / sizeof(flags[0]) || !*m_key || str_empty(route_id))
        return ERR_PARAM;
    int result = validate_object_body(json_body, NULL);
    if (result)
        return result;
    char *key = curl_easy_escape(curl, m_key, 0);
    char *id = curl_easy_escape(curl, route_id, 0);
    char *url = NULL;
    enum ReqType method = operation == ROUTE_GEOMETRY_RECOMPUTE ? REQ_PUT : REQ_POST;
    if (id && key) {
        if (method == REQ_PUT)
            url = curl_maprintf(V4_ROUTE_URL "?route_id=%s&api_key=%s&%s", id, key, flags[operation]);
        else
            url = curl_maprintf(V4_ROUTE_URL "?api_key=%s&route_id=%s&%s", key, id, flags[operation]);
    }
    curl_free(id);
    curl_free(key);
    result = request_json_url(method, url, json_body, STRICT_2XX_JSON, false);
    curl_free(url);
    return route_object_result(result);
}

/* Apache's UTF-8 form encoder leaves '*' literal and escapes '~' in both
 * UrlEncodedFormEntity and URIBuilder query parameters. */
static bool append_encoded_form_value(struct byte_buffer *out, const char *value, const char *safe)
{
    static const char hex[] = "0123456789ABCDEF";
    while (*value) {
        size_t run = strspn(value, safe);
        if (run && append_bytes(out, value, 1, run) != run)
            return false;
        value += run;
        if (!*value)
            break;
        unsigned char byte = (unsigned char)*value++;
        if (byte == ' ') {
            if (!append_text(out, "+"))
                return false;
        } else {
            char escaped[] = {'%', hex[byte >> 4], hex[byte & 15]};
            if (append_bytes(out, escaped, 1, sizeof(escaped)) != sizeof(escaped))
                return false;
        }
    }
    return true;
}

static const char java_form_chars[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-.*";

int rename_route_v4(const char *route_id, const char *route_name)
{
    if (!*m_key || str_empty(route_id) || str_empty(route_name))
        return ERR_PARAM;
    struct byte_buffer url = {0}, form = {0};
    struct curl_slist *headers = NULL;
    int result = ERR_CURL;
    if (!append_text(&url, "https://api.route4me.com/actions/route/rename_route.php?format=json&api_key=") ||
        !append_encoded_form_value(&url, m_key, java_form_chars) || !append_text(&form, "route_name=") ||
        !append_encoded_form_value(&form, route_name, java_form_chars) || !append_text(&form, "&route_id=") ||
        !append_encoded_form_value(&form, route_id, java_form_chars))
        goto done;
    headers = curl_slist_append(NULL, "Content-Type: application/x-www-form-urlencoded; charset=UTF-8");
    if (headers) {
        result = transfer_request(REQ_POST, url.memory, form.memory, NULL, headers, ROUTE_RENAME_RESPONSE);
        curl_easy_setopt(curl, CURLOPT_HTTPHEADER, (struct curl_slist *)NULL);
    }
done:
    curl_slist_free_all(headers);
    free(form.memory);
    free(url.memory);
    if (result)
        return result;
    json_object *reply = getJSONResponse(), *success = NULL, *error = NULL;
    if (!reply)
        return 0;
    if (json_object_is_type(reply, json_type_object)) {
        json_object_object_get_ex(reply, "success", &success);
        json_object_object_get_ex(reply, "error", &error);
        if ((!success || json_object_is_type(success, json_type_boolean)) &&
            (!error || json_object_is_type(error, json_type_string)))
            return 0;
    }
    const char message[] = "Expected a route rename status object or null";
    json_object_put(current_response.m_json_resp);
    current_response.m_json_resp = NULL;
    setCurrentResponse(ERR_JSON, message, sizeof(message) - 1);
    return ERR_JSON;
}

int get_route_query(const char *route_id, const char *query)
{
    json_object* props = json_object_new_object();
    json_object_object_add(props, "api_key", json_object_new_string(m_key));
    json_object_object_add(props, "route_id", json_object_new_string(route_id));
    json_object_object_add(props, "query", json_object_new_string(query));
    return request_with_owned_query(REQ_GET, ROUTE_HOST, props, NULL);
}

int update_route(const char *route_id, const char *dest_id, char *data)
{
    json_object* props = json_object_new_object();
    json_object_object_add(props, "api_key", json_object_new_string(m_key));
    json_object_object_add(props, "route_id", json_object_new_string(route_id));
    json_object_object_add(props, "route_destination_id", json_object_new_string(dest_id));
    return request_with_owned_query(REQ_PUT, ROUTE_HOST, props, data);
}

int duplicate_route(const char *route_id, const char *to)
{
    json_object* props = json_object_new_object();
    json_object_object_add(props, "api_key", json_object_new_string(m_key));
    json_object_object_add(props, "route_id", json_object_new_string(route_id));
    json_object_object_add(props, "to", json_object_new_string(to));
    return request_with_owned_query(REQ_GET, DUPLICATE_ROUTE, props, NULL);
}

int delete_route(const char *route_id)
{
    json_object* props = json_object_new_object();
    json_object_object_add(props, "api_key", json_object_new_string(m_key));
    json_object_object_add(props, "route_id", json_object_new_string(route_id));
    return request_with_owned_query(REQ_DELETE, ROUTE_HOST, props, NULL);
}

#define MERGE_ROUTES_URL "https://api.route4me.com/actions/merge_routes.php"

/* json-c renders the decimal separator independently of the caller's locale. */
static char *escaped_coordinate(double coordinate)
{
    json_object *number = json_object_new_double(coordinate);
    if (!number)
        return NULL;
    const char *decimal = json_object_get_string(number);
    char *escaped = decimal ? curl_easy_escape(curl, decimal, 0) : NULL;
    json_object_put(number);
    return escaped;
}

int merge_routes(const char *route_ids, const char *depot_address, struct MapPoint point, int remove_origin)
{
    if (str_empty(route_ids) || !strchr(route_ids, ',') || *route_ids == ',' ||
        route_ids[strlen(route_ids) - 1] == ',' || strstr(route_ids, ",,") || str_empty(depot_address) ||
        !(point.lat >= -90 && point.lat <= 90 && point.lng >= -180 && point.lng <= 180) ||
        (remove_origin != 0 && remove_origin != 1))
        return ERR_PARAM;

    char *ids = curl_easy_escape(curl, route_ids, 0);
    char *address = curl_easy_escape(curl, depot_address, 0);
    char *lat = escaped_coordinate(point.lat);
    char *lng = escaped_coordinate(point.lng);
    char *body = NULL;
    if (ids && address && lat && lng)
        body = curl_maprintf("route_ids=%s&depot_address=%s&remove_origin=%s&depot_lat=%s&depot_lng=%s",
                             ids, address, remove_origin ? "True" : "False", lat, lng);
    curl_free(lng);
    curl_free(lat);
    curl_free(address);
    curl_free(ids);
    if (!body)
        return ERR_CURL;

    char *url = url_with_api_key(MERGE_ROUTES_URL, NULL, "?");
    /* POSTFIELDS supplies the form's application/x-www-form-urlencoded content type. */
    int result = url ? transfer_request(REQ_POST, url, body, NULL, NULL, STRICT_JSON) : ERR_CURL;
    curl_free(url);
    curl_free(body);
    return result;
}

int merge_routes_by_ids(json_object *route_ids)
{
    if (!json_object_is_type(route_ids, json_type_array) || json_object_array_length(route_ids) < 2)
        return ERR_PARAM;
    size_t count = json_object_array_length(route_ids);
    for (size_t i = 0; i < count; ++i) {
        json_object *id = json_object_array_get_idx(route_ids, i);
        if (!json_object_is_type(id, json_type_string) || json_object_get_string_len(id) == 0)
            return ERR_PARAM;
    }
    const char *body = json_object_to_json_string_ext(route_ids, JSON_C_TO_STRING_PLAIN);
    return body ? request_with_api_key(REQ_POST, MERGE_ROUTES_URL, NULL, "?", body) : ERR_CURL;
}

int share_routes(const char *route_id, const char *email, const char *format)
{
    json_object* props = json_object_new_object();
    json_object_object_add(props, "api_key", json_object_new_string(m_key));
    json_object_object_add(props, "route_id", json_object_new_string(route_id));
    json_object_object_add(props, "format", json_object_new_string(format));

    const struct form_field fields[] = {{"recipient_email", email, false}};
    int result = post_form(SHARE_HOST, props, fields, 1, NULL);
    json_object_put(props);
    return result;
}

#define DESTINATION_ADDRESS_URL "https://api.route4me.com/api.v4/address.php"

static int php_destination_put(const char *route_id, const int64_t *destination_id,
                               const char *body, const char *header)
{
    static const char safe[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-.";
    if (!*m_key || (header && (!strchr(header, ':') || strpbrk(header, "\r\n"))))
        return ERR_PARAM;
    struct byte_buffer url = {0};
    struct curl_slist *headers = NULL;
    int result = ERR_CURL;
    if (!append_text(&url, DESTINATION_ADDRESS_URL "?"))
        goto done;
    if (route_id && (!append_text(&url, "route_id=") || !append_encoded_form_value(&url, route_id, safe) ||
                     !append_text(&url, "&")))
        goto done;
    if (destination_id) {
        char field[64];
        snprintf(field, sizeof(field), "route_destination_id=%" PRId64 "&", *destination_id);
        if (!append_text(&url, field))
            goto done;
    }
    if (!append_text(&url, "api_key=") || !append_encoded_form_value(&url, m_key, safe))
        goto done;
    if (header && !(headers = curl_slist_append(NULL, header)))
        goto done;
    result = transfer_request(REQ_PUT, url.memory, body, NULL, headers, PHP_JSON_OR_204);
    if (headers)
        curl_easy_setopt(curl, CURLOPT_HTTPHEADER, (struct curl_slist *)NULL);
done:
    curl_slist_free_all(headers);
    free(url.memory);
    return php_response_result(result, "Route destination update returned errors");
}

int set_route_address_flags_v4(const char *route_id, const int64_t *destination_id,
                               const int *visited, const int *departed)
{
    if ((visited && *visited != 0 && *visited != 1) || (departed && *departed != 0 && *departed != 1))
        return ERR_PARAM;
    if (!visited && !departed)
        return php_destination_put(route_id, destination_id, "[]", NULL);
    char body[64];
    snprintf(body, sizeof(body), "{%s%s%s%s%s}", visited ? "\"is_visited\":" : "",
             visited ? (*visited ? "true" : "false") : "", visited && departed ? "," : "",
             departed ? "\"is_departed\":" : "", departed ? (*departed ? "true" : "false") : "");
    return php_destination_put(route_id, destination_id, body, NULL);
}

int update_route_address_collection_v4(const char *route_id, const int64_t *destination_id,
                                       const json_object *parameters, const json_object *addresses, const char *header)
{
    if ((parameters && !json_object_is_type(parameters, json_type_object)) ||
        (addresses && !json_object_is_type(addresses, json_type_array)))
        return ERR_PARAM;
    const char *params = "null";
    if (parameters)
        params = json_object_object_length(parameters) ? json_object_to_json_string_ext(parameters, JSON_C_TO_STRING_PLAIN) : "[]";
    const char *items = addresses ? json_object_to_json_string_ext(addresses, JSON_C_TO_STRING_PLAIN) : "null";
    char *body = params && items ? curl_maprintf("{\"parameters\":%s,\"addresses\":%s}", params, items) : NULL;
    if (!body)
        return ERR_CURL;
    int result = php_destination_put(route_id, destination_id, body, header);
    curl_free(body);
    return result;
}

static char *destination_address_url(const char *route_id, int64_t destination_id)
{
    char prefix[sizeof(DESTINATION_ADDRESS_URL "?route_destination_id=9223372036854775807&route_id=")];
    snprintf(prefix, sizeof(prefix), DESTINATION_ADDRESS_URL "?route_destination_id=%" PRId64 "&route_id=",
             destination_id);
    return url_with_api_key(prefix, route_id, "&");
}

static int destination_address_request(enum ReqType method, const char *route_id,
                                       int64_t destination_id, const char *json_body)
{
    if (str_empty(route_id) || destination_id <= 0)
        return ERR_PARAM;
    char *url = destination_address_url(route_id, destination_id);
    int result = request_json_url(method, url, json_body, STRICT_JSON, false);
    curl_free(url);
    return result;
}

int get_route_destination_address(const char *route_id, int64_t destination_id)
{
    return destination_address_request(REQ_GET, route_id, destination_id, NULL);
}

int update_route_destination_address(const char *route_id, int64_t destination_id, const char *json_body)
{
    if (str_empty(json_body))
        return ERR_PARAM;
    return destination_address_request(REQ_PUT, route_id, destination_id, json_body);
}

int remove_route_destination_v4(const char *route_id, int64_t destination_id, int *deleted)
{
    if (deleted)
        *deleted = -1;
    if (!*m_key || str_empty(route_id) || destination_id <= 0)
        return ERR_PARAM;
    char suffix[sizeof("&route_destination_id=9223372036854775807&api_key=")];
    snprintf(suffix, sizeof(suffix), "&route_destination_id=%" PRId64 "&api_key=", destination_id);
    struct byte_buffer url = {0};
    int result = ERR_CURL;
    if (append_text(&url, DESTINATION_ADDRESS_URL "?route_id=") &&
        append_encoded_form_value(&url, route_id, java_form_chars) && append_text(&url, suffix) &&
        append_encoded_form_value(&url, m_key, java_form_chars))
        result = transfer_request(REQ_DELETE, url.memory, NULL, NULL, NULL, ROUTE_DESTINATION_REMOVAL_RESPONSE);
    free(url.memory);
    if (result || !deleted)
        return result;
    json_object *field = NULL;
    if (json_object_object_get_ex(getJSONResponse(), "deleted", &field) && field) {
        if (!json_object_is_type(field, json_type_boolean)) {
            const char message[] = "Expected a boolean deleted acknowledgement";
            setCurrentResponse(ERR_JSON, message, sizeof(message) - 1);
            return ERR_JSON;
        }
        *deleted = json_object_get_boolean(field);
    }
    return 0;
}

int remove_optimization_destination_v4(const char *optimization_id, int64_t destination_id)
{
    if (str_empty(optimization_id) || destination_id <= 0)
        return ERR_PARAM;
    char suffix[sizeof("&route_destination_id=9223372036854775807&")];
    snprintf(suffix, sizeof(suffix), "&route_destination_id=%" PRId64 "&", destination_id);
    return request_with_api_key(REQ_DELETE, DESTINATION_ADDRESS_URL "?optimization_problem_id=",
                                optimization_id, suffix, NULL);
}

#define V4_ROUTE_BY_ID_URL V4_ROUTE_URL "?route_id="

int add_route_destinations(const char *route_id, json_object *envelope)
{
    json_object *addresses = NULL, *optimal = NULL;
    if (!*m_key || str_empty(route_id) || !json_object_is_type(envelope, json_type_object) ||
        !json_object_object_get_ex(envelope, "addresses", &addresses) ||
        !json_object_is_type(addresses, json_type_array) ||
        (json_object_object_get_ex(envelope, "optimal_position", &optimal) &&
         !json_object_is_type(optimal, json_type_boolean)))
        return ERR_PARAM;
    const char *body = json_object_to_json_string_ext(envelope, JSON_C_TO_STRING_PLAIN);
    if (!body)
        return ERR_CURL;
    int result = request_with_api_key_format(REQ_PUT, V4_ROUTE_BY_ID_URL, route_id, "&", body, STRICT_2XX_JSON);
    return route_object_result(result);
}

static int join_ids(struct byte_buffer *joined, const char *const ids[], size_t count)
{
    if (!ids || !count)
        return ERR_PARAM;
    for (size_t i = 0; i < count; ++i) {
        const char *id = ids[i];
        if (!id || !id[strspn(id, " \t\r\n\v\f")] || strchr(id, ','))
            return ERR_PARAM;
        if ((i && !append_text(joined, ",")) || !append_text(joined, id))
            return ERR_CURL;
    }
    return 0;
}

static int delete_selected_routes(const char *const route_ids[], size_t count, bool v5)
{
    struct byte_buffer ids = {0};
    int result = join_ids(&ids, route_ids, count);
    if (result)
        goto done;
    if (v5) {
        char *escaped = curl_easy_escape(curl, ids.memory, 0);
        char *url = escaped ? curl_maprintf(ROUTES_V5_URL "/delete?route_id=%s", escaped) : NULL;
        curl_free(escaped);
        result = url ? route_bearer_request(REQ_DELETE, url, "{}", true) : ERR_CURL;
        curl_free(url);
    } else {
        result = request_with_api_key(REQ_DELETE, V4_ROUTE_BY_ID_URL, ids.memory, "&", NULL);
    }
done:
    free(ids.memory);
    return result;
}

int delete_routes_v4(const char *const route_ids[], size_t count)
{
    return delete_selected_routes(route_ids, count, false);
}

int delete_routes_v5(const char *const route_ids[], size_t count)
{
    return delete_selected_routes(route_ids, count, true);
}

int delete_route_destinations_v4(const char *const destination_ids[], size_t count)
{
    if (!*m_key)
        return ERR_PARAM;
    struct byte_buffer ids = {0};
    int result = join_ids(&ids, destination_ids, count);
    if (result) {
        free(ids.memory);
        return result;
    }
    char *url = url_with_api_key("https://api.route4me.com/actions/route/delete_route_destination.php?format=json",
                                 NULL, "&");
    curl_mime *form = curl_mime_init(curl);
    curl_mimepart *part = form ? curl_mime_addpart(form) : NULL;
    struct curl_slist *headers = curl_slist_append(NULL, "Accept: application/json");
    result = ERR_CURL;
    if (url && headers && part && curl_mime_name(part, "route_destination_ids") == CURLE_OK &&
        curl_mime_data(part, ids.memory, ids.size) == CURLE_OK) {
        result = transfer_request(REQ_POST, url, NULL, form, headers, PHP_JSON_OR_204);
        curl_easy_setopt(curl, CURLOPT_MIMEPOST, (curl_mime *)NULL);
        curl_easy_setopt(curl, CURLOPT_HTTPHEADER, (struct curl_slist *)NULL);
    }
    curl_mime_free(form);
    curl_slist_free_all(headers);
    curl_free(url);
    free(ids.memory);
    return php_response_result(result, "Route destination deletion returned errors");
}

int resequence_route_v4(const char *route_id, const int64_t *destination_id, const char *json_body)
{
    if (str_empty(route_id) || (destination_id && *destination_id <= 0) || str_empty(json_body))
        return ERR_PARAM;
    char suffix[sizeof("&route_destination_id=9223372036854775807&")] = "&";
    if (destination_id)
        snprintf(suffix, sizeof(suffix), "&route_destination_id=%" PRId64 "&", *destination_id);
    return request_with_api_key(REQ_PUT, V4_ROUTE_BY_ID_URL, route_id, suffix, json_body);
}

int move_route_destination(const char *to_route_id, int64_t destination_id, const int64_t *after_destination_id)
{
    if (str_empty(to_route_id) || destination_id <= 0 || (after_destination_id && *after_destination_id <= 0))
        return ERR_PARAM;
    char *escaped = curl_easy_escape(curl, to_route_id, 0);
    if (!escaped)
        return ERR_CURL;
    char after[sizeof("&after_destination_id=9223372036854775807")] = "";
    if (after_destination_id)
        snprintf(after, sizeof(after), "&after_destination_id=%" PRId64, *after_destination_id);
    char *body = curl_maprintf("to_route_id=%s&route_destination_id=%" PRId64 "%s", escaped, destination_id, after);
    curl_free(escaped);
    if (!body)
        return ERR_CURL;

    char *url = url_with_api_key("https://api.route4me.com/actions/route/move_route_destination.php", NULL, "?");
    int result = ERR_CURL;
    if (url) {
        /* libcurl sets application/x-www-form-urlencoded for a POSTFIELDS body. */
        result = transfer_request(REQ_POST, url, body, NULL, NULL, STRICT_JSON);
        curl_free(url);
    }
    curl_free(body);
    return result;
}

int reoptimize_route_v3(const char *route_id, int disable_optimization, const char *criterion)
{
    if (str_empty(route_id) || str_empty(criterion) || (disable_optimization != 0 && disable_optimization != 1))
        return ERR_PARAM;
    const char *suffix = disable_optimization ? "&disable_optimization=1&" : "&disable_optimization=0&";
    char *url = url_with_api_key("https://api.route4me.com/api.v3/route/reoptimize_2.php?route_id=",
                                 route_id, suffix);
    if (!url)
        return ERR_CURL;
    int result = ERR_CURL;
    if (append_query_filter(&url, "optimize", criterion))
        result = transfer_request(REQ_GET, url, NULL, NULL, NULL, STRICT_JSON);
    curl_free(url);
    return result;
}

int reoptimize_route_v4(const char *route_id, const int *remaining, const char *json_body)
{
    if (str_empty(route_id) || (remaining && *remaining != 0 && *remaining != 1) || (json_body && !*json_body))
        return ERR_PARAM;
    const char *suffix = "&reoptimize=1&";
    if (remaining)
        suffix = *remaining ? "&reoptimize=1&remaining=1&" : "&reoptimize=1&remaining=0&";
    return request_with_api_key(REQ_PUT, V4_ROUTE_BY_ID_URL, route_id, suffix, json_body);
}

int optimize_route_by_criteria_v4(const char *route_id, const char *json_settings)
{
    if (str_empty(route_id) || str_empty(json_settings))
        return ERR_PARAM;
    return request_with_api_key(REQ_PUT, V4_ROUTE_BY_ID_URL, route_id, "&", json_settings);
}

static char *route_address_flag_url(const char *endpoint, const char *flag, const char *route_id,
                                    int64_t address_id, int value, const int64_t *member_id)
{
    char member[sizeof("member_id=9223372036854775807&")] = "";
    if (member_id)
        snprintf(member, sizeof(member), "member_id=%" PRId64 "&", *member_id);
    char query[sizeof("&address_id=9223372036854775807&is_departed=1&") + sizeof(member)];
    snprintf(query, sizeof(query), "&address_id=%" PRId64 "&%s=%d&%s", address_id, flag, value, member);
    return url_with_api_key(endpoint, route_id, query);
}

static int set_route_address_flag(enum ReqType method, const char *endpoint, const char *flag, const char *route_id,
                                  int64_t address_id, int value, const int64_t *member_id)
{
    if (str_empty(route_id) || address_id <= 0 || (value != 0 && value != 1) || (member_id && *member_id <= 0))
        return ERR_PARAM;
    char *url = route_address_flag_url(endpoint, flag, route_id, address_id, value, member_id);
    int result = request_json_url(method, url, NULL, STRICT_JSON, false);
    curl_free(url);
    return result;
}

#define VISITED_ACTION_URL "https://api.route4me.com/actions/address/update_address_visited.php?route_id="

int set_route_address_visited(const char *route_id, int64_t address_id, int visited, const int64_t *member_id)
{
    return set_route_address_flag(REQ_GET, VISITED_ACTION_URL, "is_visited", route_id, address_id, visited, member_id);
}

int set_route_address_departed(const char *route_id, int64_t address_id, int departed, const int64_t *member_id)
{
    return set_route_address_flag(REQ_GET, "https://api.route4me.com/api/route/mark_address_departed.php?route_id=",
                                  "is_departed", route_id, address_id, departed, member_id);
}

int update_route_address_departure(const char *route_id, int64_t address_id, int departed, int64_t member_id)
{
    return set_route_address_flag(REQ_PUT, "https://api.route4me.com/api/route/mark_address_departed.php?route_id=",
                                  "is_departed", route_id, address_id, departed, &member_id);
}

static int update_destination_flag(const char *route_id, int64_t destination_id, const char *flag, int value)
{
    if (str_empty(route_id) || destination_id <= 0 || (value != 0 && value != 1))
        return ERR_PARAM;
    char suffix[sizeof("&route_destination_id=9223372036854775807&is_departed=1&")];
    snprintf(suffix, sizeof(suffix), "&route_destination_id=%" PRId64 "&%s=%d&", destination_id, flag, value);
    return request_with_api_key(REQ_PUT, DESTINATION_ADDRESS_URL "?route_id=", route_id, suffix, NULL);
}

int set_route_destination_visited_v4(const char *route_id, int64_t destination_id, int visited)
{
    return update_destination_flag(route_id, destination_id, "is_visited", visited);
}

int set_route_destination_departed_v4(const char *route_id, int64_t destination_id, int departed)
{
    return update_destination_flag(route_id, destination_id, "is_departed", departed);
}

/* The bodyless action returns a status object. A JSON flag update returns the address. */
static int put_destination_visit(char *url, const char *body)
{
    int result = request_json_url_with_headers(REQ_PUT, url, body, STRICT_2XX_JSON, true, true);
    curl_free(url);
    if (result)
        return result;
    json_object *reply = getJSONResponse(), *status = NULL;
    if (!json_object_is_type(reply, json_type_object) ||
        (!body && (!json_object_object_get_ex(reply, "status", &status) || !json_object_is_type(status, json_type_boolean)))) {
        const char *message = body ? "Expected an updated route destination object" : "Expected a boolean address visit status";
        json_object_put(current_response.m_json_resp);
        current_response.m_json_resp = NULL;
        setCurrentResponse(ERR_JSON, message, strlen(message));
        return ERR_JSON;
    }
    return 0;
}

int update_route_address_visit(const char *route_id, int64_t address_id, int visited, int64_t member_id)
{
    if (!*m_key || str_empty(route_id) || address_id <= 0 || member_id <= 0 || (visited != 0 && visited != 1))
        return ERR_PARAM;
    char *url = route_address_flag_url(VISITED_ACTION_URL, "is_visited", route_id, address_id, visited, &member_id);
    return put_destination_visit(url, NULL);
}

int update_route_address_visited_raw(const char *route_id, const char *address_id, int visited,
                                     int64_t member_id, size_t *response_size, long *http_status)
{
    if (http_status)
        *http_status = 0;
    if (!response_size)
        return ERR_PARAM;
    *response_size = 0;
    if (!*m_key || str_empty(route_id) || str_empty(address_id) || (visited != 0 && visited != 1))
        return ERR_PARAM;

    char *key = curl_easy_escape(curl, m_key, 0);
    char *route = curl_easy_escape(curl, route_id, 0);
    char *address = curl_easy_escape(curl, address_id, 0);
    char *url = NULL;
    if (key && route && address)
        url = curl_maprintf("https://api.route4me.com/api/address/update_address_visited.php"
                            "?api_key=%s&route_id=%s&address_id=%s&is_visited=%d&member_id=%" PRId64,
                            key, route, address, visited, member_id);
    curl_free(key);
    curl_free(route);
    curl_free(address);
    if (!url)
        return ERR_CURL;
    int result = transfer_request_with_size(REQ_PUT, url, NULL, NULL, NULL, RAW_HTTP_BYTES, response_size);
    if (http_status)
        curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, http_status);
    curl_free(url);
    return result;
}

static int put_detected_flag(const char *route_id, int64_t destination_id, int value, const char *flag)
{
    if (!*m_key || str_empty(route_id) || destination_id <= 0 || (value != 0 && value != 1))
        return ERR_PARAM;
    char body[sizeof("{\"is_departed\":false}")];
    snprintf(body, sizeof(body), "{\"%s\":%s}", flag, value ? "true" : "false");
    return put_destination_visit(destination_address_url(route_id, destination_id), body);
}

int mark_route_destination_detected_visited_v4(const char *route_id, int64_t destination_id, int visited)
{
    return put_detected_flag(route_id, destination_id, visited, "is_visited");
}

int mark_route_destination_detected_departed_v4(const char *route_id, int64_t destination_id, int departed)
{
    return put_detected_flag(route_id, destination_id, departed, "is_departed");
}

int get_address(const char *route_id, const char *destination_id)
{
    json_object* props = json_object_new_object();
    json_object_object_add(props, "api_key", json_object_new_string(m_key));
    json_object_object_add(props, "route_id", json_object_new_string(route_id));
    json_object_object_add(props, "route_destination_id", json_object_new_string(destination_id));
    return request_with_owned_query(REQ_GET, ROUTE_HOST, props, NULL);
}

int add_route_notes(const char *route_id, const char *destination_id, const char *notes, const char* device_type,
                    const struct MapPoint* point, const char *data)
{
    if (!point) {
        const char message[] = "Route notes require a location point";
        setCurrentResponse(ERR_PARAM, message, sizeof(message) - 1);
        return ERR_PARAM;
    }

    json_object *body = NULL;
    if (data && *data) {
        size_t length = strlen(data);
        struct json_tokener *tokener = json_tokener_new();
        if (!tokener)
            return ERR_CURL;
        json_tokener_set_flags(tokener, JSON_TOKENER_STRICT);
        if (length < INT_MAX)
            body = json_tokener_parse_ex(tokener, data, (int)length + 1);
        enum json_tokener_error error = json_tokener_get_error(tokener);
        size_t end = json_tokener_get_parse_end(tokener);
        json_tokener_free(tokener);
        while (end < length && (data[end] == ' ' || data[end] == '\t' ||
                               data[end] == '\r' || data[end] == '\n'))
            ++end;
        if (length >= INT_MAX || error != json_tokener_success || end < length ||
            !json_object_is_type(body, json_type_object)) {
            json_object_put(body);
            const char message[] = "Route note data must be a JSON object";
            setCurrentResponse(ERR_PARAM, message, sizeof(message) - 1);
            return ERR_PARAM;
        }
    } else {
        body = json_object_new_object();
    }
    if (!body)
        return ERR_CURL;
    if (notes) {
        json_object *text = json_object_new_string(notes);
        if (!text) {
            json_object_put(body);
            return ERR_CURL;
        }
        json_object_object_add(body, "strNoteContents", text);
    }

    json_object *props = json_object_new_object();
    if (!props) {
        json_object_put(body);
        return ERR_CURL;
    }
    json_object_object_add(props, "api_key", json_object_new_string(m_key));
    json_object_object_add(props, "route_id", json_object_new_string(route_id));
    json_object_object_add(props, "address_id", json_object_new_string(destination_id));
    json_object_object_add(props, "dev_lat", json_object_new_double(point->lat));
    json_object_object_add(props, "dev_lng", json_object_new_double(point->lng));
    json_object_object_add(props, "device_type", json_object_new_string(device_type));
    int result = post_json_form(ADD_ROUTE_NOTES, props, body);
    json_object_put(props);
    json_object_put(body);
    return result;
}

static int address_barcodes_request(enum AddressBarcodeAuthentication auth,
                                    const struct AddressBarcodeQuery *query, const char *body)
{
    static const char endpoint[] = "https://wh.route4me.com/modules/api/v5.0/address-barcodes";
    if ((auth != BARCODE_QUERY_KEY && auth != BARCODE_BEARER) || !*m_key)
        return ERR_PARAM;
    char *url = auth == BARCODE_BEARER ? curl_maprintf("%s", endpoint) : url_with_api_key(endpoint, NULL, "?");
    if (!url)
        return ERR_CURL;
    int result = ERR_CURL;
    if (query) {
        char destination[32], limit[16];
        if (query->route_destination_id)
            snprintf(destination, sizeof(destination), "%" PRId64, *query->route_destination_id);
        if (query->limit)
            snprintf(limit, sizeof(limit), "%" PRIu32, *query->limit);
        const char *cursor = query->cursor;
        if (auth == BARCODE_QUERY_KEY && str_empty(cursor))
            cursor = NULL;
        if (!append_query_filter(&url, "route_id", query->route_id) ||
            !append_query_filter(&url, "route_destination_id", query->route_destination_id ? destination : NULL) ||
            !append_query_filter(&url, "limit", query->limit ? limit : NULL) ||
            !append_query_filter(&url, "cursor", cursor))
            goto done;
    }
    enum ReqType method = body ? REQ_POST : REQ_GET;
    result = auth == BARCODE_BEARER ?
        bearer_request_format(method, url, body, true, BARCODE_RESPONSE) :
        request_json_url(method, url, body, BARCODE_RESPONSE, true);
done:
    curl_free(url);
    return result;
}

int get_address_barcodes_v5(enum AddressBarcodeAuthentication auth, const struct AddressBarcodeQuery *query)
{
    return address_barcodes_request(auth, query, NULL);
}

int save_address_barcodes_v5(enum AddressBarcodeAuthentication auth, const char *json_body)
{
    if (str_empty(json_body))
        return ERR_PARAM;
    return address_barcodes_request(auth, NULL, json_body);
}

int get_route_notes(const char *route_id, const char *destination_id)
{
    json_object* props = json_object_new_object();
    json_object_object_add(props, "api_key", json_object_new_string(m_key));
    json_object_object_add(props, "route_id", json_object_new_string(route_id));
    json_object_object_add(props, "route_destination_id", json_object_new_string(destination_id));
    return request_with_owned_query(REQ_GET, ADDRESS_HOST, props, NULL);
}

int get_route_address_notes_v4(const char *route_id, const char *destination_id, enum RouteAddressNotesFlag flag)
{
    if (!*m_key || str_empty(route_id) || str_empty(destination_id) ||
        (flag != ROUTE_ADDRESS_NOTES_ONE && flag != ROUTE_ADDRESS_NOTES_TRUE))
        return ERR_PARAM;

    char *route = escape_form_value(route_id, 0);
    char *destination = escape_form_value(destination_id, 0);
    char *key = escape_form_value(m_key, 0);
    char *url = NULL;
    if (route && destination && key)
        url = curl_maprintf(DESTINATION_ADDRESS_URL "?route_id=%s&route_destination_id=%s&notes=%s&api_key=%s",
                            route, destination, flag == ROUTE_ADDRESS_NOTES_ONE ? "1" : "True", key);
    curl_free(route);
    curl_free(destination);
    curl_free(key);
    int result = request_json_url(REQ_GET, url, NULL, STRICT_2XX_JSON, false);
    curl_free(url);
    if (result)
        return result;

    json_object *reply = getJSONResponse(), *field = NULL;
    if (json_object_is_type(reply, json_type_object)) {
        if (json_object_object_get_ex(reply, "errors", &field) && field) {
            const char message[] = "Address note lookup returned errors";
            setCurrentResponse(ERR_API, message, sizeof(message) - 1);
            return ERR_API;
        }
        if (!json_object_object_get_ex(reply, "notes", &field) || !field || json_object_is_type(field, json_type_array))
            return 0;
    }
    const char message[] = "Expected an address object with optional notes";
    json_object_put(current_response.m_json_resp);
    current_response.m_json_resp = NULL;
    setCurrentResponse(ERR_JSON, message, sizeof(message) - 1);
    return ERR_JSON;
}

int set_gps(json_object* props)
{
    json_object_object_add(props, "api_key", json_object_new_string(m_key)); 
    return request(REQ_POST, GPS_HOST, props, "{}", NULL);
}

static int add_json_member(json_object *props, const char *name, json_object *value)
{
    if (!value)
        return 0;
    if (json_object_object_add(props, name, value) != 0) {
        json_object_put(value);
        return 0;
    }
    return 1;
}

static const char *const route_break_types[] = {
    "certain_number_of_total_elapsed_time",
    "certain_number_of_locations",
    "certain_number_of_service_time",
    "certain_number_of_travel_time",
    "approximate_time_of_day"
};

static bool json_array_contains_only(json_object *array, enum json_type type)
{
    if (!json_object_is_type(array, json_type_array))
        return false;
    size_t count = json_object_array_length(array);
    for (size_t i = 0; i < count; ++i) {
        if (!json_object_is_type(json_object_array_get_idx(array, i), type))
            return false;
    }
    return true;
}

static bool valid_route_break(json_object *rule)
{
    json_object *type = NULL, *duration = NULL, *params = NULL;
    if (!json_object_object_get_ex(rule, "type", &type) || !json_object_is_type(type, json_type_string) ||
        !json_object_object_get_ex(rule, "duration", &duration) || !json_object_is_type(duration, json_type_int) ||
        !json_object_object_get_ex(rule, "params", &params) || !json_array_contains_only(params, json_type_int))
        return false;
    size_t length = (size_t)json_object_get_string_len(type);
    for (size_t i = 0; i < sizeof(route_break_types) / sizeof(route_break_types[0]); ++i) {
        if (length == strlen(route_break_types[i]) && !memcmp(json_object_get_string(type), route_break_types[i], length))
            return true;
    }
    return false;
}

static int post_route_breaks(enum RouteBreakAuth auth, const char *body)
{
    static const char endpoint[] = "https://wh.route4me.com/modules/api/v5.0/route-breaks";
    if (!*m_key)
        return ERR_PARAM;
    int result;
    if (auth == ROUTE_BREAK_BEARER) {
        result = bearer_request_format(REQ_POST, endpoint, body, true, STRICT_200_JSON);
    } else if (auth == ROUTE_BREAK_QUERY_KEY) {
        char *url = url_with_api_key(endpoint, NULL, "?");
        result = request_json_url(REQ_POST, url, body, STRICT_200_JSON, true);
        curl_free(url);
    } else {
        return ERR_PARAM;
    }
    if (result)
        return result;
    json_object *reply = getJSONResponse(), *status = NULL;
    if (!json_object_is_type(reply, json_type_object) ||
        (json_object_object_get_ex(reply, "status", &status) && !json_object_is_type(status, json_type_boolean))) {
        const char *message = "Expected a route break response object with a boolean status when supplied";
        json_object_put(current_response.m_json_resp);
        current_response.m_json_resp = NULL;
        setCurrentResponse(ERR_JSON, message, strlen(message));
        return ERR_JSON;
    }
    return 0;
}

int create_route_breaks_v5(enum RouteBreakAuth auth, const char *json_body)
{
    json_object *object;
    int result = parse_object_body(json_body, &object);
    if (result)
        return result;
    json_object *ids = NULL, *rules = NULL, *replace = NULL;
    bool valid = json_object_object_get_ex(object, "route_id", &ids) && json_array_contains_only(ids, json_type_string) &&
                 json_object_object_get_ex(object, "breaks", &rules) && json_object_is_type(rules, json_type_array) &&
                 json_object_object_get_ex(object, "replace_existing_breaks", &replace) &&
                 json_object_is_type(replace, json_type_boolean);
    if (valid) {
        size_t count = json_object_array_length(rules);
        for (size_t i = 0; i < count && valid; ++i)
            valid = valid_route_break(json_object_array_get_idx(rules, i));
    }
    json_object_put(object);
    return valid ? post_route_breaks(auth, json_body) : ERR_PARAM;
}

/* Consumes value on success or failure, like add_json_member. */
static bool append_json_item(json_object *array, json_object *value)
{
    if (!value)
        return false;
    if (json_object_array_add(array, value) != 0) {
        json_object_put(value);
        return false;
    }
    return true;
}

/* Error replies may echo the key either as text or as part of the request URL. */
static bool append_move_message(json_object *messages, const char *text, size_t length,
                                const char *const keys[], const size_t key_lengths[])
{
    struct byte_buffer safe = {0};
    size_t start = 0, at = 0;
    while (at < length) {
        size_t match = 0;
        for (size_t i = 0; i < 3; ++i) {
            size_t n = key_lengths[i];
            if (n > match && n <= length - at && curl_strnequal(text + at, keys[i], n))
                match = n;
        }
        if (!match) {
            ++at;
            continue;
        }
        if (append_bytes(&safe, text + start, 1, at - start) != at - start || !append_text(&safe, "REDACTED"))
            goto failed;
        at += match;
        start = at;
    }
    if (append_bytes(&safe, text + start, 1, length - start) != length - start || safe.size > INT_MAX)
        goto failed;
    bool ok = append_json_item(messages, json_object_new_string_len(safe.memory, (int)safe.size));
    free(safe.memory);
    return ok;
failed:
    free(safe.memory);
    return false;
}

static bool flatten_move_messages(json_object *messages, json_object *field,
                                  const char *const keys[], const size_t key_lengths[])
{
    switch (json_object_get_type(field)) {
        case json_type_array:
            for (size_t i = 0; i < json_object_array_length(field); ++i)
                if (!flatten_move_messages(messages, json_object_array_get_idx(field, i), keys, key_lengths))
                    return false;
            return true;
        case json_type_object: {
            json_object_object_foreach(field, name, value) {
                (void)name;
                if (!flatten_move_messages(messages, value, keys, key_lengths))
                    return false;
            }
            return true;
        }
        case json_type_null:
        case json_type_boolean:
            return true;
        default: {
            const char *text = json_object_get_string(field);
            if (!text)
                return false;
            size_t length = json_object_is_type(field, json_type_string) ?
                            (size_t)json_object_get_string_len(field) : strlen(text);
            return !length || append_move_message(messages, text, length, keys, key_lengths);
        }
    }
}

static int set_python_http_error(const char *body, size_t size, const char *message)
{
    static const char *const fields[] = {"errors", "messages", "message", "error"};
    json_object *reply = NULL, *normalized = json_object_new_object(), *messages = json_object_new_array();
    char *form_key = escape_form_value(m_key, 0), *url_key = curl_easy_escape(curl, m_key, 0);
    int result = ERR_CURL;
    if (!form_key || !url_key || !normalized || !messages)
        goto done;
    const char *keys[] = {m_key, form_key, url_key};
    const size_t lengths[] = {strlen(m_key), strlen(form_key), strlen(url_key)};
    if (body && size == strlen(body) && parse_object_body(body, &reply) == 0) {
        for (size_t i = 0; i < sizeof(fields) / sizeof(fields[0]); ++i) {
            json_object *field = NULL;
            if (json_object_object_get_ex(reply, fields[i], &field) &&
                !flatten_move_messages(messages, field, keys, lengths))
                goto done;
            if (json_object_array_length(messages))
                break;
        }
    }
    if (!json_object_array_length(messages) &&
        !append_json_item(messages, json_object_new_string("Unexpected server response")))
        goto done;
    if (!add_json_member(normalized, "errors", json_object_get(messages)))
        goto done;
    const char *json = json_object_to_json_string_ext(normalized, JSON_C_TO_STRING_PLAIN);
    current_response.m_raw_resp = json ? malloc(strlen(json) + 1) : NULL;
    if (!current_response.m_raw_resp)
        goto done;
    strcpy(current_response.m_raw_resp, json);
    current_response.m_json_resp = json_object_get(normalized);
    result = ERR_CURL_RESP;
done:
    setCurrentResponse(result, message, strlen(message));
    json_object_put(reply);
    json_object_put(messages);
    json_object_put(normalized);
    curl_free(url_key);
    curl_free(form_key);
    return result;
}

int move_addresses_to_route_v4(const char *route_id, const struct RouteAddressMove *addresses, size_t count)
{
    if (!*m_key || str_empty(route_id) || !addresses || !count)
        return ERR_PARAM;
    json_object *body = json_object_new_object(), *items = json_object_new_array();
    char *route = NULL, *key = NULL, *url = NULL;
    int result = ERR_CURL;
    if (!body || !items || !add_json_member(body, "addresses", json_object_get(items)))
        goto done;
    for (size_t i = 0; i < count; ++i) {
        const struct RouteAddressMove *address = &addresses[i];
        if (address->route_destination_id <= 0 || (address->sequence_no && *address->sequence_no < 0) ||
            (address->is_depot && *address->is_depot != 0 && *address->is_depot != 1) ||
            (!address->sequence_no && (!address->is_depot || !*address->is_depot))) {
            result = ERR_PARAM;
            goto done;
        }
        json_object *item = json_object_new_object();
        if (!append_json_item(items, item) ||
            !add_json_member(item, "route_destination_id", json_object_new_int64(address->route_destination_id)) ||
            (address->sequence_no && !add_json_member(item, "sequence_no", json_object_new_int64(*address->sequence_no))) ||
            (address->is_depot && !add_json_member(item, "is_depot", json_object_new_boolean(*address->is_depot))))
            goto done;
    }
    route = escape_form_value(route_id, 0);
    key = escape_form_value(m_key, 0);
    if (route && key)
        url = curl_maprintf(V4_ROUTE_BY_ID_URL "%s&api_key=%s", route, key);
    const char *json = json_object_to_json_string_ext(body, JSON_C_TO_STRING_PLAIN);
    if (url && json)
        result = request_json_url(REQ_PUT, url, json, BULK_ROUTE_MOVE_RESPONSE, false);
done:
    curl_free(url);
    curl_free(key);
    curl_free(route);
    json_object_put(items);
    json_object_put(body);
    return result;
}

int insert_route_break_v5(enum RouteBreakAuth auth, enum RouteBreakRule rule, int duration, int amount,
                          int replace_existing_breaks, const char *const *route_ids, size_t route_count)
{
    if ((unsigned)rule > ROUTE_BREAK_AFTER_TRAVEL_TIME || (route_count && !route_ids) ||
        (replace_existing_breaks != 0 && replace_existing_breaks != 1))
        return ERR_PARAM;
    json_object *body = json_object_new_object(), *entry = json_object_new_object();
    json_object *ids = json_object_new_array(), *rules = json_object_new_array(), *params = json_object_new_array();
    int result = ERR_CURL;
    if (!body || !entry || !ids || !rules || !params)
        goto done;
    for (size_t i = 0; i < route_count; ++i) {
        if (!route_ids[i]) {
            result = ERR_PARAM;
            goto done;
        }
        if (!append_json_item(ids, json_object_new_string(route_ids[i])) ||
            !append_json_item(params, json_object_new_int(amount)))
            goto done;
    }
    if (add_json_member(entry, "type", json_object_new_string(route_break_types[rule])) &&
        add_json_member(entry, "duration", json_object_new_int(duration)) &&
        add_json_member(entry, "params", json_object_get(params)) && append_json_item(rules, json_object_get(entry)) &&
        add_json_member(body, "route_id", json_object_get(ids)) &&
        add_json_member(body, "breaks", json_object_get(rules)) &&
        add_json_member(body, "replace_existing_breaks", json_object_new_boolean(replace_existing_breaks))) {
        const char *payload = json_object_to_json_string_ext(body, JSON_C_TO_STRING_PLAIN);
        if (payload)
            result = post_route_breaks(auth, payload);
    }
done:
    json_object_put(params);
    json_object_put(rules);
    json_object_put(ids);
    json_object_put(entry);
    json_object_put(body);
    return result;
}

enum route_custom_data_reply { ROUTE_CUSTOM_DATA_MAP, ROUTE_CUSTOM_DATA_BULK, ROUTE_CUSTOM_DATA_KEYS };

static bool is_route_custom_data_map(json_object *map)
{
    if (!json_object_is_type(map, json_type_object))
        return false;
    json_object_object_foreach(map, key, value) {
        (void)key;
        if (!json_object_is_type(value, json_type_string))
            return false;
    }
    return true;
}

static bool valid_route_custom_data_reply(json_object *reply, enum route_custom_data_reply expected)
{
    if (expected == ROUTE_CUSTOM_DATA_KEYS)
        return json_array_contains_only(reply, json_type_string);
    if (expected == ROUTE_CUSTOM_DATA_MAP)
        return is_route_custom_data_map(reply);
    json_object *routes = NULL;
    if (!json_object_object_get_ex(reply, "data", &routes) || !json_object_is_type(routes, json_type_object))
        return false;
    json_object_object_foreach(routes, id, fields) {
        (void)id;
        if (!is_route_custom_data_map(fields))
            return false;
    }
    return true;
}

static int route_custom_data_request(enum ReqType method, const char *url, const char *body,
                                     enum route_custom_data_reply expected)
{
    int result = bearer_request_format(method, url, body, true, STRICT_2XX_JSON);
    if (result || valid_route_custom_data_reply(getJSONResponse(), expected))
        return result;
    const char *message = "Unexpected route custom data response";
    json_object_put(current_response.m_json_resp);
    current_response.m_json_resp = NULL;
    setCurrentResponse(ERR_JSON, message, strlen(message));
    return ERR_JSON;
}

static int route_custom_data_item(enum ReqType method, const char *route_id, const char *json_body)
{
    if (!route_id || strlen(route_id) != 32 || strspn(route_id, "0123456789abcdefABCDEF") != 32)
        return ERR_PARAM;
    if (method == REQ_PUT) {
        json_object *map;
        int result = parse_object_body(json_body, &map);
        if (result)
            return result;
        bool valid = is_route_custom_data_map(map);
        json_object_put(map);
        if (!valid)
            return ERR_PARAM;
    }
    char url[sizeof(ROUTES_V5_URL "//custom-data") + 32];
    snprintf(url, sizeof(url), ROUTES_V5_URL "/%s/custom-data", route_id);
    return route_custom_data_request(method, url, json_body, ROUTE_CUSTOM_DATA_MAP);
}

int get_route_custom_data_v5(const char *route_id)
{
    return route_custom_data_item(REQ_GET, route_id, NULL);
}

int update_route_custom_data_v5(const char *route_id, const char *json_body)
{
    return route_custom_data_item(REQ_PUT, route_id, json_body);
}

int get_bulk_route_custom_data_v5(const char *const *route_ids, size_t count)
{
    if (!route_ids || !count)
        return ERR_PARAM;
    json_object *body = json_object_new_object();
    if (!body)
        return ERR_CURL;
    int result = ERR_CURL;
    json_object *ids = json_object_new_array();
    if (!add_json_member(body, "route_ids", ids))
        goto done;
    for (size_t i = 0; i < count; ++i) {
        if (!route_ids[i]) {
            result = ERR_PARAM;
            goto done;
        }
        if (!append_json_item(ids, json_object_new_string(route_ids[i])))
            goto done;
    }
    const char *payload = json_object_to_json_string_ext(body, JSON_C_TO_STRING_PLAIN);
    if (payload)
        result = route_custom_data_request(REQ_POST, ROUTES_V5_URL "/custom-data/bulk", payload, ROUTE_CUSTOM_DATA_BULK);
done:
    json_object_put(body);
    return result;
}

int list_route_custom_data_keys_v5(void)
{
    return route_custom_data_request(REQ_GET, ROUTES_V5_URL "/custom-data/keys", NULL, ROUTE_CUSTOM_DATA_KEYS);
}

static const char CUSTOM_NOTE_TYPE_URL[] = "https://wh.route4me.com/modules/api/v5.0/custom-note-type";
static const char CUSTOM_NOTE_TYPES_V4_URL[] = "https://api.route4me.com/api.v4/note_custom_types.php";

int list_custom_note_types_v5(void)
{
    return request_with_api_key_format(REQ_GET, CUSTOM_NOTE_TYPE_URL, NULL, "?", NULL, STRICT_2XX_JSON);
}

static int post_custom_note_type(const char *endpoint, const char *type, const json_object *values)
{
    if (values && !json_object_is_type(values, json_type_array))
        return ERR_PARAM;
    size_t count = values ? json_object_array_length(values) : 0;
    for (size_t i = 0; i < count; ++i) {
        if (!json_object_is_type(json_object_array_get_idx(values, i), json_type_string))
            return ERR_PARAM;
    }

    json_object *body = json_object_new_object();
    if (!body)
        return ERR_CURL;
    int result = ERR_CURL;
    if ((!type || add_json_member(body, "type", json_object_new_string(type))) &&
        (!values || add_json_member(body, "values", json_object_get((json_object *)values)))) {
        const char *payload = json_object_to_json_string_ext(body, JSON_C_TO_STRING_PLAIN);
        if (payload)
            result = request_with_api_key_format(REQ_POST, endpoint, NULL, "?", payload, STRICT_2XX_JSON);
    }
    json_object_put(body);
    return result;
}

int create_custom_note_type_v5(const char *type, const json_object *values)
{
    return post_custom_note_type(CUSTOM_NOTE_TYPE_URL, type, values);
}

static int custom_note_type_v4_result(int result, enum json_type expected)
{
    if (result || json_object_is_type(getJSONResponse(), expected))
        return result;
    json_object_put(current_response.m_json_resp);
    current_response.m_json_resp = NULL;
    const char *message = expected == json_type_array ? "Expected a custom note type array" : "Expected a custom note type result object";
    setCurrentResponse(ERR_JSON, message, strlen(message));
    return ERR_JSON;
}

int list_custom_note_types_v4(void)
{
    int result = request_with_api_key_format(REQ_GET, CUSTOM_NOTE_TYPES_V4_URL, NULL, "?", NULL, STRICT_2XX_JSON);
    return custom_note_type_v4_result(result, json_type_array);
}

int create_custom_note_type_v4(const char *type, const json_object *values)
{
    int result = post_custom_note_type(CUSTOM_NOTE_TYPES_V4_URL, type, values);
    return custom_note_type_v4_result(result, json_type_object);
}

int delete_custom_note_type_v4(int64_t id)
{
    if (id <= 0)
        return ERR_PARAM;
    char body[sizeof("{\"id\":}") + sizeof(id) * CHAR_BIT];
    snprintf(body, sizeof(body), "{\"id\":%" PRId64 "}", id);
    int result = request_with_api_key_format(REQ_DELETE, CUSTOM_NOTE_TYPES_V4_URL, NULL, "?", body, STRICT_2XX_JSON);
    return custom_note_type_v4_result(result, json_type_object);
}

static bool has_coordinate_number(const json_object *object, const char *name)
{
    json_object *coordinate = NULL;
    return json_object_object_get_ex(object, name, &coordinate) &&
           (json_object_is_type(coordinate, json_type_int) || json_object_is_type(coordinate, json_type_double));
}

static bool valid_destination_lookup(const json_object *lookup, enum RouteLookupAuth auth)
{
    if (!has_coordinate_number(lookup, "lat") || !has_coordinate_number(lookup, "lng"))
        return false;
    if (auth == ROUTE_LOOKUP_QUERY_KEY) {
        json_object *server = NULL;
        if (!json_object_object_get_ex(lookup, "route_info_server", &server) ||
            !json_object_is_type(server, json_type_string) || json_object_get_string_len(server) != 2 ||
            memcmp(json_object_get_string(server), "v5", 2))
            return false;
    }
    json_object *date = NULL, *ids = NULL;
    json_object_object_get_ex(lookup, "scheduled_for", &date);
    json_object_object_get_ex(lookup, "route_ids", &ids);
    if ((date && !is_nonblank_json_string(date)) || (ids && !json_object_is_type(ids, json_type_array)))
        return false;
    size_t count = ids ? json_object_array_length(ids) : 0;
    for (size_t i = 0; i < count; ++i) {
        if (!is_nonblank_json_string(json_object_array_get_idx(ids, i)))
            return false;
    }
    return date != NULL || count > 0;
}

int lookup_route_destination_v5(enum RouteLookupAuth auth, const char *json_body)
{
    if (!*m_key || (auth != ROUTE_LOOKUP_BEARER && auth != ROUTE_LOOKUP_QUERY_KEY))
        return ERR_PARAM;
    json_object *lookup;
    int result = parse_object_body(json_body, &lookup);
    if (result)
        return result;
    bool valid = valid_destination_lookup(lookup, auth);
    json_object_put(lookup);
    if (!valid)
        return ERR_PARAM;

    static const char endpoint[] = ROUTES_V5_URL "/lookup-for-new-destination";
    result = auth == ROUTE_LOOKUP_BEARER ?
        bearer_request_format(REQ_POST, endpoint, json_body, true, STRICT_2XX_JSON) :
        request_with_api_key_format(REQ_POST, endpoint, NULL, "?", json_body, STRICT_2XX_JSON);
    if (result || json_array_contains_only(getJSONResponse(), json_type_object))
        return result;
    const char *message = "Expected an array of candidate route objects";
    json_object_put(current_response.m_json_resp);
    current_response.m_json_resp = NULL;
    setCurrentResponse(ERR_JSON, message, strlen(message));
    return ERR_JSON;
}

#define ROUTE_NOTES_V5_URL "https://wh.route4me.com/modules/api/v5.0/notes"

enum note_reply { NOTE_OBJECT, NOTE_PAGE, NOTE_TYPES, NOTE_STATUS };

static int check_note_reply(int result, enum note_reply expected)
{
    if (result)
        return result;
    json_object *reply = getJSONResponse();
    json_object *status = NULL, *data = NULL;
    const char *message = NULL;
    if (!json_object_is_type(reply, json_type_object)) {
        message = "Expected a note response object";
    } else if (expected == NOTE_STATUS &&
               (!json_object_object_get_ex(reply, "status", &status) || !json_object_is_type(status, json_type_boolean))) {
        message = "Expected a boolean note status";
    } else if (expected == NOTE_PAGE || expected == NOTE_TYPES) {
        bool failed = expected == NOTE_TYPES && json_object_object_get_ex(reply, "status", &status) &&
                      json_object_is_type(status, json_type_boolean) && !json_object_get_boolean(status);
        if (!failed && (!json_object_object_get_ex(reply, "data", &data) || !json_object_is_type(data, json_type_array)))
            message = "Expected a note collection with a data array";
    }
    if (message) {
        json_object_put(current_response.m_json_resp);
        current_response.m_json_resp = NULL;
        setCurrentResponse(ERR_JSON, message, strlen(message));
        return ERR_JSON;
    }
    return 0;
}

static int bearer_note_request(enum ReqType method, const char *url, const char *body, enum note_reply expected)
{
    int result = bearer_request_format(method, url, body, true, STRICT_2XX_JSON);
    return check_note_reply(result, expected);
}

static bool valid_note_contents(const json_object *note)
{
    return json_object_is_type(note, json_type_object) && has_nonblank_string(note, "route_id") &&
           has_nonblank_string(note, "strNoteContents");
}

int create_route_note_v5(enum RouteNoteAuth auth, const char *json_body)
{
    if ((auth != ROUTE_NOTE_QUERY_KEY && auth != ROUTE_NOTE_BEARER) || !*m_key)
        return ERR_PARAM;
    json_object *note;
    int result = parse_object_body(json_body, &note);
    if (result)
        return result;
    bool valid = valid_note_contents(note);
    json_object_put(note);
    if (!valid)
        return ERR_PARAM;
    if (auth == ROUTE_NOTE_BEARER)
        return bearer_note_request(REQ_POST, ROUTE_NOTES_V5_URL, json_body, NOTE_OBJECT);
    result = request_with_api_key_format(REQ_POST, ROUTE_NOTES_V5_URL, NULL, "?", json_body, STRICT_2XX_JSON);
    return check_note_reply(result, NOTE_OBJECT);
}

static int note_item_request(enum ReqType method, const char *prefix, const char *id, const char *body,
                             int page, int per_page, enum note_reply expected)
{
    if (!valid_path_id(id) || !id[strspn(id, " \t\r\n\v\f")] || page < 0 || per_page < 0)
        return ERR_PARAM;
    char *encoded = curl_easy_escape(curl, id, 0);
    if (!encoded)
        return ERR_CURL;
    char *url = curl_maprintf("%s/%s", prefix, encoded);
    curl_free(encoded);
    if (!url)
        return ERR_CURL;
    char page_text[sizeof(page) * CHAR_BIT + 1], per_page_text[sizeof(per_page) * CHAR_BIT + 1];
    if (page)
        snprintf(page_text, sizeof(page_text), "%d", page);
    if (per_page)
        snprintf(per_page_text, sizeof(per_page_text), "%d", per_page);
    int result = ERR_CURL;
    if (append_query_filter(&url, "page", page ? page_text : NULL) &&
        append_query_filter(&url, "per_page", per_page ? per_page_text : NULL))
        result = bearer_note_request(method, url, body, expected);
    curl_free(url);
    return result;
}

int get_route_note_v5(const char *note_id)
{
    return note_item_request(REQ_GET, ROUTE_NOTES_V5_URL, note_id, NULL, 0, 0, NOTE_OBJECT);
}

int update_route_note_v5(const char *note_id, const char *json_body)
{
    int result = validate_object_body(json_body, NULL);
    if (result)
        return result;
    return note_item_request(REQ_POST, ROUTE_NOTES_V5_URL, note_id, json_body, 0, 0, NOTE_OBJECT);
}

int delete_route_note_v5(const char *note_id)
{
    return note_item_request(REQ_DELETE, ROUTE_NOTES_V5_URL, note_id, "{}", 0, 0, NOTE_STATUS);
}

int list_route_notes_v5(const char *route_id, int page, int per_page)
{
    return note_item_request(REQ_GET, ROUTE_NOTES_V5_URL "/route", route_id, NULL, page, per_page, NOTE_PAGE);
}

int list_destination_notes_v5(const char *destination_id, int page, int per_page)
{
    return note_item_request(REQ_GET, ROUTE_NOTES_V5_URL "/destination", destination_id, NULL, page, per_page, NOTE_PAGE);
}

int list_route_note_custom_types_v5(void)
{
    return bearer_note_request(REQ_GET, ROUTE_NOTES_V5_URL "/custom-types", NULL, NOTE_TYPES);
}

int create_route_note_custom_type_v5(const char *json_body)
{
    json_object *object;
    int result = parse_object_body(json_body, &object);
    if (result)
        return result;
    json_object *values = NULL, *field_type = NULL;
    bool valid = has_nonblank_string(object, "note_custom_type") &&
                 json_object_object_get_ex(object, "note_custom_type_values", &values) &&
                 json_object_is_type(values, json_type_array) && json_object_array_length(values) > 0;
    if (valid && json_object_object_get_ex(object, "note_custom_field_type", &field_type))
        valid = json_object_is_type(field_type, json_type_int) &&
                json_object_get_int64(field_type) >= 1 && json_object_get_int64(field_type) <= 4;
    if (valid) {
        size_t count = json_object_array_length(values);
        for (size_t i = 0; i < count && valid; ++i)
            valid = json_object_is_type(json_object_array_get_idx(values, i), json_type_string);
    }
    json_object_put(object);
    if (!valid)
        return ERR_PARAM;
    return bearer_note_request(REQ_POST, ROUTE_NOTES_V5_URL "/custom-types", json_body, NOTE_TYPES);
}

int bulk_create_route_notes_v5(const char *json_body)
{
    json_object *object;
    int result = parse_object_body(json_body, &object);
    if (result)
        return result;
    json_object *notes = NULL;
    bool valid = json_object_object_get_ex(object, "notes", &notes) && json_object_is_type(notes, json_type_array) &&
                 json_object_array_length(notes) > 0;
    if (valid) {
        size_t count = json_object_array_length(notes);
        for (size_t i = 0; i < count && valid; ++i)
            valid = valid_note_contents(json_object_array_get_idx(notes, i));
    }
    json_object_put(object);
    if (!valid)
        return ERR_PARAM;
    return bearer_note_request(REQ_POST, ROUTE_NOTES_V5_URL "/bulk-create", json_body, NOTE_STATUS);
}

#define ROUTE_DESTINATIONS_V5_URL "https://wh.route4me.com/modules/api/v5.0/route-destinations"

enum destination_reply {
    DESTINATION_RECORD, DESTINATION_COLUMNS, DESTINATION_COLUMN_ORDER,
    DESTINATION_FIELDS, DESTINATION_ITEMS, DESTINATION_SEQUENCE
};

static bool optional_destination_array(json_object *object, const char *name, enum json_type item_type)
{
    json_object *array = NULL;
    return !json_object_object_get_ex(object, name, &array) || json_array_contains_only(array, item_type);
}

static bool valid_destination_reply(json_object *object, enum destination_reply expected)
{
    if (!json_object_is_type(object, json_type_object))
        return false;
    switch (expected) {
        case DESTINATION_RECORD:
            return true;
        case DESTINATION_COLUMNS:
            return optional_destination_array(object, "categories", json_type_object) &&
                   optional_destination_array(object, "order", json_type_string) &&
                   optional_destination_array(object, "default_order", json_type_string);
        case DESTINATION_COLUMN_ORDER:
            return optional_destination_array(object, "order", json_type_string);
        case DESTINATION_FIELDS:
            return optional_destination_array(object, "fields", json_type_object);
        case DESTINATION_ITEMS:
            return optional_destination_array(object, "items", json_type_object);
        case DESTINATION_SEQUENCE:
            return optional_destination_array(object, "optimized_sequence", json_type_int);
    }
    return false;
}

static int check_destination_reply(int result, enum destination_reply expected)
{
    if (result || valid_destination_reply(getJSONResponse(), expected))
        return result;
    const char *message = "Unexpected V5 route destination response";
    json_object_put(current_response.m_json_resp);
    current_response.m_json_resp = NULL;
    setCurrentResponse(ERR_JSON, message, strlen(message));
    return ERR_JSON;
}

static int route_destination_v5_request(enum ReqType method, const char *url, const char *body,
                                        enum destination_reply expected)
{
    int result = bearer_request_format(method, url, body, true, STRICT_2XX_JSON);
    return check_destination_reply(result, expected);
}

static int read_destination_argument(const char *prefix, const char *value, bool path_segment,
                                     enum destination_reply expected)
{
    if (path_segment ? !valid_path_id(value) : str_empty(value))
        return ERR_PARAM;
    char *encoded = curl_easy_escape(curl, value, 0);
    if (!encoded)
        return ERR_CURL;
    char *url = curl_maprintf("%s%s", prefix, encoded);
    curl_free(encoded);
    if (!url)
        return ERR_CURL;
    int result = route_destination_v5_request(REQ_GET, url, NULL, expected);
    curl_free(url);
    return result;
}

int get_route_destination_columns_v5(const char *columns_configurator_key)
{
    return read_destination_argument(ROUTE_DESTINATIONS_V5_URL "/columns?columns_configurator_key=",
                                     columns_configurator_key, false, DESTINATION_COLUMNS);
}

int update_route_destination_columns_v5(const char *json_body)
{
    json_object *object;
    int result = parse_object_body(json_body, &object);
    if (result)
        return result;
    json_object *key = NULL;
    bool valid = (!json_object_object_get_ex(object, "columns_configurator_key", &key) ||
                  json_object_is_type(key, json_type_string)) &&
                 optional_destination_array(object, "order", json_type_string);
    json_object_put(object);
    if (!valid)
        return ERR_PARAM;
    return route_destination_v5_request(REQ_PUT, ROUTE_DESTINATIONS_V5_URL "/columns", json_body, DESTINATION_COLUMN_ORDER);
}

int get_route_destination_fields_v5(void)
{
    return route_destination_v5_request(REQ_GET, ROUTE_DESTINATIONS_V5_URL "/list/fields", NULL, DESTINATION_FIELDS);
}

int get_route_destination_v5(const char *id)
{
    return read_destination_argument(ROUTE_DESTINATIONS_V5_URL "/", id, true, DESTINATION_RECORD);
}

static int write_destination_v5(enum ReqType method, const char *id, const char *body)
{
    const char *prefix = id ? ROUTE_DESTINATIONS_V5_URL "/" : ROUTE_DESTINATIONS_V5_URL;
    char *url = url_with_api_key(prefix, id, "?");
    int result = request_json_url_with_headers(method, url, body, STRICT_2XX_JSON, body != NULL, false);
    curl_free(url);
    return check_destination_reply(result, DESTINATION_RECORD);
}

int delete_route_destination_v5(const char *id)
{
    if (!*m_key || !valid_path_id(id))
        return ERR_PARAM;
    return write_destination_v5(REQ_DELETE, id, NULL);
}

int update_route_destination_v5(const char *json_body)
{
    if (!*m_key)
        return ERR_PARAM;
    int result = validate_object_body(json_body, NULL);
    if (result)
        return result;
    return write_destination_v5(REQ_PUT, NULL, json_body);
}

int get_route_destination_by_label_v5(const char *label_code)
{
    return read_destination_argument(ROUTE_DESTINATIONS_V5_URL "/sorting?label_code=", label_code, false, DESTINATION_RECORD);
}

int get_route_destinations_by_order_v5(const char *order_uuid)
{
    return read_destination_argument(ROUTE_DESTINATIONS_V5_URL "/order/", order_uuid, true, DESTINATION_ITEMS);
}

int list_route_destinations_v5(const char *json_body)
{
    int result = validate_object_body(json_body, NULL);
    if (result)
        return result;
    return route_destination_v5_request(REQ_POST, ROUTE_DESTINATIONS_V5_URL "/list", json_body, DESTINATION_ITEMS);
}

int get_route_destination_sequence_v5(const char *json_body)
{
    json_object *object;
    int result = parse_object_body(json_body, &object);
    if (result)
        return result;
    json_object *coordinates = NULL;
    bool valid = json_object_object_get_ex(object, "coordinates", &coordinates) &&
                 json_object_is_type(coordinates, json_type_array) && json_object_array_length(coordinates) > 0;
    if (valid) {
        size_t count = json_object_array_length(coordinates);
        for (size_t i = 0; i < count && valid; ++i) {
            json_object *coordinate = json_object_array_get_idx(coordinates, i);
            valid = has_coordinate_number(coordinate, "lat") && has_coordinate_number(coordinate, "lng");
        }
    }
    json_object_put(object);
    if (!valid)
        return ERR_PARAM;
    return route_destination_v5_request(REQ_POST, ROUTE_DESTINATIONS_V5_URL "/sequence", json_body, DESTINATION_SEQUENCE);
}

/* OPTIMIZATIONS */
static json_object *optimization_query(const char *id)
{
    json_object *props = json_object_new_object();
    if (!props)
        return NULL;
    if (!add_json_member(props, "api_key", json_object_new_string(m_key)) ||
        (id && !add_json_member(props, "optimization_problem_id", json_object_new_string(id)))) {
        json_object_put(props);
        return NULL;
    }
    return props;
}

/* Takes ownership of props; the caller keeps ownership of the body. */
static int optimization_request(enum ReqType method, const char *service_path, json_object *props,
                                const char *body, const char *alt_url)
{
    if (!props)
        return ERR_CURL;
    struct curl_slist *headers = NULL;
    int result = ERR_CURL;
    if (body) {
        headers = curl_slist_append(NULL, "Content-Type: application/json");
        if (!headers)
            goto done;
    }
    result = perform_request(method, service_path, props, body, alt_url, NULL, headers);
    if (headers)
        curl_easy_setopt(curl, CURLOPT_HTTPHEADER, (struct curl_slist *)NULL);
done:
    curl_slist_free_all(headers);
    json_object_put(props);
    return result;
}

int add_optimization(const char* body)
{
    json_object* props = json_object_new_object();
    json_object_object_add(props, "api_key", json_object_new_string(m_key));
    return request_with_owned_query(REQ_POST, R4_API_HOST, props, body);
}

int run_optimization(const json_object* addresses, const json_object* parameters)
{
    json_object* props = json_object_new_object();
    json_object_object_add(props, "api_key", json_object_new_string(m_key));

    json_object* body = json_object_new_object();
    json_object_object_add(body, "addresses", json_object_get((json_object *)addresses));
    json_object_object_add(body, "parameters", json_object_get((json_object *)parameters));

    int result = request_with_owned_query(REQ_POST, R4_API_HOST, props, json_payload(body));
    json_object_put(body);
    return result;
}

int reoptimize(const char *opt_id)
{
    json_object* props = json_object_new_object();
    json_object_object_add(props, "api_key", json_object_new_string(m_key));
    json_object_object_add(props, "optimization_problem_id", json_object_new_string(opt_id));
    json_object_object_add(props, "reoptimize", json_object_new_int(1));
    return request_with_owned_query(REQ_PUT, R4_API_HOST, props, NULL);
}

int get_optimization(const char *optimization_problem_id)
{
    json_object* props = json_object_new_object();
    json_object_object_add(props, "api_key", json_object_new_string(m_key));
    json_object_object_add(props, "optimization_problem_id", json_object_new_string(optimization_problem_id));
    return request_with_owned_query(REQ_GET, R4_API_HOST, props, NULL);
}

int get_optimization_final_state(const char *id)
{
    if (str_empty(id))
        return ERR_PARAM;
    json_object *props = optimization_query(id);
    if (!props)
        return ERR_CURL;
    if (!add_json_member(props, "wait_for_final_state", json_object_new_int(1))) {
        json_object_put(props);
        return ERR_CURL;
    }
    return optimization_request(REQ_GET, R4_API_HOST, props, NULL, NULL);
}

int get_hybrid_optimization(const char *target_date_string, int timezone_offset_minutes)
{
    if (str_empty(target_date_string))
        return ERR_PARAM;
    json_object *props = optimization_query(NULL);
    if (!props)
        return ERR_CURL;
    if (!add_json_member(props, "target_date_string", json_object_new_string(target_date_string)) ||
        !add_json_member(props, "timezone_offset_minutes", json_object_new_int(timezone_offset_minutes))) {
        json_object_put(props);
        return ERR_CURL;
    }
    return optimization_request(REQ_GET, NULL, props, NULL, HYBRID_OPTIMIZATION_URL);
}

int change_hybrid_optimization_depot(const char *optimization_problem_id, const json_object *new_depots,
                                     int delete_old_depots)
{
    if (str_empty(optimization_problem_id) || !json_object_is_type(new_depots, json_type_array) ||
        (delete_old_depots != 0 && delete_old_depots != 1))
        return ERR_PARAM;
    size_t count = json_object_array_length(new_depots);
    if (!count)
        return ERR_PARAM;
    for (size_t i = 0; i < count; ++i) {
        if (!json_object_is_type(json_object_array_get_idx(new_depots, i), json_type_object))
            return ERR_PARAM;
    }

    json_object *body = json_object_new_object();
    if (!body)
        return ERR_CURL;
    int result = ERR_CURL;
    if (add_json_member(body, "optimization_problem_id", json_object_new_string(optimization_problem_id)) &&
        (!delete_old_depots || add_json_member(body, "delete_old_depots", json_object_new_boolean(1))) &&
        add_json_member(body, "new_depots", json_object_get((json_object *)new_depots))) {
        const char *payload = json_object_to_json_string_ext(body, JSON_C_TO_STRING_PLAIN);
        if (payload)
            result = request_with_api_key_format(REQ_POST,
                "https://api.route4me.com/api/change_hybrid_optimization_depot.php", NULL, "?", payload, STRICT_2XX_JSON);
    }
    json_object_put(body);
    return result;
}

int add_order_to_optimization(const char *id, const char *body, int redirect)
{
    if (str_empty(id) || str_empty(body) || (redirect != 0 && redirect != 1))
        return ERR_PARAM;
    json_object *props = optimization_query(id);
    if (!props)
        return ERR_CURL;
    if (!add_json_member(props, "redirect", json_object_new_int(redirect))) {
        json_object_put(props);
        return ERR_CURL;
    }
    return optimization_request(REQ_PUT, R4_API_HOST, props, body, NULL);
}

int predict_optimization_time(const char *body)
{
    if (str_empty(body))
        return ERR_PARAM;
    return optimization_request(REQ_POST, NULL, optimization_query(NULL), body,
                                PREDICT_OPTIMIZATION_TIME_URL);
}

int get_optimization_prediction(const char *body)
{
    return predict_optimization_time(body);
}

int update_optimization_destination(const char *id, const char *destination_id, const char *body)
{
    if (str_empty(id) || str_empty(destination_id) || str_empty(body))
        return ERR_PARAM;
    json_object *props = optimization_query(id);
    if (!props)
        return ERR_CURL;
    if (!add_json_member(props, "route_destination_id", json_object_new_string(destination_id))) {
        json_object_put(props);
        return ERR_CURL;
    }
    return optimization_request(REQ_PUT, R4_API_HOST, props, body, NULL);
}

int get_optimizations(const char *states, int offset, int limit)
{
    json_object* props = json_object_new_object();
    json_object_object_add(props, "api_key", json_object_new_string(m_key));
    json_object_object_add(props, "states", json_object_new_string(states));
    json_object_object_add(props, "offset", json_object_new_int(offset));
    json_object_object_add(props, "limit", json_object_new_int(limit));
    return request_with_owned_query(REQ_GET, R4_API_HOST, props, NULL);
}

int remove_optimization(const char *fields)
{
    if (str_empty(fields)) {
        const char message[] = "Optimization deletion requires a request body";
        setCurrentResponse(ERR_PARAM, message, sizeof(message) - 1);
        return ERR_PARAM;
    }

    json_object* props = json_object_new_object();
    json_object_object_add(props, "api_key", json_object_new_string(m_key));
    int result = request(REQ_DELETE, R4_API_HOST, props, fields, NULL);
    json_object_put(props);
    return result;
}

int add_address_to_optimization(const char *opt_id, const char *body, int reoptimize)
{
    json_object* props = json_object_new_object();
    json_object_object_add(props, "api_key", json_object_new_string(m_key));
    json_object_object_add(props, "optimization_problem_id", json_object_new_string(opt_id));
    json_object_object_add(props, "reoptimize", json_object_new_int(reoptimize));

    return request_with_owned_query(REQ_PUT, R4_API_HOST, props, body);
}

int remove_address_from_optimization(const char *address, const char *opt_id)
{
    json_object* props = json_object_new_object();
    json_object_object_add(props, "api_key", json_object_new_string(m_key));
    json_object_object_add(props, "optimization_problem_id", json_object_new_string(opt_id));
    json_object_object_add(props, "route_destination_id", json_object_new_string(address));
    return request_with_owned_query(REQ_DELETE, ADDRESS_HOST, props, NULL);
}

/* ACTIVITIES */
int get_all_activities(const struct Limit* pLimit)
{
    json_object* props = json_object_new_object();
    json_object_object_add(props, "api_key", json_object_new_string(m_key));
    json_object_object_add(props, "offset", json_object_new_int(pLimit->offset));
    json_object_object_add(props, "limit", json_object_new_int(pLimit->limit));
    return request_with_owned_query(REQ_GET, ACTIVITIES_HOST, props, NULL);
}

int get_team_activities(const char *route_id, const char *team)
{
    json_object* props = json_object_new_object();
    json_object_object_add(props, "api_key", json_object_new_string(m_key));
    json_object_object_add(props, "route_id", json_object_new_string(route_id));
    json_object_object_add(props, "team", json_object_new_string(team));
    return request_with_owned_query(REQ_GET, ACTIVITIES_HOST, props, NULL);
}

int log_custom_activity(const char *route_id, const char *activity_type, const char *activity_message)
{
    if (!route_id || !activity_type || !activity_message)
        return ERR_PARAM;

    json_object *props = json_object_new_object();
    json_object *body = json_object_new_object();
    struct curl_slist *headers = curl_slist_append(NULL, "Content-Type: application/json");
    int result = ERR_CURL;
    if (props && body && headers) {
        json_object_object_add(props, "api_key", json_object_new_string(m_key));
        json_object_object_add(body, "route_id", json_object_new_string(route_id));
        json_object_object_add(body, "activity_type", json_object_new_string(activity_type));
        json_object_object_add(body, "activity_message", json_object_new_string(activity_message));
        result = perform_request(REQ_POST, NULL, props, json_payload(body),
                                 ACTIVITY_FEED_URL, NULL, headers);
        curl_easy_setopt(curl, CURLOPT_HTTPHEADER, (struct curl_slist *)NULL);
    }
    curl_slist_free_all(headers);
    json_object_put(body);
    json_object_put(props);
    return result;
}

int get_activity_by_type(const char *type)
{
    json_object* props = json_object_new_object();
    json_object_object_add(props, "api_key", json_object_new_string(m_key));
    json_object_object_add(props, "type", json_object_new_string(type));

    return request_with_owned_query(REQ_GET, ACTIVITIES_HOST, props, NULL);
}

static int activity_feed_page(const char *route_id, const char *type, int limit, int offset)
{
    if (limit < 0 || offset < 0)
        return ERR_PARAM;
    char *escaped_route = route_id ? curl_easy_escape(curl, route_id, 0) : NULL;
    char *escaped_type = type ? curl_easy_escape(curl, type, 0) : NULL;
    char *prefix = NULL;
    int result = ERR_CURL;
    if ((!route_id || escaped_route) && (!type || escaped_type)) {
        prefix = curl_maprintf("%s?limit=%d&offset=%d%s%s%s%s", ACTIVITY_FEED_URL, limit, offset,
                              type ? "&activity_type=" : "", type ? escaped_type : "",
                              route_id ? "&route_id=" : "", route_id ? escaped_route : "");
        if (prefix)
            result = request_with_api_key(REQ_GET, prefix, NULL, "&", NULL);
    }
    curl_free(prefix);
    curl_free(escaped_type);
    curl_free(escaped_route);
    return result;
}

int get_account_activities_v5(int64_t offset, int64_t limit)
{
    if (!*m_key || offset < 0 || limit < 0)
        return ERR_PARAM;
    char *key = curl_easy_escape(curl, m_key, 0);
    if (!key)
        return ERR_CURL;
    char *url = curl_maprintf("https://wh.route4me.com/modules/api/v5.0/activity/feed"
                              "?api_key=%s&offset=%" PRId64 "&limit=%" PRId64, key, offset, limit);
    curl_free(key);
    if (!url)
        return ERR_CURL;
    int result = transfer_request(REQ_GET, url, NULL, NULL, NULL, V5_STATUS_RESPONSE);
    curl_free(url);
    if (result)
        return result;
    json_object *page = getJSONResponse(), *rows = NULL, *total = NULL, *errors = NULL;
    if (json_object_object_get_ex(page, "errors", &errors) && errors) {
        const char message[] = "Account activity feed returned a service error";
        setCurrentResponse(ERR_API, message, sizeof(message) - 1);
        return ERR_API;
    }
    if (json_object_is_type(page, json_type_object) &&
        (!json_object_object_get_ex(page, "results", &rows) || !rows || json_array_contains_only(rows, json_type_object)) &&
        (!json_object_object_get_ex(page, "total", &total) || !total || json_object_is_type(total, json_type_int)))
        return 0;
    json_object_put(current_response.m_json_resp);
    current_response.m_json_resp = NULL;
    const char message[] = "Expected a V5 activity page with results and an integer total";
    setCurrentResponse(ERR_JSON, message, sizeof(message) - 1);
    return ERR_JSON;
}

int get_activity_feed(int limit, int offset)
{
    return activity_feed_page(NULL, NULL, limit, offset);
}

int get_activity_feed_by_type(const char *type, int limit, int offset)
{
    if (str_empty(type))
        return ERR_PARAM;
    return activity_feed_page(NULL, type, limit, offset);
}

int get_activity_feed_by_route(const char *route_id, const char *type, int limit, int offset)
{
    if (str_empty(route_id) || str_empty(type))
        return ERR_PARAM;
    return activity_feed_page(route_id, type, limit, offset);
}

int get_oa_activity_feed(int64_t from_ts, int64_t trim_ts)
{
    if (from_ts < 0 || trim_ts < from_ts)
        return ERR_PARAM;
    char *prefix = curl_maprintf(OA_FEED_URL "/all?from_ts=%lld&trim_ts=%lld",
                                (long long)from_ts, (long long)trim_ts);
    if (!prefix)
        return ERR_CURL;
    int result = request_with_api_key(REQ_GET, prefix, NULL, "&", NULL);
    curl_free(prefix);
    return result;
}

int get_oa_activity_feed_event(const char *event_id)
{
    if (!valid_path_id(event_id))
        return ERR_PARAM;
    return request_with_api_key(REQ_GET, OA_FEED_URL "/event/",
                                event_id, "?", NULL);
}

int set_oa_activity_feed_event_hidden(const char *event_id, int hidden)
{
    if (!valid_path_id(event_id) || !event_id[strspn(event_id, " \t\r\n\v\f")] ||
        !m_key[strspn(m_key, " \t\r\n\v\f")] || (hidden != 0 && hidden != 1))
        return ERR_PARAM;
    char *url = url_with_api_key(OA_FEED_URL "/event/", event_id, hidden ? "?hide=true&" : "?hide=false&");
    int result = request_json_url(REQ_GET, url, NULL, PRIVATE_OPTIONAL_JSON, true);
    curl_free(url);
    return result;
}

int get_oa_activity_feed_by_visibility(int hidden, const int64_t *from_ts, const int64_t *trim_ts)
{
    if (!m_key[strspn(m_key, " \t\r\n\v\f")] || (hidden != 0 && hidden != 1))
        return ERR_PARAM;

    struct byte_buffer query = {0};
    int result = ERR_CURL;
    if (append_text(&query, OA_FEED_URL "/all?hidden=") && append_text(&query, hidden ? "true" : "false") &&
        (!from_ts || append_query_integer(&query, "from_ts", *from_ts)) &&
        (!trim_ts || append_query_integer(&query, "trim_ts", *trim_ts))) {
        char *url = url_with_api_key(query.memory, NULL, "&");
        result = request_json_url(REQ_GET, url, NULL, PRIVATE_JSON_OR_EMPTY, true);
        curl_free(url);
    }
    free(query.memory);
    if (!result && getJSONResponse() && !json_object_is_type(getJSONResponse(), json_type_object)) {
        json_object_put(current_response.m_json_resp);
        current_response.m_json_resp = NULL;
        const char message[] = "Expected an OA activity feed object";
        setCurrentResponse(ERR_JSON, message, sizeof(message) - 1);
        return ERR_JSON;
    }
    return result;
}

/* USERS */
#define USERS_V4_URL "https://api.route4me.com/api.v4/user.php"
#define TEAM_USERS_URL "https://wh.route4me.com/modules/api/v5.0/team/users"

int list_users_v4(void)
{
    return request_with_api_key(REQ_GET, USERS_V4_URL, NULL, "?", NULL);
}

int list_drivers(void)
{
    return get_json_with_api_key_2xx("https://api.route4me.com/api/drivers/view_drivers.php",
                                    "Driver directory request returned an unsuccessful HTTP status");
}

int get_user_v4(int64_t member_id)
{
    if (member_id <= 0)
        return ERR_PARAM;
    char id[sizeof(int64_t) * CHAR_BIT + 1];
    snprintf(id, sizeof(id), "%" PRId64, member_id);
    return request_with_api_key(REQ_GET, USERS_V4_URL "?member_id=", id, "&", NULL);
}

int create_user_v4(const char *json_body)
{
    if (str_empty(json_body))
        return ERR_PARAM;
    return request_with_api_key(REQ_POST, USERS_V4_URL, NULL, "?", json_body);
}

int update_user_v4(const char *json_body)
{
    if (str_empty(json_body))
        return ERR_PARAM;
    return request_with_api_key(REQ_PUT, USERS_V4_URL, NULL, "?", json_body);
}

int remove_user_v4(int64_t member_id)
{
    if (member_id <= 0)
        return ERR_PARAM;
    char body[64];
    snprintf(body, sizeof(body), "{\"member_id\":%" PRId64 "}", member_id);
    return request_with_api_key(REQ_DELETE, USERS_V4_URL, NULL, "?", body);
}

int get_account_profile(void)
{
    if (!*m_key || strpbrk(m_key, "\r\n"))
        return ERR_PARAM;
    char authorization[sizeof("Authorization: Bearer ") + sizeof(m_key)];
    snprintf(authorization, sizeof(authorization), "Authorization: Bearer %s", m_key);
    struct curl_slist *headers = curl_slist_append(NULL, authorization);
    if (!headers)
        return ERR_CURL;
    int result = transfer_request(REQ_GET, "https://wh.route4me.com/modules/api/v5.0/profile-api",
                                  NULL, NULL, headers, STRICT_JSON);
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, (struct curl_slist *)NULL);
    curl_slist_free_all(headers);
    return result;
}

int list_team_users(void)
{
    return request_with_api_key(REQ_GET, TEAM_USERS_URL, NULL, "?", NULL);
}

int get_member_capabilities(void)
{
    return request_with_api_key(REQ_GET, "https://api.route4me.com/api/member/capabilities.php",
                                NULL, "?", NULL);
}

int get_auth_history_config_v5(void)
{
    return get_json_with_api_key_2xx("https://wh.route4me.com/modules/api/v5.0/auth-history/apiconf",
                                    "Account configuration request returned an unsuccessful HTTP status");
}

int get_member_configuration_settings_v5(void)
{
    return get_json_with_api_key_2xx("https://wh.route4me.com/modules/api/v5.0/member-configuration-settings",
                                    "Member configuration settings request returned an unsuccessful HTTP status");
}

#define DRIVER_REVIEWS_URL "https://wh.route4me.com/modules/api/v5.0/driver-reviews"

static bool append_query_pair(struct byte_buffer *query, const char *name, const char *encoded)
{
    return append_text(query, query->size ? "&" : "?") && append_text(query, name) &&
           append_text(query, "=") && append_text(query, encoded);
}

static bool append_review_text(struct byte_buffer *query, const char *name, const char *value)
{
    if (!value)
        return true;
    char *encoded = curl_easy_escape(curl, value, 0);
    bool added = encoded && append_query_pair(query, name, encoded);
    curl_free(encoded);
    return added;
}

static bool append_query_integer(struct byte_buffer *query, const char *name, int64_t value)
{
    char number[sizeof(value) * CHAR_BIT + 1];
    snprintf(number, sizeof(number), "%" PRId64, value);
    return append_query_pair(query, name, number);
}

static bool append_review_filters(struct byte_buffer *query, const struct DriverReviewQuery *filters)
{
    if (!append_review_text(query, "comments", filters->comments) ||
        !append_review_text(query, "start", filters->start) || !append_review_text(query, "end", filters->end) ||
        !append_review_text(query, "text", filters->text) || !append_review_text(query, "tracking_number", filters->tracking_number))
        return false;
    for (size_t i = 0; i < filters->rating_count; ++i) {
        if (!append_query_integer(query, "rating", filters->ratings[i]))
            return false;
    }
    for (size_t i = 0; i < filters->member_id_count; ++i) {
        if (!append_query_integer(query, "member_ids", filters->member_ids[i]))
            return false;
    }
    return (!filters->page || append_query_integer(query, "page", filters->page)) &&
           (!filters->per_page || append_query_integer(query, "per_page", filters->per_page));
}

static int driver_review_request(enum DriverReviewAuth auth, enum ReqType method, const char *rating_id,
                                 const struct DriverReviewQuery *filters, const char *body)
{
    if ((auth != DRIVER_REVIEW_QUERY_KEY && auth != DRIVER_REVIEW_BEARER) || !*m_key)
        return ERR_PARAM;
    struct byte_buffer query = {0};
    int result = ERR_CURL;
    char *id = rating_id ? curl_easy_escape(curl, rating_id, 0) : NULL;
    if ((!rating_id || id) &&
        (auth == DRIVER_REVIEW_BEARER || append_review_text(&query, "api_key", m_key)) &&
        (!filters || append_review_filters(&query, filters))) {
        char *url = curl_maprintf(DRIVER_REVIEWS_URL "%s%s%s", id ? "/" : "", id ? id : "",
                                  query.memory ? query.memory : "");
        if (url) {
            result = auth == DRIVER_REVIEW_BEARER ?
                bearer_request_format(method, url, body, true, STRICT_2XX_JSON) :
                request_json_url(method, url, body, STRICT_2XX_JSON, body != NULL);
            curl_free(url);
        }
    }
    curl_free(id);
    free(query.memory);
    return result;
}

int list_driver_reviews_v5(enum DriverReviewAuth auth, const struct DriverReviewQuery *query)
{
    if (query && (query->page < 0 || query->per_page < 0 ||
                  (query->rating_count && !query->ratings) || (query->member_id_count && !query->member_ids) ||
                  (query->comments && strcmp(query->comments, "absence") && strcmp(query->comments, "presence"))))
        return ERR_PARAM;
    return driver_review_request(auth, REQ_GET, NULL, query, NULL);
}

int get_driver_review_v5(enum DriverReviewAuth auth, const char *rating_id)
{
    if (!valid_path_id(rating_id))
        return ERR_PARAM;
    return driver_review_request(auth, REQ_GET, rating_id, NULL, NULL);
}

int create_driver_review_v5(enum DriverReviewAuth auth, const char *json_body)
{
    if (str_empty(json_body))
        return ERR_PARAM;
    return driver_review_request(auth, REQ_POST, NULL, NULL, json_body);
}

int update_driver_review_v5(enum DriverReviewAuth auth, const char *rating_id,
                            enum ReqType method, const char *json_body)
{
    if ((method != REQ_PUT && method != REQ_PATCH) || !valid_path_id(rating_id) || str_empty(json_body))
        return ERR_PARAM;
    return driver_review_request(auth, method, rating_id, NULL, json_body);
}

int get_driver_review_settings_v5(const char *tracking_number)
{
    if (!*m_key || str_empty(tracking_number))
        return ERR_PARAM;
    return request_with_api_key_format(REQ_GET, DRIVER_REVIEWS_URL "/settings/get?tracking_number=",
                                       tracking_number, "&", NULL, STRICT_2XX_JSON);
}

int get_member_driver_review_settings_v5(void)
{
    if (!*m_key)
        return ERR_PARAM;
    return request_with_api_key_format(REQ_GET, DRIVER_REVIEWS_URL "/settings/get-by-member",
                                       NULL, "?", NULL, STRICT_2XX_JSON);
}

static bool valid_driver_settings_ack(json_object *reply)
{
    json_object *field = NULL;
    if (!json_object_is_type(reply, json_type_object) ||
        (json_object_object_get_ex(reply, "status", &field) && field && !json_object_is_type(field, json_type_boolean)))
        return false;
    const char *const codes[] = {"code", "exit_code"};
    for (size_t i = 0; i < sizeof(codes) / sizeof(codes[0]); ++i) {
        if (json_object_object_get_ex(reply, codes[i], &field) && field &&
            !json_object_is_type(field, json_type_int) && !json_object_is_type(field, json_type_double))
            return false;
    }
    if (!json_object_object_get_ex(reply, "messages", &field) || !field)
        return true;
    if (!json_object_is_type(field, json_type_object))
        return false;
    json_object_object_foreach(field, name, notes) {
        (void)name;
        if (notes && !json_array_contains_only(notes, json_type_string))
            return false;
    }
    return true;
}

int upload_driver_review_settings_v5(const char *json_body, long *http_status)
{
    if (http_status)
        *http_status = 0;
    if (!*m_key)
        return ERR_PARAM;
    json_object *settings = NULL;
    int result = parse_object_body(json_body, &settings);
    if (result)
        return result;
    json_object *value = NULL;
    bool valid = (!json_object_object_get_ex(settings, "question", &value) ||
                  json_object_is_type(value, json_type_string)) &&
                 (!json_object_object_get_ex(settings, "logo_background_color", &value) ||
                  json_object_is_type(value, json_type_string));
    json_object_put(settings);
    if (!valid)
        return ERR_PARAM;
    char *url = url_with_api_key(DRIVER_REVIEWS_URL "/settings/upload", NULL, "?");
    if (!url)
        return ERR_CURL;
    result = request_json_url(REQ_POST, url, json_body, V5_STATUS_RESPONSE, true);
    curl_free(url);
    if (http_status && (result == 0 || result == ERR_CURL_RESP || result == ERR_JSON))
        curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, http_status);
    if (result)
        return result;
    json_object *reply = getJSONResponse();
    if (!valid_driver_settings_ack(reply)) {
        json_object_put(reply);
        current_response.m_json_resp = NULL;
        const char message[] = "Invalid driver review settings acknowledgment";
        setCurrentResponse(ERR_JSON, message, sizeof(message) - 1);
        return ERR_JSON;
    }
    if (json_object_object_get_ex(reply, "status", &value) && value && !json_object_get_boolean(value)) {
        const char message[] = "Driver review settings were declined";
        setCurrentResponse(ERR_API, message, sizeof(message) - 1);
        return ERR_API;
    }
    return 0;
}

static int team_user_request(enum ReqType method, int64_t member_id, const char *body)
{
    if (member_id <= 0 || (method == REQ_PATCH && str_empty(body)))
        return ERR_PARAM;
    char id[sizeof(int64_t) * CHAR_BIT + 1];
    snprintf(id, sizeof(id), "%" PRId64, member_id);
    return request_with_api_key(method, TEAM_USERS_URL "/", id, "?", body);
}

int get_team_user(int64_t member_id)
{
    return team_user_request(REQ_GET, member_id, NULL);
}

int create_team_user(const char *json_body)
{
    if (str_empty(json_body))
        return ERR_PARAM;
    return request_with_api_key(REQ_POST, TEAM_USERS_URL, NULL, "?", json_body);
}

int update_team_user(int64_t member_id, const char *json_body)
{
    return team_user_request(REQ_PATCH, member_id, json_body);
}

int add_driver_skills(int64_t member_id, const char *const *skills, size_t count)
{
    if (member_id <= 0 || !skills || !count)
        return ERR_PARAM;
    struct byte_buffer joined = {0};
    for (size_t i = 0; i < count; ++i) {
        if ((i && !append_text(&joined, ",")) || (skills[i] && !append_text(&joined, skills[i]))) {
            free(joined.memory);
            return ERR_CURL;
        }
    }
    if (joined.size > INT_MAX) {
        free(joined.memory);
        return ERR_PARAM;
    }
    json_object *value = json_object_new_string_len(joined.memory ? joined.memory : "", (int)joined.size);
    free(joined.memory);
    if (!value)
        return ERR_CURL;
    const char *quoted = json_object_to_json_string_ext(value, JSON_C_TO_STRING_PLAIN);
    char *body = quoted ? curl_maprintf("{\"custom_data\":{\"driver_skills\":%s}}", quoted) : NULL;
    json_object_put(value);
    if (!body)
        return ERR_CURL;
    int result = update_team_user(member_id, body);
    curl_free(body);
    return result;
}

int remove_team_user(int64_t member_id)
{
    return team_user_request(REQ_DELETE, member_id, NULL);
}

#define TEAM_BULK_INSERT_URL "https://wh.route4me.com/modules/api/v5.0/team/bulk-insert"

int bulk_create_team_users(const char *json_body, const char *conflicts)
{
    if (str_empty(json_body))
        return ERR_PARAM;
    if (!conflicts)
        return request_with_api_key(REQ_POST, TEAM_BULK_INSERT_URL, NULL, "?", json_body);
    if (strcmp(conflicts, "fail") && strcmp(conflicts, "overwrite") && strcmp(conflicts, "skip"))
        return ERR_PARAM;
    return request_with_api_key(REQ_POST, TEAM_BULK_INSERT_URL "?conflicts=",
                                conflicts, "&", json_body);
}

int get_all_users(void)
{
    json_object* props = json_object_new_object();
    json_object_object_add(props, "api_key", json_object_new_string(m_key));
    return request_with_owned_query(REQ_GET, USERS_HOST, props, NULL);
}

int authenticate_user(const struct Member *pMember)
{
    json_object* props = json_object_new_object();
    json_object_object_add(props, "api_key", json_object_new_string(m_key));

    const struct form_field fields[] = {
        {"strEmail", pMember->email, false},
        {"strPassword", pMember->password1, false},
        {"format", pMember->format, false}
    };
    int result = post_form(AUTHENTICATION_HOST, props, fields, sizeof(fields) / sizeof(fields[0]), NULL);
    json_object_put(props);
    return result;
}

static bool append_urlencoded_field_length(struct byte_buffer *body, const char *name, const char *value, int length)
{
    char *escaped = escape_form_value(value, length);
    if (!escaped)
        return false;
    bool added = (!body->size || append_text(body, "&")) && append_text(body, name) &&
                 append_text(body, "=") && append_text(body, escaped);
    curl_free(escaped);
    return added;
}

static bool append_urlencoded_field(struct byte_buffer *body, const char *name, const char *value)
{
    return append_urlencoded_field_length(body, name, value, 0);
}

static void set_mark_visit_http_error(const char *body, size_t size)
{
    const char *message = "Invalid status code";
    struct byte_buffer joined = {0};
    json_object *reply = NULL, *errors = NULL;
    if (body && size == strlen(body) && parse_object_body(body, &reply) == 0) {
        json_object_object_foreach(reply, name, field) {
            if (curl_strequal(name, "errors"))
                errors = field;
        }
        if (json_object_is_type(errors, json_type_array)) {
            size_t count = json_object_array_length(errors);
            for (size_t i = 0; i < count; ++i) {
                json_object *item = json_object_array_get_idx(errors, i);
                if ((item && !json_object_is_type(item, json_type_string)) ||
                    (i && !append_text(&joined, ",")) ||
                    (item && !append_text(&joined, json_object_get_string(item))))
                    break;
                if (i + 1 == count)
                    message = joined.memory ? joined.memory : "";
            }
        }
    }
    setCurrentResponse(ERR_CURL_RESP, message, strlen(message));
    json_object_put(reply);
    free(joined.memory);
}

int mark_route_address_visited(const char *route_id, const char *address_id, int visited,
                               int64_t member_id, int *status)
{
    if (!status)
        return ERR_PARAM;
    *status = 0;
    if (!*m_key || (visited != 0 && visited != 1))
        return ERR_PARAM;
    struct byte_buffer query = {0};
    char member[sizeof("-9223372036854775808")];
    snprintf(member, sizeof(member), "%" PRId64, member_id);
    int result = ERR_CURL;
    if ((str_empty(address_id) || append_urlencoded_field(&query, "address_id", address_id)) &&
        append_urlencoded_field(&query, "api_key", m_key) && append_text(&query, "&format=json") &&
        (!visited || append_text(&query, "&is_visited=1")) &&
        (!member_id || append_urlencoded_field(&query, "member_id", member)) &&
        (str_empty(route_id) || append_urlencoded_field(&query, "route_id", route_id))) {
        char *url = curl_maprintf("https://www.route4me.com/api/route/mark_address_visited.php?%s", query.memory);
        result = request_json_url(REQ_PUT, url, "{}\n", GO_MARK_VISIT_RESPONSE, false);
        curl_free(url);
    }
    free(query.memory);
    if (result)
        return result;
    json_object *reply = getJSONResponse();
    if (!reply)
        return 0;
    if (json_object_is_type(reply, json_type_object)) {
        int marked = 0;
        json_object_object_foreach(reply, name, value) {
            if (!curl_strequal(name, "status") || !value)
                continue;
            if (!json_object_is_type(value, json_type_boolean))
                goto invalid_reply;
            marked = json_object_get_boolean(value);
        }
        *status = marked;
        return 0;
    }
invalid_reply:
    json_object_put(current_response.m_json_resp);
    current_response.m_json_resp = NULL;
    const char message[] = "Expected a mark-visited reply with a boolean or null status";
    setCurrentResponse(ERR_JSON, message, sizeof(message) - 1);
    return ERR_JSON;
}

static int send_route_address_json(enum ReqType method, const char *endpoint, json_object *payload,
                                   const char *destination_id, const char *route_id, int route_id_length)
{
    struct byte_buffer query = {0};
    char *url = NULL, *body = NULL;
    int result = ERR_CURL;
    if (!append_urlencoded_field(&query, "api_key", m_key) || !append_text(&query, "&format=json") ||
        (destination_id && !append_urlencoded_field(&query, "route_destination_id", destination_id)) ||
        (route_id && !append_urlencoded_field_length(&query, "route_id", route_id, route_id_length)))
        goto done;
    const char *json = json_object_to_json_string_ext(payload, JSON_C_TO_STRING_PLAIN);
    if (!json)
        goto done;
    body = curl_maprintf("%s\n", json);
    url = curl_maprintf("%s?%s", endpoint, query.memory);
    if (body && url)
        result = request_json_url(method, url, body, STRICT_200_JSON, false);
done:
    curl_free(body);
    curl_free(url);
    free(query.memory);
    return result;
}

int remove_address_from_route(const char *route_id, const char *destination_id)
{
    if (!*m_key || str_empty(route_id) || str_empty(destination_id))
        return ERR_PARAM;
    json_object *ids = json_object_new_object();
    int result = ERR_CURL;
    if (ids && add_json_member(ids, "RouteID", json_object_new_string(route_id)) &&
        add_json_member(ids, "RouteDestinationID", json_object_new_string(destination_id)))
        result = send_route_address_json(REQ_DELETE, "https://www.route4me.com/api.v4/route.php", ids,
                                         destination_id, route_id, 0);
    json_object_put(ids);
    if (result)
        return result;
    json_object *reply = getJSONResponse(), *deleted = NULL;
    if (!reply || (json_object_is_type(reply, json_type_object) &&
                   (!json_object_object_get_ex(reply, "deleted", &deleted) || !deleted ||
                    json_object_is_type(deleted, json_type_boolean))))
        return 0;
    const char message[] = "Expected a route removal reply with a boolean or null deleted field when present";
    json_object_put(current_response.m_json_resp);
    current_response.m_json_resp = NULL;
    setCurrentResponse(ERR_JSON, message, sizeof(message) - 1);
    return ERR_JSON;
}

int update_route_address_v4(json_object *address)
{
    if (!*m_key || !json_object_is_type(address, json_type_object))
        return ERR_PARAM;
    json_object *route = NULL, *destination = NULL;
    if (json_object_object_get_ex(address, "route_id", &route) && !json_object_is_type(route, json_type_string))
        return ERR_PARAM;
    const char *destination_id = NULL;
    if (json_object_object_get_ex(address, "route_destination_id", &destination)) {
        if (!json_object_is_type(destination, json_type_int) &&
            !(json_object_is_type(destination, json_type_double) && isfinite(json_object_get_double(destination))))
            return ERR_PARAM;
        destination_id = json_object_to_json_string_ext(destination, JSON_C_TO_STRING_PLAIN);
        if (!destination_id)
            return ERR_CURL;
    }
    int route_length = route ? json_object_get_string_len(route) : 0;
    int result = send_route_address_json(REQ_PUT, "https://www.route4me.com/api.v4/address.php", address,
                                         destination_id, route_length ? json_object_get_string(route) : NULL, route_length);
    json_object *reply = getJSONResponse();
    if (result || !reply || json_object_is_type(reply, json_type_object))
        return result;
    const char message[] = "Expected an address object or a null response";
    json_object_put(current_response.m_json_resp);
    current_response.m_json_resp = NULL;
    setCurrentResponse(ERR_JSON, message, sizeof(message) - 1);
    return ERR_JSON;
}

int export_route_v5(const char *route_id, const struct RouteExportOptions *options, size_t *length)
{
    if (!length)
        return ERR_PARAM;
    *length = 0;
    if (!*m_key || !valid_path_id(route_id))
        return ERR_PARAM;
    const char *format = options && options->format ? options->format : "csv";
    int all_fields = options && options->all_custom_fields ? *options->all_custom_fields : 1;
    if ((all_fields != 0 && all_fields != 1) || (options && options->column_count && !options->columns))
        return ERR_PARAM;
    char *url = url_with_api_key("https://wh.route4me.com/modules/api/v5.0/route-export/", route_id, "/export?");
    struct byte_buffer body = {0};
    int result = ERR_CURL;
    if (!url || !append_urlencoded_field(&body, "all_custom_fields", all_fields ? "True" : "False") ||
        !append_urlencoded_field(&body, "format", format))
        goto done;
    if (options) {
        for (size_t i = 0; i < options->column_count; ++i) {
            if (!options->columns[i]) {
                result = ERR_PARAM;
                goto done;
            }
            if (!append_urlencoded_field(&body, "columns", options->columns[i]))
                goto done;
        }
    }
    /* POSTFIELDS supplies the form Content-Type. The default Accept allows every export format. */
    result = transfer_request_with_size(REQ_POST, url, body.memory, NULL, NULL, ROUTE_EXPORT_DOWNLOAD, length);
done:
    free(body.memory);
    curl_free(url);
    return result;
}

static bool add_mime_text_field(curl_mime *form, const char *name, const char *value)
{
    curl_mimepart *part = curl_mime_addpart(form);
    return part && curl_mime_name(part, name) == CURLE_OK &&
           curl_mime_data(part, value, CURL_ZERO_TERMINATED) == CURLE_OK;
}

static bool add_registration_field(curl_mime *form, struct byte_buffer *body,
                                   const char *name, const char *value)
{
    return form ? add_mime_text_field(form, name, value) : append_urlencoded_field(body, name, value);
}

int register_account(enum AccountRegistrationEncoding encoding, const char *plan,
                     const int *member_type, int accept_terms, const json_object *fields)
{
    static const char endpoint[] = "https://api.route4me.com/actions/register_action.php";
    bool multipart = encoding == REGISTRATION_MULTIPART;
    if ((!multipart && encoding != REGISTRATION_URLENCODED) || str_empty(plan) ||
        (multipart && member_type) || (accept_terms != 0 && accept_terms != 1) ||
        !json_object_is_type(fields, json_type_object) || !json_object_object_length(fields))
        return ERR_PARAM;

    char *url = curl_maprintf("%s", endpoint);
    char selector[32];
    if (member_type)
        snprintf(selector, sizeof(selector), "%d", *member_type);
    curl_mime *form = NULL;
    struct byte_buffer body = {0};
    int result = ERR_CURL;
    if (!url || !append_query_filter(&url, "plan", plan) ||
        !append_query_filter(&url, "member_type", member_type ? selector : NULL) ||
        (!multipart && *m_key && !append_query_filter(&url, "api_key", m_key)))
        goto done;
    if (multipart && !(form = curl_mime_init(curl)))
        goto done;
    if (!add_registration_field(form, &body, "chkTerms", accept_terms ? "1" : "0"))
        goto done;

    json_object_object_foreach(fields, name, value) {
        if (!*name || !strcmp(name, "chkTerms") ||
            name[strspn(name, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_")] ||
            !json_object_is_type(value, json_type_string) ||
            strlen(json_object_get_string(value)) != (size_t)json_object_get_string_len(value)) {
            result = ERR_PARAM;
            goto done;
        }
        if (!add_registration_field(form, &body, name, json_object_get_string(value)))
            goto done;
    }
    /* libcurl sets the URL-encoded content type for POSTFIELDS and the boundary for MIMEPOST. */
    result = transfer_request(REQ_POST, url, body.memory, form, NULL, ACCOUNT_REGISTRATION_RESPONSE);
    if (form)
        curl_easy_setopt(curl, CURLOPT_MIMEPOST, (curl_mime *)NULL);
done:
    curl_mime_free(form);
    free(body.memory);
    curl_free(url);
    return result;
}

int register_for_webinar(enum WebinarRegistrationEncoding encoding, const struct WebinarRegistration *registration)
{
    if (!registration || (encoding != WEBINAR_REGISTRATION_FORM && encoding != WEBINAR_REGISTRATION_JSON))
        return ERR_PARAM;
    const struct form_field fields[] = {
        {"email_address", registration->email_address, false},
        {"first_name", registration->first_name, false},
        {"last_name", registration->last_name, false},
        {"phone_number", registration->phone_number, false},
        {"company_name", registration->company_name, false},
        {"member_id", registration->member_id, false},
        {"webiinar_date", registration->webinar_date, false}
    };
    size_t count = sizeof(fields) / sizeof(fields[0]);
    for (size_t i = 0; i < count; ++i)
        if (!fields[i].value)
            return ERR_PARAM;

    if (encoding == WEBINAR_REGISTRATION_JSON) {
        json_object *body = json_object_new_object();
        if (!body)
            return ERR_CURL;
        int result = ERR_CURL;
        for (size_t i = 0; i < count; ++i) {
            if (!add_json_member(body, fields[i].name, json_object_new_string(fields[i].value)))
                goto json_done;
        }
        const char *payload = json_payload(body);
        if (payload)
            result = request_with_api_key_format(REQ_POST, "https://www.route4me.com/actions/webinar_register.php?format=json",
                                                 NULL, "&", payload, WEBINAR_JSON_RESPONSE);
json_done:
        json_object_put(body);
        return result;
    }

    struct byte_buffer body = {0};
    int result = ERR_CURL;
    for (size_t i = 0; i < count; ++i) {
        if (!add_registration_field(NULL, &body, fields[i].name, fields[i].value))
            goto done;
    }
    char *url = url_with_api_key("https://api.route4me.com/actions/webinar_register.php", NULL, "?");
    if (url)
        result = transfer_request(REQ_POST, url, body.memory, NULL, NULL, WEBINAR_FORM_RESPONSE);
    curl_free(url);
done:
    free(body.memory);
    return result;
}

int modify_user(const char *data, enum ReqType req)
{
    char *url = url_with_api_key("https://www.route4me.com/api/member/view_users.php", NULL, "?");
    int result = url ? transfer_request(req, url, data, NULL, NULL, LEGACY_CONTAINER_JSON) : ERR_CURL;
    curl_free(url);
    return result;
}

int validate_session(const char *session_id, const char *member_id, const char *format)
{
    json_object* props = json_object_new_object();
    json_object_object_add(props, "api_key", json_object_new_string(m_key));
    json_object_object_add(props, "session_guid", json_object_new_string(session_id));
    json_object_object_add(props, "member_id", json_object_new_string(member_id));
    json_object_object_add(props, "format", json_object_new_string(format));
    return request_with_owned_query(REQ_GET, VALIDATE_SESSION, props, NULL);
}

int expire_member_session(const char *session_guid, int64_t user_id, size_t *response_size)
{
    if (!response_size)
        return ERR_PARAM;
    *response_size = 0;
    if (!session_guid || !session_guid[strspn(session_guid, " \t\r\n\v\f")] ||
        !m_key[strspn(m_key, " \t\r\n\v\f")] || user_id <= 0)
        return ERR_PARAM;

    char *key = curl_easy_escape(curl, m_key, 0);
    char *session = curl_easy_escape(curl, session_guid, 0);
    char *url = NULL;
    if (key && session) {
        url = curl_maprintf("https://api.route4me.com/datafeed/session/expire_session.php"
                            "?api_key=%s&session_guid=%s&user_id=%" PRId64 "&format=json",
                            key, session, user_id);
    }
    curl_free(key);
    curl_free(session);
    cleanCurrentResponse();
    if (!url)
        return ERR_CURL;
    int result = transfer_request_with_size(REQ_GET, url, NULL, NULL, NULL, PRIVATE_200_BYTES, response_size);
    curl_easy_reset(curl);
    curl_free(url);
    return result;
}

int validate_session_json(enum SessionValidationProfile profile, const char *session_id, int64_t member_id)
{
    if ((profile != SESSION_VALIDATION_MEMBER_RESPONSE && profile != SESSION_VALIDATION_AUTHENTICATED_MEMBER) ||
        !*m_key || str_empty(session_id) || member_id <= 0)
        return ERR_PARAM;
    const bool member_response = profile == SESSION_VALIDATION_MEMBER_RESPONSE;
    const char *endpoint = "https://api.route4me.com/datafeed/session/validate_session.php";
    char *key = member_response ? escape_form_value(m_key, 0) : curl_easy_escape(curl, m_key, 0);
    char *session = member_response ? escape_form_value(session_id, 0) : curl_easy_escape(curl, session_id, 0);
    char *url = NULL;
    if (key && session) {
        if (member_response)
            url = curl_maprintf("%s?api_key=%s&session_guid=%s&member_id=%" PRId64 "&format=json",
                                endpoint, key, session, member_id);
        else
            url = curl_maprintf("%s?session_guid=%s&member_id=%" PRId64 "&frmt=json&api_key=%s",
                                endpoint, session, member_id, key);
    }
    curl_free(key);
    curl_free(session);
    int result = request_json_url_with_headers(REQ_GET, url, NULL, STRICT_2XX_JSON, !member_response, true);
    curl_free(url);
    if (result)
        return result;

    json_object *reply = getJSONResponse(), *status = NULL, *member = NULL;
    if (!reply && member_response)
        return 0;
    if (json_object_is_type(reply, json_type_object)) {
        json_object_object_get_ex(reply, "member_id", &member);
        if (member_response) {
            json_object_object_get_ex(reply, "status", &status);
            if ((!status || json_object_is_type(status, json_type_boolean)) &&
                (!member || (json_object_is_type(member, json_type_int) && json_object_get_uint64(member) <= INT64_MAX)))
                return 0;
        } else if (json_object_object_get_ex(reply, "authenticated", &status) &&
                   json_object_is_type(status, json_type_boolean) &&
                   (json_object_is_type(member, json_type_int) ||
                    (json_object_is_type(member, json_type_double) && isfinite(json_object_get_double(member))))) {
            if (json_object_get_boolean(status))
                return 0;
            const char message[] = "Session is not authenticated";
            setCurrentResponse(ERR_API, message, sizeof(message) - 1);
            return ERR_API;
        }
    }
    const char message[] = "Unexpected session validation response";
    json_object_put(current_response.m_json_resp);
    current_response.m_json_resp = NULL;
    setCurrentResponse(ERR_JSON, message, sizeof(message) - 1);
    return ERR_JSON;
}

int get_subusers(void)
{
    json_object* props = json_object_new_object();
    json_object_object_add(props, "api_key", json_object_new_string(m_key));
    return request_with_owned_query(REQ_GET, USERS_HOST, props, NULL);
}

/* TRACKING */
int asset_tracking(const char *id)
{
    json_object* props = json_object_new_object();
    json_object_object_add(props, "api_key", json_object_new_string(m_key));
    json_object_object_add(props, "tracking", json_object_new_string(id));
    return request_with_owned_query(REQ_GET, TRACKING_HOST, props, NULL);
}

#define USER_LOCATIONS_URL "https://api.route4me.com/api/track/view_user_locations.php"

int export_member_tracking_history_v5(int64_t member_id)
{
    if (!*m_key || member_id <= 0)
        return ERR_PARAM;
    char *key = curl_easy_escape(curl, m_key, 0);
    if (!key)
        return ERR_CURL;
    char *url = curl_maprintf("https://wh.route4me.com/modules/api/v5.0/tracking-history/export"
                              "?api_key=%s&format=json&member_id=%" PRId64, key, member_id);
    curl_free(key);
    int result = request_json_url(REQ_GET, url, NULL, STRICT_2XX_JSON, false);
    curl_free(url);
    if (result)
        return result;

    json_object *rows = NULL;
    if (json_object_object_get_ex(getJSONResponse(), "data", &rows) &&
        json_array_contains_only(rows, json_type_object))
        return 0;
    json_object_put(current_response.m_json_resp);
    current_response.m_json_resp = NULL;
    const char message[] = "Expected a tracking history object with a data array of records";
    setCurrentResponse(ERR_JSON, message, sizeof(message) - 1);
    return ERR_JSON;
}

int purchase_user_license(json_object *purchase)
{
    static const char *const required[] = {
        "member_id", "session_guid", "device_id", "device_type",
        "subscription_name", "token", "payload", "format"
    };
    if (!json_object_is_type(purchase, json_type_object))
        return ERR_PARAM;
    for (size_t i = 0; i < sizeof(required) / sizeof(required[0]); ++i) {
        if (!json_object_object_get_ex(purchase, required[i], NULL))
            return ERR_PARAM;
    }
    const char *body = json_payload(purchase);
    return body ? request_with_api_key_format(REQ_POST, "https://api.route4me.com/api/member/user_license.php",
                                              NULL, "?", body, USER_LICENSE_RESPONSE) : ERR_CURL;
}

int verify_device_license(const char *device_id, const char *device_type, const char *format)
{
    if (str_empty(device_id) || str_empty(device_type) || str_empty(format))
        return ERR_PARAM;
    json_object *body = json_object_new_object();
    if (!body)
        return ERR_CURL;
    int result = ERR_CURL;
    if (add_json_member(body, "device_id", json_object_new_string(device_id)) &&
        add_json_member(body, "device_type", json_object_new_string(device_type)) &&
        add_json_member(body, "format", json_object_new_string(format))) {
        const char *payload = json_payload(body);
        if (payload)
            result = request_with_api_key_format(REQ_POST, "https://api.route4me.com/api/device/verify_device_license.php",
                                                 NULL, "?", payload, DEVICE_LICENSE_RESPONSE);
    }
    json_object_put(body);
    return result;
}

int get_user_locations(void)
{
    return request_with_api_key(REQ_GET, USER_LOCATIONS_URL, NULL, "?", NULL);
}

static int append_filtered_member(json_object *matches, json_object *record, json_object *positions)
{
    json_object *member = json_object_new_object();
    if (!member)
        return ERR_CURL;
    json_object_object_foreach(record, name, value) {
        json_object *source = strcmp(name, "tracking") == 0 ? positions : value;
        json_object *copy = NULL;
        if ((source && json_object_deep_copy(source, &copy, NULL) != 0) ||
            json_object_object_add(member, name, copy) != 0) {
            json_object_put(copy);
            json_object_put(member);
            return ERR_CURL;
        }
    }
    return append_json_item(matches, member) ? 0 : ERR_CURL;
}

static int select_member_positions(json_object *matches, json_object *record, const char *route_id, size_t length)
{
    json_object *tracking = NULL, *positions = NULL;
    if (!record)
        return 0;
    if (!json_object_is_type(record, json_type_object))
        return ERR_JSON;
    if (!json_object_object_get_ex(record, "tracking", &tracking) || !tracking)
        return 0;
    bool single = json_object_is_type(tracking, json_type_object);
    if (!single && !json_object_is_type(tracking, json_type_array))
        return ERR_JSON;
    size_t count = single ? 1 : json_object_array_length(tracking);
    int result = 0;
    for (size_t i = 0; i < count; ++i) {
        json_object *position = single ? tracking : json_object_array_get_idx(tracking, i);
        json_object *id = NULL;
        if (!position)
            continue;
        if (!json_object_is_type(position, json_type_object) ||
            (json_object_object_get_ex(position, "route_id", &id) && id && !json_object_is_type(id, json_type_string))) {
            result = ERR_JSON;
            break;
        }
        if (!id || (size_t)json_object_get_string_len(id) != length ||
            memcmp(json_object_get_string(id), route_id, length))
            continue;
        if (!positions)
            positions = json_object_new_array();
        if (!positions || !append_json_item(positions, json_object_get(position))) {
            result = ERR_CURL;
            break;
        }
    }
    if (!result && positions)
        result = append_filtered_member(matches, record, positions);
    json_object_put(positions);
    return result;
}

static int compare_member_keys(const void *left, const void *right)
{
    return strcmp(*(const char *const *)left, *(const char *const *)right);
}

static int select_route_members(json_object *matches, json_object *records, const char *route_id)
{
    if (!records)
        return 0;
    size_t length = strlen(route_id);
    if (json_object_is_type(records, json_type_array)) {
        size_t count = json_object_array_length(records);
        for (size_t i = 0; i < count; ++i) {
            int result = select_member_positions(matches, json_object_array_get_idx(records, i), route_id, length);
            if (result)
                return result;
        }
        return 0;
    }
    if (!json_object_is_type(records, json_type_object))
        return ERR_JSON;
    size_t count = json_object_object_length(records);
    if (!count)
        return 0;
    const char **keys = calloc(count, sizeof(*keys));
    if (!keys)
        return ERR_CURL;
    size_t index = 0;
    json_object_object_foreach(records, key, record) {
        (void)record;
        keys[index++] = key;
    }
    qsort(keys, count, sizeof(*keys), compare_member_keys);
    int result = 0;
    for (size_t i = 0; i < count && !result; ++i)
        result = select_member_positions(matches, json_object_object_get(records, keys[i]), route_id, length);
    free(keys);
    return result;
}

int get_user_locations_for_route(const char *route_id, json_object **matches)
{
    if (!matches)
        return ERR_PARAM;
    *matches = NULL;
    if (!*m_key || str_empty(route_id))
        return ERR_PARAM;
    /* A caller may have obtained the ID from the preceding SDK response. */
    char *wanted = curl_maprintf("%s", route_id);
    if (!wanted)
        return ERR_CURL;
    char *key = escape_form_value(m_key, 0);
    char *url = key ? curl_maprintf("https://www.route4me.com/api/track/view_user_locations.php"
                                   "?api_key=%s&format=json", key) : NULL;
    curl_free(key);
    int result = request_json_url(REQ_GET, url, NULL, STRICT_200_JSON, false);
    curl_free(url);
    if (result) {
        curl_free(wanted);
        return result;
    }
    json_object *filtered = json_object_new_array();
    result = filtered ? select_route_members(filtered, getJSONResponse(), wanted) : ERR_CURL;
    curl_free(wanted);
    if (result) {
        json_object_put(filtered);
        if (result == ERR_JSON) {
            const char message[] = "Expected member location records with tracking positions";
            setCurrentResponse(ERR_JSON, message, sizeof(message) - 1);
        }
        return result;
    }
    *matches = filtered;
    return 0;
}

int search_user_locations(const char *query)
{
    if (str_empty(query))
        return ERR_PARAM;
    return request_with_api_key(REQ_GET, USER_LOCATIONS_URL "?query=", query, "&", NULL);
}

int find_asset_route(const char *query)
{
    if (str_empty(query))
        return ERR_PARAM;
    return request_with_api_key(REQ_GET, "https://api.route4me.com/api/asset/find_route.php?query=",
                                query, "&", NULL);
}

int get_device_location(const char *route_id, int start_date, int end_date, const char *period,
                        int last_position, const char *format)
{
    if (!route_id || !period || !format)
        return ERR_PARAM;
    json_object *props = json_object_new_object();
    if (!props)
        return ERR_CURL;
    if (!add_json_member(props, "api_key", json_object_new_string(m_key)) ||
        !add_json_member(props, "route_id", json_object_new_string(route_id)) ||
        !add_json_member(props, "format", json_object_new_string(format)) ||
        !add_json_member(props, "last_position", json_object_new_int(last_position)) ||
        !add_json_member(props, "time_period", json_object_new_string(period)) ||
        !add_json_member(props, "start_date", json_object_new_int(start_date)) ||
        !add_json_member(props, "end_date", json_object_new_int(end_date))) {
        json_object_put(props);
        return ERR_CURL;
    }
    /* Size the legacy URL from the serialized values so this entry point keeps its query
     * spelling, including the requested format and numeric last_position, for existing callers. */
    size_t capacity = strlen(ROUTE4ME_HOST) + strlen(LOCATION_HOST) + 1;
    int result = ERR_CURL;
    json_object_object_foreach(props, name, value) {
        const char *json = json_object_to_json_string(value);
        if (!json)
            goto done;
        size_t field = strlen(name) + 2;
        size_t length = strlen(json);
        if (field > SIZE_MAX - capacity || length > SIZE_MAX - capacity - field)
            goto done;
        capacity += field + length;
    }
    char *url = malloc(capacity);
    if (url) {
        strcpy(url, ROUTE4ME_HOST);
        strcat(url, LOCATION_HOST);
        make_arg(url, props);
        result = transfer_request(REQ_GET, url, NULL, NULL, NULL, LEGACY_CONTAINER_JSON);
        free(url);
    }
done:
    json_object_put(props);
    return result;
}

int calculate_address_distance(const char *start, const char *end, size_t *response_size)
{
    if (!response_size)
        return ERR_PARAM;
    *response_size = 0;
    if (str_empty(start) || str_empty(end) || !*m_key)
        return ERR_PARAM;
    char *url = url_with_api_key("https://api.route4me.com/api/distance.php", NULL, "?");
    int result = ERR_CURL;
    if (url && append_query_filter(&url, "end", end) && append_query_filter(&url, "start", start))
        result = transfer_request_with_size(REQ_GET, url, NULL, NULL, NULL, RAW_HTTP_BYTES, response_size);
    curl_free(url);
    return result;
}

int geocode_address(const char *address, const int *detailed)
{
    if (str_empty(address) || (detailed && *detailed != 0 && *detailed != 1))
        return ERR_PARAM;
    const char *query = "&format=json&";
    if (detailed)
        query = *detailed ? "&format=json&detailed=true&" : "&format=json&detailed=false&";
    return request_with_api_key(REQ_GET, "https://api.route4me.com/api/address.php?address=",
                                address, query, NULL);
}

int autocomplete_address(const char *address, int include_address_book, int include_orders)
{
    if (str_empty(address) || (include_address_book != 0 && include_address_book != 1) ||
        (include_orders != 0 && include_orders != 1))
        return ERR_PARAM;
    char query[sizeof("&include_ab=false&include_orders=false&")];
    snprintf(query, sizeof(query), "&include_ab=%s&include_orders=%s&",
             include_address_book ? "true" : "false", include_orders ? "true" : "false");
    return request_with_api_key(REQ_GET, "https://api.route4me.com/autocomplete.php?address=",
                                address, query, NULL);
}

int batch_geocoding(const char *addresses, const char *format)
{
    json_object* props = json_object_new_object();
    json_object_object_add(props, "api_key", json_object_new_string(m_key));
    json_object_object_add(props, "addresses", json_object_new_string(addresses));
    json_object_object_add(props, "format", json_object_new_string(format));
    return request_with_owned_query(REQ_POST, GEOCODER, props, "{}");
}

int reverse_geocoding(const char *addresses, const char *format)
{
    json_object* props = json_object_new_object();
    json_object_object_add(props, "api_key", json_object_new_string(m_key));
    json_object_object_add(props, "addresses", json_object_new_string(addresses));
    json_object_object_add(props, "format", json_object_new_string(format));
    return request_with_owned_query(REQ_POST, GEOCODER, props, "{}");
}

/* STREETS */
int get_street_address(int seqno)
{
    char url[2048];
    snprintf(url, sizeof(url), "%s%d/", STREETS_HOST, seqno);
    return request_with_api_key_format(REQ_GET, url, NULL, "?", NULL, LEGACY_CONTAINER_JSON);
}

int get_all_streets(const struct Limit *pLimit)
{
    char url[2048];
    if (pLimit != NULL)
        snprintf(url, sizeof(url), "%s%d/%d/", STREETS_HOST, pLimit->offset, pLimit->limit);
    else
        strcpy(url, STREETS_HOST);
    return request_with_api_key_format(REQ_GET, url, NULL, "?", NULL, LEGACY_CONTAINER_JSON);
}

int search_rapid_street_addresses(const char *zip_code, const char *house_number,
                                  const struct Limit *page)
{
    if (!valid_path_id(zip_code) || (house_number && !valid_path_id(house_number)) ||
        (page && (page->offset < 0 || page->limit < 0)))
        return ERR_PARAM;

    char *zip = curl_easy_escape(curl, zip_code, 0);
    char *house = house_number ? curl_easy_escape(curl, house_number, 0) : NULL;
    char pagination[64] = "";
    int result = ERR_CURL;
    if (zip && (!house_number || house)) {
        if (page)
            snprintf(pagination, sizeof(pagination), "%d/%d/", page->offset, page->limit);
        char *path = curl_maprintf("%s%s/%s/%s%s%s", STREETS_HOST, house ? "service" : "zipcode",
                                   zip, house ? house : "", house ? "/" : "", pagination);
        if (path) {
            result = request_with_api_key(REQ_GET, path, NULL, "?", NULL);
            curl_free(path);
        }
    }
    curl_free(house);
    curl_free(zip);
    return result;
}

/* AVOIDANCE ZONES */
static int avoidance_zone_request(enum ReqType method, const char *id, json_object *body)
{
    bool assigned_id = method == REQ_POST && !id;
    if (assigned_id && (!*m_key || !json_object_is_type(body, json_type_object)))
        return ERR_PARAM;
    if (!id && (method == REQ_PUT || method == REQ_DELETE))
        return ERR_PARAM;
    char *url = url_with_api_key("https://www.route4me.com/api.v4/avoidance.php", NULL, "?");
    int result = ERR_CURL;
    if (url && append_query_filter(&url, "territory_id", id)) {
        /* Preserve the existing methods' request headers and container replies. */
        result = request_json_url_with_headers(method, url, json_payload(body),
                                               assigned_id ? STRICT_2XX_JSON : LEGACY_CONTAINER_JSON,
                                               assigned_id, false);
    }
    curl_free(url);
    return result;
}

int add_avoidance_zone(const char *id, json_object *body)
{
    return avoidance_zone_request(REQ_POST, id, body);
}

int get_avoidance_zone(const char *id)
{
    json_object* props = json_object_new_object();
    json_object_object_add(props, "api_key", json_object_new_string(m_key));
    json_object_object_add(props, "territory_id", json_object_new_string(id));
    return request_with_owned_query(REQ_GET, AVOIDANCE_HOST, props, NULL);
}

int get_avoidance_zones(void)
{
    return avoidance_zone_request(REQ_GET, NULL, NULL);
}

int list_avoidance_zones_v5(void)
{
    return get_json_with_api_key_2xx("https://wh.route4me.com/modules/api/v5.0/avoidance",
                                    "Avoidance zone list returned an unsuccessful HTTP status");
}

int update_avoidance_zone(const char *id, json_object *body)
{
    return avoidance_zone_request(REQ_PUT, id, body);
}

int remove_avoidance_zone(const char *id)
{
    return avoidance_zone_request(REQ_DELETE, id, NULL);
}

/* VEHICLES */
#define VEHICLE_PROFILES_URL "https://wh.route4me.com/modules/api/v5.0/vehicle-profiles"
#define VEHICLE_CAPACITY_PROFILES_URL "https://wh.route4me.com/modules/api/v5.0/vehicle-capacity-profiles"

int list_vehicle_profiles(int with_pagination, int page, int per_page)
{
    if ((with_pagination != 0 && with_pagination != 1) || page <= 0 || per_page <= 0)
        return ERR_PARAM;
    char *prefix = curl_maprintf(VEHICLE_PROFILES_URL "?with_pagination=%d&page=%d&per_page=%d",
                                 with_pagination, page, per_page);
    if (!prefix)
        return ERR_CURL;
    int result = request_with_api_key(REQ_GET, prefix, NULL, "&", NULL);
    curl_free(prefix);
    return result;
}

int create_vehicle_profile(const char *json_body)
{
    if (str_empty(json_body))
        return ERR_PARAM;
    return request_with_api_key(REQ_POST, VEHICLE_PROFILES_URL, NULL, "?", json_body);
}

int get_vehicle_profile(const char *id)
{
    if (!valid_path_id(id))
        return ERR_PARAM;
    return request_with_api_key(REQ_GET, VEHICLE_PROFILES_URL "/", id, "?", NULL);
}

int update_vehicle_profile(const char *id, const char *json_body)
{
    if (!valid_path_id(id) || str_empty(json_body))
        return ERR_PARAM;
    return request_with_api_key(REQ_PATCH, VEHICLE_PROFILES_URL "/", id, "?", json_body);
}

int delete_vehicle_profile(const char *id)
{
    if (!valid_path_id(id))
        return ERR_PARAM;
    return request_with_api_key(REQ_DELETE, VEHICLE_PROFILES_URL "/", id, "?", NULL);
}

#define VEHICLES_V5_URL "https://wh.route4me.com/modules/api/v5.0/vehicles"
#define LEGACY_VEHICLES_URL "https://wh.route4me.com/modules/api/vehicles"

static int post_vehicle_json(const char *endpoint, const char *body)
{
    if (str_empty(body))
        return ERR_PARAM;
    return request_with_api_key(REQ_POST, endpoint, NULL, "?", body);
}

int create_legacy_vehicle(const char *json_body)
{
    return post_vehicle_json(LEGACY_VEHICLES_URL, json_body);
}

int create_vehicle_v4(const char *json_body)
{
    return post_vehicle_json("https://api.route4me.com/api.v4/vehicle.php", json_body);
}

static int legacy_vehicle_item(enum ReqType method, const char *vehicle_id, const char *body)
{
    if (!valid_path_id(vehicle_id) || (method == REQ_PUT && str_empty(body)))
        return ERR_PARAM;
    return request_with_api_key(method, LEGACY_VEHICLES_URL "/", vehicle_id, "?", body);
}

int get_legacy_vehicle(const char *vehicle_id)
{
    return legacy_vehicle_item(REQ_GET, vehicle_id, NULL);
}

int update_legacy_vehicle(const char *vehicle_id, const char *json_body)
{
    return legacy_vehicle_item(REQ_PUT, vehicle_id, json_body);
}

int delete_legacy_vehicle(const char *vehicle_id)
{
    return legacy_vehicle_item(REQ_DELETE, vehicle_id, NULL);
}

int create_vehicle_v5(const char *json_body)
{
    return post_vehicle_json(VEHICLES_V5_URL, json_body);
}

int sync_pending_vehicle_v5(const char *json_body)
{
    return post_vehicle_json(VEHICLES_V5_URL "/sync/pending", json_body);
}

int get_vehicle_v5(const char *vehicle_id)
{
    if (!valid_path_id(vehicle_id))
        return ERR_PARAM;
    return request_with_api_key(REQ_GET, VEHICLES_V5_URL "/", vehicle_id, "?", NULL);
}

int update_vehicle_v5(const char *vehicle_id, const char *json_body)
{
    if (!valid_path_id(vehicle_id) || str_empty(json_body))
        return ERR_PARAM;
    return request_with_api_key(REQ_PATCH, VEHICLES_V5_URL "/", vehicle_id, "?", json_body);
}

int delete_vehicle_v5(const char *vehicle_id)
{
    if (!valid_path_id(vehicle_id))
        return ERR_PARAM;
    return request_with_api_key(REQ_DELETE, VEHICLES_V5_URL "/", vehicle_id, "?", NULL);
}

int search_vehicles_v5(const char *json_body)
{
    return post_vehicle_json(VEHICLES_V5_URL "/search", json_body);
}

int bulk_update_vehicles_v5(const char *json_body)
{
    if (str_empty(json_body))
        return ERR_PARAM;
    return request_with_api_key_format(REQ_POST, VEHICLES_V5_URL "/bulk/update", NULL, "?",
                                       json_body, BULK_VEHICLE_ACTION_JSON);
}

int execute_vehicle_order_v5(const char *json_body)
{
    return post_vehicle_json(VEHICLES_V5_URL "/execute", json_body);
}

static bool vehicle_uuid(const char *id, size_t length)
{
    return length == 32 && strspn(id, "0123456789abcdefABCDEF") == 32;
}

int execute_vehicle_order_at_v5(enum VehicleOrderAuthentication auth, const char *vehicle_id,
                                double latitude, double longitude)
{
    if ((auth != VEHICLE_ORDER_QUERY_KEY && auth != VEHICLE_ORDER_BEARER) || !*m_key ||
        !vehicle_id || !vehicle_uuid(vehicle_id, strlen(vehicle_id)) || !(latitude >= -90 && latitude <= 90) ||
        !(longitude >= -180 && longitude <= 180))
        return ERR_PARAM;

    const char endpoint[] = VEHICLES_V5_URL "/execute";
    char *url = auth == VEHICLE_ORDER_QUERY_KEY ?
        url_with_api_key(endpoint, NULL, "?") : curl_maprintf("%s", endpoint);
    /* json-c renders decimal coordinates independently of LC_NUMERIC. */
    json_object *lat = json_object_new_double(latitude), *lng = json_object_new_double(longitude);
    int result = ERR_CURL;
    if (url && lat && lng) {
        const char *lat_text = json_object_get_string(lat), *lng_text = json_object_get_string(lng);
        if (lat_text && lng_text && append_query_filter(&url, "lat", lat_text) &&
            append_query_filter(&url, "lng", lng_text) && append_query_filter(&url, "id", vehicle_id))
            result = auth == VEHICLE_ORDER_QUERY_KEY ?
                request_json_url(REQ_GET, url, NULL, VEHICLE_ORDER_RESPONSE, true) :
                bearer_request_format(REQ_GET, url, NULL, true, VEHICLE_ORDER_RESPONSE);
    }
    json_object_put(lat);
    json_object_put(lng);
    curl_free(url);
    return result;
}

int assign_vehicle_to_member_v5(const char *json_body)
{
    return post_vehicle_json(VEHICLES_V5_URL "/assign", json_body);
}

int assign_vehicle_to_route_v4(const char *route_id, const char *vehicle_id)
{
    if (!*m_key || str_empty(route_id) || str_empty(vehicle_id))
        return ERR_PARAM;
    json_object *envelope = json_object_new_object();
    if (!envelope)
        return ERR_CURL;
    int result = ERR_CURL;
    json_object *parameters = json_object_new_object();
    if (add_json_member(envelope, "parameters", parameters) &&
        add_json_member(parameters, "vehicle_id", json_object_new_string(vehicle_id))) {
        const char *body = json_object_to_json_string_ext(envelope, JSON_C_TO_STRING_PLAIN);
        if (body) {
            result = request_with_api_key_format(REQ_PUT, V4_ROUTE_BY_ID_URL, route_id, "&", body, STRICT_2XX_JSON);
            result = route_object_result(result);
        }
    }
    json_object_put(envelope);
    return result;
}

int get_vehicle_job_status(const char *job_id)
{
    if (!valid_path_id(job_id))
        return ERR_PARAM;
    return request_with_api_key(REQ_GET, VEHICLES_V5_URL "/job-tracker/status/", job_id, "?", NULL);
}

int get_vehicle_job_result(const char *job_id)
{
    if (!valid_path_id(job_id))
        return ERR_PARAM;
    return request_with_api_key(REQ_GET, VEHICLES_V5_URL "/job-tracker/result/", job_id, "?", NULL);
}

static int vehicle_job_bearer(const char *prefix, const char *job_id, long *http_status)
{
    if (http_status)
        *http_status = 0;
    if (!valid_path_id(job_id))
        return ERR_PARAM;
    char *id = curl_easy_escape(curl, job_id, 0);
    char *url = id ? curl_maprintf("%s%s", prefix, id) : NULL;
    curl_free(id);
    if (!url)
        return ERR_CURL;
    int result = bearer_request_format(REQ_GET, url, NULL, true, V5_STATUS_RESPONSE);
    curl_free(url);
    if (http_status && (result == 0 || result == ERR_CURL_RESP || result == ERR_JSON))
        curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, http_status);
    json_object *reply = getJSONResponse();
    if (result || !reply || valid_v5_status_response(reply))
        return result;
    json_object_put(reply);
    current_response.m_json_resp = NULL;
    const char message[] = "Expected a vehicle job status response object or null";
    setCurrentResponse(ERR_JSON, message, sizeof(message) - 1);
    return ERR_JSON;
}

int get_vehicle_job_status_bearer_v5(const char *job_id, long *http_status)
{
    return vehicle_job_bearer(VEHICLES_V5_URL "/job-tracker/status/", job_id, http_status);
}

int get_vehicle_job_result_bearer_v5(const char *job_id, long *http_status)
{
    return vehicle_job_bearer(VEHICLES_V5_URL "/job-tracker/result/", job_id, http_status);
}

static bool append_indexed_query_value(struct byte_buffer *url, const char *name, size_t index,
                                       const char *value, int length)
{
    char *escaped = curl_easy_escape(curl, value, length);
    if (!escaped)
        return false;
    char suffix[sizeof("%5B%5D=") + sizeof(index) * CHAR_BIT];
    snprintf(suffix, sizeof(suffix), "%%5B%zu%%5D=", index);
    bool added = append_text(url, index ? "&" : "?") && append_text(url, name) &&
                 append_text(url, suffix) && append_text(url, escaped);
    curl_free(escaped);
    return added;
}

static int request_vehicle_ids(enum ReqType method, const char *endpoint, const char *query_name,
                               const json_object *vehicle_ids, bool allow_unfiltered)
{
    enum response_format format = method == REQ_POST ? BULK_VEHICLE_ACTION_JSON : STRICT_JSON;
    if (!vehicle_ids && allow_unfiltered)
        return request_with_api_key_format(method, endpoint, NULL, "?", NULL, format);
    if (!json_object_is_type(vehicle_ids, json_type_array))
        return ERR_PARAM;
    size_t count = json_object_array_length(vehicle_ids);
    if (!count)
        return ERR_PARAM;
    struct byte_buffer url = {0};
    if (!append_text(&url, endpoint))
        return ERR_CURL;
    int result = ERR_CURL;
    for (size_t i = 0; i < count; ++i) {
        json_object *id = json_object_array_get_idx(vehicle_ids, i);
        int length = json_object_get_string_len(id);
        if (length <= 0) {
            result = ERR_PARAM;
            goto done;
        }
        if (!append_indexed_query_value(&url, query_name, i, json_object_get_string(id), length))
            goto done;
    }
    result = request_with_api_key_format(method, url.memory, NULL, "&", NULL, format);
done:
    free(url.memory);
    return result;
}

int get_vehicle_locations_v5(const json_object *vehicle_ids)
{
    return request_vehicle_ids(REQ_GET, VEHICLES_V5_URL "/location", "ids", vehicle_ids, false);
}

int get_vehicle_gps_history_v5(const char *vehicle_id)
{
    if (str_empty(vehicle_id))
        return ERR_PARAM;
    char *url = url_with_api_key("https://wh.route4me.com/modules/api/v5.0/gps", NULL, "?");
    if (!url)
        return ERR_CURL;
    int result = ERR_CURL;
    if (append_query_filter(&url, "format", "json") && append_query_filter(&url, "vehicle_id", vehicle_id))
        result = request_json_url(REQ_GET, url, NULL, STRICT_2XX_JSON, false);
    curl_free(url);
    return result;
}

int get_vehicle_track_v5(const char *vehicle_id, const char *start, const char *end)
{
    if (!valid_path_id(vehicle_id))
        return ERR_PARAM;
    char *url = url_with_api_key(VEHICLES_V5_URL "/", vehicle_id, "/track?");
    if (!url)
        return ERR_CURL;
    int result = ERR_CURL;
    if (append_query_filter(&url, "start", start) && append_query_filter(&url, "end", end))
        result = transfer_request(REQ_GET, url, NULL, NULL, NULL, STRICT_JSON);
    curl_free(url);
    return result;
}

int get_vehicle_profile_by_license_plate_v5(const char *license_plate)
{
    if (str_empty(license_plate))
        return ERR_PARAM;
    return request_with_api_key(REQ_GET, VEHICLES_V5_URL "/license?vehicle_license_plate=",
                                license_plate, "&", NULL);
}

int bulk_activate_vehicles_v5(const json_object *vehicle_ids)
{
    return request_vehicle_ids(REQ_POST, VEHICLES_V5_URL "/bulk/activate", "vehicle_ids", vehicle_ids, true);
}

static bool valid_bulk_vehicle_ids(const json_object *ids, bool require_uuid)
{
    if (!json_object_is_type(ids, json_type_array) || !json_object_array_length(ids))
        return false;
    size_t count = json_object_array_length(ids);
    for (size_t i = 0; i < count; ++i) {
        json_object *id = json_object_array_get_idx(ids, i);
        if (!json_object_is_type(id, json_type_string))
            return false;
        int length = json_object_get_string_len(id);
        const char *text = json_object_get_string(id);
        if (!length || memchr(text, '\0', (size_t)length))
            return false;
        if (require_uuid && !vehicle_uuid(text, (size_t)length))
            return false;
    }
    return true;
}

static int bulk_vehicle_query(const char *endpoint, const json_object *vehicle_ids, enum response_format format)
{
    if (!valid_bulk_vehicle_ids(vehicle_ids, false))
        return ERR_PARAM;
    struct byte_buffer url = {0};
    int result = ERR_CURL;
    if (!append_text(&url, endpoint))
        return result;
    size_t count = json_object_array_length(vehicle_ids);
    for (size_t i = 0; i < count; ++i) {
        json_object *id = json_object_array_get_idx(vehicle_ids, i);
        char *escaped = curl_easy_escape(curl, json_object_get_string(id), json_object_get_string_len(id));
        bool added = escaped && append_text(&url, i ? "&vehicle_ids%5B%5D=" : "?vehicle_ids%5B%5D=") &&
                     append_text(&url, escaped);
        curl_free(escaped);
        if (!added)
            goto done;
    }
    result = bearer_request_format(REQ_POST, url.memory, "{}", true, format);
done:
    free(url.memory);
    return result;
}

static int bulk_vehicle_json(const char *endpoint, json_object *vehicle_ids, enum response_format format)
{
    if (!valid_bulk_vehicle_ids(vehicle_ids, true))
        return ERR_PARAM;
    json_object *body = json_object_new_object();
    if (!body)
        return ERR_CURL;
    int result = ERR_CURL;
    if (add_json_member(body, "vehicle_ids", json_object_get(vehicle_ids))) {
        const char *payload = json_object_to_json_string_ext(body, JSON_C_TO_STRING_PLAIN);
        if (payload) {
            char *url = url_with_api_key(endpoint, NULL, "?");
            result = request_json_url(REQ_POST, url, payload, format, true);
            curl_free(url);
        }
    }
    json_object_put(body);
    return result;
}

int activate_vehicles_query_v5(const json_object *vehicle_ids)
{
    return bulk_vehicle_query(VEHICLES_V5_URL "/bulk/activate", vehicle_ids, ACTIVATION_JSON);
}

int activate_vehicles_json_v5(json_object *vehicle_ids)
{
    return bulk_vehicle_json(VEHICLES_V5_URL "/bulk/activate", vehicle_ids, ACTIVATION_JSON);
}

int deactivate_vehicles_query_v5(const json_object *vehicle_ids)
{
    return bulk_vehicle_query(VEHICLES_V5_URL "/bulk/deactivate", vehicle_ids, BULK_VEHICLE_ACTION_JSON);
}

int deactivate_vehicles_json_v5(json_object *vehicle_ids)
{
    return bulk_vehicle_json(VEHICLES_V5_URL "/bulk/deactivate", vehicle_ids, BULK_VEHICLE_ACTION_JSON);
}

int delete_vehicles_query_v5(const json_object *vehicle_ids)
{
    return bulk_vehicle_query(VEHICLES_V5_URL "/bulk/delete", vehicle_ids, BULK_VEHICLE_ACTION_JSON);
}

int delete_vehicles_json_v5(json_object *vehicle_ids)
{
    return bulk_vehicle_json(VEHICLES_V5_URL "/bulk/delete", vehicle_ids, BULK_VEHICLE_ACTION_JSON);
}

int restore_vehicles_query_v5(const json_object *vehicle_ids)
{
    return bulk_vehicle_query(VEHICLES_V5_URL "/bulk/restore", vehicle_ids, BULK_VEHICLE_ACTION_JSON);
}

int restore_vehicles_json_v5(json_object *vehicle_ids)
{
    return bulk_vehicle_json(VEHICLES_V5_URL "/bulk/restore", vehicle_ids, BULK_VEHICLE_ACTION_JSON);
}

int bulk_deactivate_vehicles_v5(const json_object *vehicle_ids)
{
    return request_vehicle_ids(REQ_POST, VEHICLES_V5_URL "/bulk/deactivate", "vehicle_ids", vehicle_ids, true);
}

int bulk_delete_vehicles_v5(const json_object *vehicle_ids)
{
    return request_vehicle_ids(REQ_POST, VEHICLES_V5_URL "/bulk/delete", "vehicle_ids", vehicle_ids, false);
}

int bulk_restore_vehicles_v5(const json_object *vehicle_ids)
{
    return request_vehicle_ids(REQ_POST, VEHICLES_V5_URL "/bulk/restore", "vehicle_ids", vehicle_ids, true);
}

int get_vehicles_by_state(const char *state)
{
    if (str_empty(state))
        return ERR_PARAM;
    return request_with_api_key(REQ_GET, VEHICLES_V5_URL "?show=", state, "&", NULL);
}

static bool append_order_pair(struct byte_buffer *url, size_t index, char separator,
                              const char *field_name, const char *direction)
{
    char *field = curl_easy_escape(curl, field_name, 0);
    if (!field)
        return false;
    char prefix[sizeof("&order_by%5B%5D%5B") + sizeof(index) * CHAR_BIT];
    snprintf(prefix, sizeof(prefix), "%corder_by%%5B%zu%%5D%%5B", separator, index);
    bool ok = append_text(url, prefix) && append_text(url, "0%5D=") && append_text(url, field);
    prefix[0] = '&';
    ok = ok && append_text(url, prefix) && append_text(url, "1%5D=") && append_text(url, direction);
    curl_free(field);
    return ok;
}

struct query_filter {
    const char *name;
    const char *value;
};

static int get_vehicle_page(const char *endpoint, int page_number, int per_page_number,
                            const struct query_filter *filters, size_t filter_count,
                            const struct VehicleSort *sorts, size_t sort_count)
{
    if (page_number < 0 || per_page_number < 0 || (sort_count && !sorts))
        return ERR_PARAM;

    char page[sizeof(int) * CHAR_BIT + 1], per_page[sizeof(int) * CHAR_BIT + 1];
    snprintf(page, sizeof(page), "%d", page_number);
    snprintf(per_page, sizeof(per_page), "%d", per_page_number);
    char *url = url_with_api_key(endpoint, NULL, "?");
    if (!url)
        return ERR_CURL;
    struct byte_buffer sorted_url = {0};
    int result = ERR_CURL;
    if (!append_query_filter(&url, "page", page_number ? page : NULL) ||
        !append_query_filter(&url, "per_page", per_page_number ? per_page : NULL))
        goto done;
    for (size_t i = 0; i < filter_count; ++i) {
        if (!append_query_filter(&url, filters[i].name, filters[i].value))
            goto done;
    }
    for (size_t i = 0; i < sort_count; ++i) {
        const struct VehicleSort *sort = &sorts[i];
        if (str_empty(sort->field) || !sort->direction ||
            (strcmp(sort->direction, "asc") && strcmp(sort->direction, "desc"))) {
            result = ERR_PARAM;
            goto done;
        }
        if (i == 0) {
            if (!append_text(&sorted_url, url))
                goto done;
            curl_free(url);
            url = NULL;
        }
        if (!append_order_pair(&sorted_url, i, '&', sort->field, sort->direction))
            goto done;
    }
    result = transfer_request(REQ_GET, sorted_url.memory ? sorted_url.memory : url, NULL, NULL, NULL, STRICT_JSON);
done:
    free(sorted_url.memory);
    curl_free(url);
    return result;
}

int get_paginated_vehicles(const struct VehiclePageQuery *query)
{
    if (!query)
        return request_with_api_key(REQ_GET, VEHICLES_V5_URL "/paginate", NULL, "?", NULL);
    const struct query_filter filters[] = {{"show", query->show}, {"search_query", query->search_query}};
    return get_vehicle_page(VEHICLES_V5_URL "/paginate", query->page, query->per_page,
                            filters, sizeof(filters) / sizeof(filters[0]), query->sort, query->sort_count);
}

int list_vehicle_profiles_v5(const struct VehicleProfileQuery *query)
{
    if (!query)
        return request_with_api_key(REQ_GET, VEHICLE_PROFILES_URL, NULL, "?", NULL);
    const char *pagination = NULL;
    if (query->with_pagination) {
        if (*query->with_pagination != 0 && *query->with_pagination != 1)
            return ERR_PARAM;
        pagination = *query->with_pagination ? "1" : "0";
    }
    char id[sizeof(int64_t) * CHAR_BIT + 1];
    if (query->id)
        snprintf(id, sizeof(id), "%" PRId64, *query->id);
    const struct query_filter filters[] = {{"with_pagination", pagination}, {"id", query->id ? id : NULL}};
    return get_vehicle_page(VEHICLE_PROFILES_URL, query->page, query->per_page,
                            filters, sizeof(filters) / sizeof(filters[0]), NULL, 0);
}

int list_vehicle_capacity_profiles_v5(const struct VehicleCapacityProfileQuery *query)
{
    if (!query)
        return request_with_api_key(REQ_GET, VEHICLE_CAPACITY_PROFILES_URL, NULL, "?", NULL);
    if (query->id < 0)
        return ERR_PARAM;
    char id[sizeof(int64_t) * CHAR_BIT + 1];
    if (query->id)
        snprintf(id, sizeof(id), "%" PRId64, query->id);
    const char *merge = NULL;
    if (query->merge_pages) {
        if (*query->merge_pages != 0 && *query->merge_pages != 1)
            return ERR_PARAM;
        merge = *query->merge_pages ? "true" : "false";
    }
    const struct query_filter filters[] = {{"merge_pages", merge}, {"filters", query->filters_json},
                                           {"id", query->id ? id : NULL}};
    return get_vehicle_page(VEHICLE_CAPACITY_PROFILES_URL, query->page, query->per_page,
                            filters, sizeof(filters) / sizeof(filters[0]), query->sort, query->sort_count);
}

int update_vehicle_capacity_profile_v5(const char *id, const char *json_body)
{
    if (!valid_path_id(id) || str_empty(json_body))
        return ERR_PARAM;
    return request_with_api_key(REQ_PATCH, VEHICLE_CAPACITY_PROFILES_URL "/", id, "?", json_body);
}

static int capacity_profile_request(enum ReqType method, const char *url, const char *body, bool bearer, bool list)
{
    if (!*m_key)
        return ERR_PARAM;
    if (method == REQ_POST) {
        int result = validate_object_body(body, NULL);
        if (result)
            return result;
    }
    int result = bearer ? bearer_request_format(method, url, body, true, V5_STATUS_RESPONSE) :
                          request_json_url_with_headers(method, url, body, V5_STATUS_RESPONSE, true, true);
    if (result)
        return result;
    json_object *data = NULL;
    if (json_object_is_type(getJSONResponse(), json_type_object) &&
        json_object_object_get_ex(getJSONResponse(), "data", &data) &&
        (list ? json_array_contains_only(data, json_type_object) : json_object_is_type(data, json_type_object)))
        return 0;
    json_object_put(current_response.m_json_resp);
    current_response.m_json_resp = NULL;
    const char message[] = "Expected a vehicle capacity profile data envelope";
    setCurrentResponse(ERR_JSON, message, sizeof(message) - 1);
    return ERR_JSON;
}

static int query_key_capacity_profile(enum ReqType method, const char *id, const char *body)
{
    if (!*m_key || (method != REQ_POST && !valid_path_id(id)))
        return ERR_PARAM;
    const char *endpoint = id ? VEHICLE_CAPACITY_PROFILES_URL "/" : VEHICLE_CAPACITY_PROFILES_URL;
    char *url = url_with_api_key(endpoint, id, "?");
    if (!url)
        return ERR_CURL;
    int result = capacity_profile_request(method, url, body, false, false);
    curl_free(url);
    return result;
}

int create_vehicle_capacity_profile_v5(const char *json_body)
{
    return query_key_capacity_profile(REQ_POST, NULL, json_body);
}

int get_vehicle_capacity_profile_v5(const char *id)
{
    return query_key_capacity_profile(REQ_GET, id, NULL);
}

int delete_vehicle_capacity_profile_v5(const char *id)
{
    return query_key_capacity_profile(REQ_DELETE, id, NULL);
}

int create_vehicle_capacity_profile_bearer_v5(const char *json_body)
{
    return capacity_profile_request(REQ_POST, VEHICLE_CAPACITY_PROFILES_URL "?", json_body, true, false);
}

static int bearer_capacity_profile_item(enum ReqType method, int64_t id)
{
    if (!id)
        return ERR_PARAM;
    char url[sizeof(VEHICLE_CAPACITY_PROFILES_URL "/?&merge_page=0") + sizeof(id) * CHAR_BIT + 1];
    snprintf(url, sizeof(url), VEHICLE_CAPACITY_PROFILES_URL "/%" PRId64 "?%s", id,
             method == REQ_GET ? "&merge_page=0" : "");
    return capacity_profile_request(method, url, method == REQ_DELETE ? "{}" : NULL, true, false);
}

int get_vehicle_capacity_profile_bearer_v5(int64_t id)
{
    return bearer_capacity_profile_item(REQ_GET, id);
}

int delete_vehicle_capacity_profile_bearer_v5(int64_t id)
{
    return bearer_capacity_profile_item(REQ_DELETE, id);
}

int list_vehicle_capacity_profiles_bearer_v5(const struct VehicleCapacityProfileBearerQuery *query)
{
    int merge = query ? query->merge_page : 0;
    if (!*m_key || (merge != 0 && merge != 1))
        return ERR_PARAM;
    struct byte_buffer url = {0};
    int result = ERR_CURL;
    if (append_text(&url, VEHICLE_CAPACITY_PROFILES_URL "?") &&
        append_query_integer(&url, "merge_page", merge) &&
        (!query || !query->page || append_query_integer(&url, "page", *query->page)) &&
        (!query || !query->per_page || append_query_integer(&url, "perPage", *query->per_page)) &&
        (!query || !query->id || append_query_integer(&url, "id", *query->id)))
        result = capacity_profile_request(REQ_GET, url.memory, NULL, true, true);
    free(url.memory);
    return result;
}

int get_vehicles(const struct Limit* pLimit)
{
    json_object* props = json_object_new_object();  
    json_object_object_add(props, "api_key", json_object_new_string(m_key));
    if (pLimit)
    {
       json_object_object_add(props, "offset", json_object_new_int(pLimit->offset));
       json_object_object_add(props, "limit", json_object_new_int(pLimit->limit));
    }
    return request_with_owned_query(REQ_GET, VEHICLES_SERVICE, props, NULL);
}

static int get_with_filters(const char *endpoint, const struct query_filter *filters,
                      size_t count, bool accept_json)
{
    char *key = curl_easy_escape(curl, m_key, 0);
    if (!key)
        return ERR_CURL;
    char *url = curl_maprintf("%s?api_key=%s", endpoint, key);
    curl_free(key);
    if (!url)
        return ERR_CURL;
    struct curl_slist *headers = NULL;
    struct byte_buffer filtered = {0};
    bool first_filter = true;
    int result = ERR_CURL;
    for (size_t i = 0; i < count; ++i) {
        if (!filters[i].value)
            continue;
        char *value = curl_easy_escape(curl, filters[i].value, 0);
        if (!value)
            goto done;
        bool added;
        if (first_filter) {
            char *extended = curl_maprintf("%s&%s=%s", url, filters[i].name, value);
            curl_free(url);
            url = extended;
            added = url != NULL;
            first_filter = false;
        } else {
            if (url) {
                added = append_text(&filtered, url);
                curl_free(url);
                url = NULL;
                if (!added) {
                    curl_free(value);
                    goto done;
                }
            }
            added = append_text(&filtered, "&") && append_text(&filtered, filters[i].name) &&
                    append_text(&filtered, "=") && append_text(&filtered, value);
        }
        curl_free(value);
        if (!added)
            goto done;
    }
    if (accept_json) {
        headers = curl_slist_append(NULL, "Accept: application/json");
        if (!headers)
            goto done;
    }
    result = transfer_request(REQ_GET, filtered.memory ? filtered.memory : url, NULL, NULL, headers, STRICT_JSON);
    if (headers)
        curl_easy_setopt(curl, CURLOPT_HTTPHEADER, (struct curl_slist *)NULL);
done:
    curl_slist_free_all(headers);
    free(filtered.memory);
    curl_free(url);
    return result;
}

int get_telematics_vendors(const struct VendorQuery *query)
{
    const char *endpoint = "https://telematics.route4me.com/api/vendors.php";
    if (!query)
        return get_with_filters(endpoint, NULL, 0, false);
    if (query->page < 0 || query->per_page < 0 ||
        (query->is_integrated && *query->is_integrated != 0 && *query->is_integrated != 1))
        return ERR_PARAM;

    char page[sizeof(int) * CHAR_BIT + 1], per_page[sizeof(int) * CHAR_BIT + 1];
    if (query->page)
        snprintf(page, sizeof(page), "%d", query->page);
    if (query->per_page)
        snprintf(per_page, sizeof(per_page), "%d", query->per_page);
    const struct query_filter filters[] = {
        {"vendor_id", query->vendor_id}, {"s", query->search}, {"feature", query->feature},
        {"size", query->size}, {"country", query->country}, {"vendors", query->vendor_ids},
        {"is_integrated", query->is_integrated ? (*query->is_integrated ? "1" : "0") : NULL},
        {"page", query->page ? page : NULL}, {"per_page", query->per_page ? per_page : NULL}
    };
    return get_with_filters(endpoint, filters, sizeof(filters) / sizeof(filters[0]), false);
}

int get_oa_vendors(void)
{
    return get_with_filters("https://oa.route4me.com/api/v1/vendors", NULL, 0, true);
}

#define OA_DIRECTORY_URL "https://oa.route4me.com/api/v1/user/"

enum oa_account_action { OA_REGISTER_PARTICIPANT, OA_LOGIN_USER, OA_LOGOUT_USER };

static int oa_account_error(int code)
{
    cleanCurrentResponse();
    const char message[] = "OA account request failed";
    setCurrentResponse(code, message, sizeof(message) - 1);
    return code;
}

static int oa_account_result(int result, enum oa_account_action action)
{
    if (result)
        return oa_account_error(result);
    json_object *reply = getJSONResponse(), *field = NULL;
    if (!json_object_is_type(reply, json_type_object))
        return oa_account_error(ERR_JSON);
    if (json_object_object_get_ex(reply, "error", &field) && is_nonblank_json_string(field))
        return oa_account_error(ERR_CURL_RESP);
    if (action == OA_REGISTER_PARTICIPANT && json_object_object_get_ex(reply, "data", &field) &&
        json_object_is_type(field, json_type_object))
        return 0;
    if (action == OA_LOGIN_USER && has_nonblank_string(reply, "token") &&
        json_object_object_get_ex(reply, "user", &field) && json_object_is_type(field, json_type_object))
        return 0;
    if (action == OA_LOGOUT_USER && json_object_object_get_ex(reply, "status", &field) &&
        json_object_is_type(field, json_type_string) && !strcmp(json_object_get_string(field), "logout"))
        return 0;
    return oa_account_error(ERR_JSON);
}

int register_oa_participant(const char *json_body)
{
    if (!*m_key)
        return oa_account_error(ERR_PARAM);
    int result = validate_object_body(json_body, NULL);
    if (result)
        return oa_account_error(result);
    char *url = url_with_api_key(OA_DIRECTORY_URL "participants/register", NULL, "?");
    result = request_json_url(REQ_POST, url, json_body, PRIVATE_JSON, true);
    curl_free(url);
    return oa_account_result(result, OA_REGISTER_PARTICIPANT);
}

int login_oa_user(const char *email, const char *password)
{
    if (str_empty(email) || str_empty(password))
        return oa_account_error(ERR_PARAM);
    json_object *fields = json_object_new_object();
    if (!fields || !add_json_member(fields, "email", json_object_new_string(email)) ||
        !add_json_member(fields, "password", json_object_new_string(password))) {
        json_object_put(fields);
        return oa_account_error(ERR_CURL);
    }
    CURL *previous = oa_session_http;
    oa_session_http = curl_easy_init();
    int result = ERR_CURL;
    if (oa_session_http) {
        const char *body = json_object_to_json_string_ext(fields, JSON_C_TO_STRING_PLAIN);
        if (body)
            result = request_json_url(REQ_POST, OA_DIRECTORY_URL "login", body, OA_SESSION_JSON, true);
    }
    json_object_put(fields);
    result = oa_account_result(result, OA_LOGIN_USER);
    if (result) {
        clear_oa_session();
        oa_session_http = previous;
    } else if (previous) {
        curl_easy_cleanup(previous);
    }
    return result;
}

int logout_oa_user(void)
{
    bool had_session = oa_session_http != NULL;
    if (!had_session) {
        oa_session_http = curl_easy_init();
        if (!oa_session_http)
            return oa_account_error(ERR_CURL);
    }
    int result = request_json_url(REQ_GET, OA_DIRECTORY_URL "logout", NULL, OA_SESSION_JSON, true);
    result = oa_account_result(result, OA_LOGOUT_USER);
    if (!result || !had_session)
        clear_oa_session();
    return result;
}

#define OA_API_KEYS_URL "https://oa.route4me.com/api/v1/api_keys"

static int oa_api_key_request(enum OaApiKeyAuth auth, const char *token, const int64_t *offset,
                              const int64_t *limit, const char *body)
{
    if ((auth == OA_API_KEY_QUERY && (!*m_key || token)) ||
        (auth == OA_API_KEY_SESSION_TOKEN && (str_empty(token) || strpbrk(token, "\r\n"))) ||
        (auth != OA_API_KEY_QUERY && auth != OA_API_KEY_SESSION_TOKEN))
        return oa_account_error(ERR_PARAM);
    char *url = auth == OA_API_KEY_QUERY ? url_with_api_key(OA_API_KEYS_URL, NULL, "?") : curl_maprintf("%s", OA_API_KEYS_URL);
    char *header = token ? curl_maprintf("x-auth-token: %s", token) : NULL;
    int result = ERR_CURL;
    if (!url || (token && !header))
        goto done;
    char offset_text[sizeof("-9223372036854775808")], limit_text[sizeof("-9223372036854775808")];
    if (offset)
        snprintf(offset_text, sizeof(offset_text), "%" PRId64, *offset);
    if (limit)
        snprintf(limit_text, sizeof(limit_text), "%" PRId64, *limit);
    if (!append_query_filter(&url, "offset", offset ? offset_text : NULL) ||
        !append_query_filter(&url, "limit", limit ? limit_text : NULL))
        goto done;
    result = request_json_url_with_extra_header(body ? REQ_POST : REQ_GET, url, body, PRIVATE_JSON,
                                                body != NULL, true, header);
done:
    curl_free(header);
    curl_free(url);
    if (result)
        return oa_account_error(result);
    json_object *reply = getJSONResponse(), *data = NULL;
    if (json_object_is_type(reply, json_type_object) && json_object_object_get_ex(reply, "data", &data) &&
        (body ? json_object_is_type(data, json_type_object) : json_array_contains_only(data, json_type_object)))
        return 0;
    if (json_object_is_type(reply, json_type_object) && json_object_object_get_ex(reply, "error", &data) &&
        is_nonblank_json_string(data))
        return oa_account_error(ERR_CURL_RESP);
    return oa_account_error(ERR_JSON);
}

int list_oa_api_keys(enum OaApiKeyAuth auth, const char *session_token, const int64_t *offset, const int64_t *limit)
{
    return oa_api_key_request(auth, session_token, offset, limit, NULL);
}

int create_oa_api_key(enum OaApiKeyAuth auth, const char *session_token, const char *json_body)
{
    json_object *fields = NULL, *user_id = NULL;
    int result = parse_object_body(json_body, &fields);
    if (result)
        return oa_account_error(result);
    bool valid = !json_object_object_get_ex(fields, "user_id", &user_id) || json_object_is_type(user_id, json_type_string);
    json_object_put(fields);
    if (!valid)
        return oa_account_error(ERR_PARAM);
    return oa_api_key_request(auth, session_token, NULL, NULL, json_body);
}

static int oa_directory_request(enum ReqType method, enum OaDirectoryGroup group, const char *suffix,
                                const char *id, const uint32_t *limit, const char *body)
{
    static const char *const groups[] = {"admins", "affiliates", "participants", "vendors"};
    if (!*m_key || (unsigned)group >= sizeof(groups) / sizeof(groups[0]))
        return ERR_PARAM;
    char endpoint[sizeof(OA_DIRECTORY_URL "participants/non-active")];
    snprintf(endpoint, sizeof(endpoint), OA_DIRECTORY_URL "%s%s", groups[group], suffix);
    char *url = url_with_api_key(endpoint, id, "?");
    if (!url)
        return ERR_CURL;
    if (limit) {
        char value[sizeof("4294967295")];
        snprintf(value, sizeof(value), "%" PRIu32, *limit);
        if (!append_query_filter(&url, "limit", value)) {
            curl_free(url);
            return ERR_CURL;
        }
    }
    int result = request_json_url(method, url, body, STRICT_2XX_JSON, true);
    curl_free(url);
    if (result)
        return result;
    json_object *data = NULL;
    bool list = method == REQ_GET && !id;
    if (json_object_is_type(current_response.m_json_resp, json_type_object) &&
        json_object_object_get_ex(current_response.m_json_resp, "data", &data) &&
        (list ? json_array_contains_only(data, json_type_object) : json_object_is_type(data, json_type_object)))
        return 0;
    json_object_put(current_response.m_json_resp);
    current_response.m_json_resp = NULL;
    const char message[] = "Expected an account directory data envelope";
    setCurrentResponse(ERR_JSON, message, sizeof(message) - 1);
    return ERR_JSON;
}

int list_oa_directory_users(enum OaDirectoryGroup group, enum OaDirectoryView view, const uint32_t *limit)
{
    static const char *const views[] = {"", "/active", "/plain", "/non-active"};
    if ((unsigned)view >= sizeof(views) / sizeof(views[0]) ||
        ((group == OA_DIRECTORY_PARTICIPANTS) != (view == OA_DIRECTORY_PLAIN || view == OA_DIRECTORY_INACTIVE)) ||
        (limit && (group != OA_DIRECTORY_AFFILIATES || view != OA_DIRECTORY_ALL)))
        return ERR_PARAM;
    return oa_directory_request(REQ_GET, group, views[view], NULL, limit, NULL);
}

static bool valid_oa_user_id(const char *id)
{
    return valid_path_id(id) && id[strspn(id, " \t\r\n\v\f")];
}

enum oa_device_result { OA_DEVICE_ROWS, OA_DEVICE_TRACK, OA_DEVICE_STOP };

#define OA_MEMBERS_URL OA_DIRECTORY_URL "members/"
#define OA_DEVICES_URL OA_MEMBERS_URL "devices/"

static int oa_device_request(const char *prefix, const char *id, const char *suffix, enum oa_device_result shape)
{
    if (!*m_key || !valid_oa_user_id(id))
        return ERR_PARAM;
    char *url = url_with_api_key(prefix, id, suffix);
    int result = request_json_url(REQ_GET, url, NULL, STRICT_2XX_JSON, true);
    curl_free(url);
    if (result)
        return result;
    json_object *reply = getJSONResponse(), *data = NULL;
    if (shape == OA_DEVICE_TRACK && json_array_contains_only(reply, json_type_object))
        return 0;
    if (json_object_is_type(reply, json_type_object)) {
        if (json_object_object_get_ex(reply, "data", &data) &&
            ((shape == OA_DEVICE_ROWS && json_array_contains_only(data, json_type_object)) ||
             (shape == OA_DEVICE_STOP && json_object_is_type(data, json_type_object))))
            return 0;
        json_object *code = NULL, *error = NULL;
        if (json_object_object_get_ex(reply, "code", &code) && json_object_is_type(code, json_type_string) &&
            json_object_object_get_ex(reply, "error", &error) && json_object_is_type(error, json_type_string)) {
            cleanCurrentResponse();
            const char message[] = "Member device request returned a service error";
            setCurrentResponse(ERR_CURL_RESP, message, sizeof(message) - 1);
            return ERR_CURL_RESP;
        }
    }
    json_object_put(current_response.m_json_resp);
    current_response.m_json_resp = NULL;
    const char message[] = "Unexpected member device response shape";
    setCurrentResponse(ERR_JSON, message, sizeof(message) - 1);
    return ERR_JSON;
}

int list_oa_member_devices(const char *member_id)
{
    if (member_id)
        return oa_device_request(OA_MEMBERS_URL, member_id, "/devices?", OA_DEVICE_ROWS);
    return oa_device_request(OA_MEMBERS_URL, "devices", "?", OA_DEVICE_ROWS);
}

int get_oa_member_device(const char *device_id)
{
    return oa_device_request(OA_DEVICES_URL, device_id, "?", OA_DEVICE_ROWS);
}

int get_oa_member_device_track(const char *device_id)
{
    return oa_device_request(OA_DEVICES_URL, device_id, "/track?", OA_DEVICE_TRACK);
}

int get_oa_member_device_stop(const char *device_id, uint64_t timestamp)
{
    char suffix[sizeof("/stops/18446744073709551615?")];
    snprintf(suffix, sizeof(suffix), "/stops/%" PRIu64 "?", timestamp);
    return oa_device_request(OA_DEVICES_URL, device_id, suffix, OA_DEVICE_STOP);
}

enum oa_connection_reply { OA_CONNECTION_RECORD, OA_CONNECTION_REMOVAL, OA_CONNECTION_LIST, OA_CONNECTION_DRAW };

static int oa_connection_result(int result, enum oa_connection_reply expected)
{
    if (result == ERR_CURL_RESP && getRawResponse()) {
        json_object *error = NULL;
        if (parse_object_body(getRawResponse(), &error) == 0)
            current_response.m_json_resp = error;
    }
    if (result)
        return result;

    json_object *reply = getJSONResponse(), *data = NULL, *error = NULL;
    if ((json_object_object_get_ex(reply, "error", &error) && error) ||
        (json_object_object_get_ex(reply, "errors", &error) && error)) {
        const char message[] = "Telematics directory request returned a service error";
        setCurrentResponse(ERR_API, message, sizeof(message) - 1);
        return ERR_API;
    }
    bool valid = json_object_object_get_ex(reply, "data", &data);
    if (valid) {
        switch (expected) {
            case OA_CONNECTION_REMOVAL:
                valid = data == NULL;
                break;
            case OA_CONNECTION_RECORD:
                valid = json_object_is_type(data, json_type_object);
                break;
            case OA_CONNECTION_LIST:
                valid = json_array_contains_only(data, json_type_object);
                break;
            case OA_CONNECTION_DRAW: {
                json_object *total = NULL, *filtered = NULL, *draw = NULL;
                valid = json_array_contains_only(data, json_type_object) &&
                        json_object_object_get_ex(reply, "recordsTotal", &total) && json_object_is_type(total, json_type_int) &&
                        json_object_object_get_ex(reply, "recordsFiltered", &filtered) && json_object_is_type(filtered, json_type_int) &&
                        json_object_object_get_ex(reply, "draw", &draw) && json_object_is_type(draw, json_type_int);
                break;
            }
        }
    }
    if (valid)
        return 0;
    json_object_put(current_response.m_json_resp);
    current_response.m_json_resp = NULL;
    const char message[] = "Unexpected telematics directory response";
    setCurrentResponse(ERR_JSON, message, sizeof(message) - 1);
    return ERR_JSON;
}

static int oa_participant_connection(enum ReqType method, const char *participant_id, const char *connection_id,
                                     const char *json_body)
{
    if (!*m_key || !valid_oa_user_id(participant_id) || (method != REQ_POST && !valid_oa_user_id(connection_id)))
        return ERR_PARAM;
    if (method == REQ_POST || method == REQ_PUT) {
        int result = validate_object_body(json_body, NULL);
        if (result)
            return result;
    }
    char *participant = curl_easy_escape(curl, participant_id, 0);
    if (!participant)
        return ERR_CURL;
    char *prefix = curl_maprintf(OA_DIRECTORY_URL "participants/%s/telematics-connection%s", participant,
                                 connection_id ? "/" : "");
    curl_free(participant);
    char *url = prefix ? url_with_api_key(prefix, connection_id, "?") : NULL;
    curl_free(prefix);
    if (!url)
        return ERR_CURL;
    int result = request_json_url_with_headers(method, url, json_body, V5_STATUS_RESPONSE, method != REQ_GET, true);
    curl_free(url);
    return oa_connection_result(result, method == REQ_DELETE ? OA_CONNECTION_REMOVAL : OA_CONNECTION_RECORD);
}

int create_oa_participant_connection(const char *participant_id, const char *json_body)
{
    return oa_participant_connection(REQ_POST, participant_id, NULL, json_body);
}

int get_oa_participant_connection(const char *participant_id, const char *connection_id)
{
    return oa_participant_connection(REQ_GET, participant_id, connection_id, NULL);
}

int update_oa_participant_connection(const char *participant_id, const char *connection_id, const char *json_body)
{
    return oa_participant_connection(REQ_PUT, participant_id, connection_id, json_body);
}

int delete_oa_participant_connection(const char *participant_id, const char *connection_id)
{
    return oa_participant_connection(REQ_DELETE, participant_id, connection_id, NULL);
}

int list_oa_telematics_connections(const uint32_t *offset, const uint32_t *limit)
{
    if (!*m_key)
        return ERR_PARAM;
    char *url = url_with_api_key(OA_DIRECTORY_URL "telematics-connections", NULL, "?");
    if (!url)
        return ERR_CURL;
    char skip[sizeof("4294967295")], take[sizeof("4294967295")];
    if (offset)
        snprintf(skip, sizeof(skip), "%" PRIu32, *offset);
    if (limit)
        snprintf(take, sizeof(take), "%" PRIu32, *limit);
    int result = ERR_CURL;
    if (append_query_filter(&url, "offset", offset ? skip : NULL) && append_query_filter(&url, "limit", limit ? take : NULL))
        result = request_json_url(REQ_GET, url, NULL, V5_STATUS_RESPONSE, true);
    curl_free(url);
    return oa_connection_result(result, OA_CONNECTION_LIST);
}

int draw_oa_user_directory(enum OaDirectoryDrawResource resource, int64_t start, int64_t length, int64_t draw)
{
    if (!*m_key || (resource != OA_DRAW_PLAIN_PARTICIPANTS && resource != OA_DRAW_TELEMATICS_CONNECTIONS))
        return ERR_PARAM;
    const char *endpoint = resource == OA_DRAW_PLAIN_PARTICIPANTS ? OA_DIRECTORY_URL "participants/plain" :
                                                                   OA_DIRECTORY_URL "telematics-connections";
    char *url = url_with_api_key(endpoint, NULL, "?");
    curl_mime *form = curl_mime_init(curl);
    struct curl_slist *headers = curl_slist_append(NULL, "Accept: application/json");
    char values[3][32];
    snprintf(values[0], sizeof(values[0]), "%" PRId64, start);
    snprintf(values[1], sizeof(values[1]), "%" PRId64, length);
    snprintf(values[2], sizeof(values[2]), "%" PRId64, draw);
    int result = ERR_CURL;
    if (url && form && headers && add_mime_text_field(form, "start", values[0]) &&
        add_mime_text_field(form, "length", values[1]) && add_mime_text_field(form, "draw", values[2])) {
        result = transfer_request(REQ_POST, url, NULL, form, headers, V5_STATUS_RESPONSE);
        curl_easy_setopt(curl, CURLOPT_HTTPHEADER, (struct curl_slist *)NULL);
        curl_easy_setopt(curl, CURLOPT_MIMEPOST, (curl_mime *)NULL);
    }
    curl_slist_free_all(headers);
    curl_mime_free(form);
    curl_free(url);
    return oa_connection_result(result, OA_CONNECTION_DRAW);
}

int get_oa_directory_user(enum OaDirectoryGroup group, const char *user_id)
{
    if (!valid_oa_user_id(user_id))
        return ERR_PARAM;
    return oa_directory_request(REQ_GET, group, "/", user_id, NULL, NULL);
}

int create_oa_directory_user(enum OaDirectoryGroup group, const char *json_body)
{
    if (group == OA_DIRECTORY_AFFILIATES)
        return ERR_PARAM;
    int result = validate_object_body(json_body, NULL);
    return result ? result : oa_directory_request(REQ_POST, group, "", NULL, NULL, json_body);
}

int update_oa_directory_user(enum OaDirectoryGroup group, const char *user_id, const char *json_body)
{
    if (!valid_oa_user_id(user_id))
        return ERR_PARAM;
    int result = validate_object_body(json_body, NULL);
    return result ? result : oa_directory_request(REQ_PUT, group, "/", user_id, NULL, json_body);
}

int set_oa_directory_user_active(enum OaDirectoryGroup group, const char *user_id, int active)
{
    if (!valid_oa_user_id(user_id) || (active != 0 && active != 1))
        return ERR_PARAM;
    return oa_directory_request(REQ_PATCH, group, "/", user_id, NULL,
                                active ? "{\"is_active\":true}" : "{\"is_active\":false}");
}

int get_oa_algorithms(void)
{
    return get_with_filters("https://oa.route4me.com/api/v1/algos/", NULL, 0, true);
}

static int oa_report_settings_request(enum ReqType method, const char *user_id, const char *body)
{
    if (!*m_key || (method != REQ_POST && (str_empty(user_id) || !user_id[strspn(user_id, " \t\r\n\v\f")])))
        return ERR_PARAM;
    char *url = url_with_api_key("https://oa.route4me.com/api/v1/report/settings/", NULL, "?");
    if (!url)
        return ERR_CURL;
    int result = ERR_CURL;
    if (append_query_filter(&url, "user_id", user_id))
        result = request_json_url(method, url, body, STRICT_2XX_JSON, true);
    curl_free(url);
    if (result)
        return result;
    json_object *field = NULL;
    const char *name = method == REQ_DELETE ? "message" : "settings";
    enum json_type expected = method == REQ_DELETE ? json_type_string : json_type_object;
    if (!json_object_object_get_ex(getJSONResponse(), name, &field) || !json_object_is_type(field, expected)) {
        const char *message = method == REQ_DELETE ? "Expected a report settings deletion message" :
                                                     "Expected a report settings record with a settings object";
        json_object_put(current_response.m_json_resp);
        current_response.m_json_resp = NULL;
        setCurrentResponse(ERR_JSON, message, strlen(message));
        return ERR_JSON;
    }
    return 0;
}

int get_oa_report_settings(const char *user_id)
{
    return oa_report_settings_request(REQ_GET, user_id, NULL);
}

int delete_oa_report_settings(const char *user_id)
{
    return oa_report_settings_request(REQ_DELETE, user_id, NULL);
}

int create_oa_report_settings(const char *json_body)
{
    json_object *record;
    int result = parse_object_body(json_body, &record);
    if (result)
        return result;
    json_object *settings = NULL;
    bool valid = has_nonblank_string(record, "user_id") && json_object_object_get_ex(record, "settings", &settings) &&
                 json_object_is_type(settings, json_type_object);
    json_object_put(record);
    if (!valid)
        return ERR_PARAM;
    return oa_report_settings_request(REQ_POST, NULL, json_body);
}

#define OA_DEPOTS_URL "https://oa.route4me.com/api/v1/depot/"

int list_oa_vehicle_info(int64_t limit)
{
    if (!*m_key || limit <= 0)
        return ERR_PARAM;
    char *url = url_with_api_key("https://oa.route4me.com/api/v1/vehicles_info/all", NULL, "?");
    if (!url)
        return ERR_CURL;
    char count[32];
    snprintf(count, sizeof(count), "%" PRId64, limit);
    int result = ERR_CURL;
    if (append_query_filter(&url, "limit", count))
        result = request_json_url(REQ_GET, url, NULL, STRICT_2XX_JSON, true);
    curl_free(url);
    if (result)
        return result;
    json_object *rows = NULL;
    if (json_object_object_get_ex(getJSONResponse(), "data", &rows) &&
        json_array_contains_only(rows, json_type_object))
        return 0;
    json_object_put(current_response.m_json_resp);
    current_response.m_json_resp = NULL;
    const char message[] = "Expected a vehicle information page with a data array of records";
    setCurrentResponse(ERR_JSON, message, sizeof(message) - 1);
    return ERR_JSON;
}

int list_oa_depots(const char *algo_id, int64_t member_id)
{
    if (str_empty(algo_id) || member_id <= 0)
        return ERR_PARAM;
    char *url = url_with_api_key(OA_DEPOTS_URL, NULL, "?");
    if (!url)
        return ERR_CURL;
    char member[sizeof(member_id) * CHAR_BIT + 1];
    snprintf(member, sizeof(member), "%" PRId64, member_id);
    int result = ERR_CURL;
    if (append_query_filter(&url, "algo_id", algo_id) && append_query_filter(&url, "member_id", member))
        result = request_json_url(REQ_GET, url, NULL, STRICT_2XX_JSON, true);
    curl_free(url);
    return result;
}

int get_oa_depot(const char *depot_id)
{
    if (!valid_path_id(depot_id))
        return ERR_PARAM;
    char *url = url_with_api_key(OA_DEPOTS_URL, depot_id, "?");
    int result = request_json_url(REQ_GET, url, NULL, STRICT_2XX_JSON, true);
    curl_free(url);
    return result;
}

struct oa_route_data_field {
    const char *name;
    enum json_type type;
};

static bool match_route_data_fields(const json_object *object, const struct oa_route_data_field *fields)
{
    if (!json_object_is_type(object, json_type_object))
        return false;
    for (; fields->name; ++fields) {
        json_object *value = NULL;
        if (!json_object_object_get_ex(object, fields->name, &value))
            continue;
        /* A schema "number" also accepts a JSON integer. */
        if (!json_object_is_type(value, fields->type) &&
            !(fields->type == json_type_double && json_object_is_type(value, json_type_int)))
            return false;
    }
    return true;
}

static bool valid_oa_route_data(enum OaRouteDataView view, json_object *reply)
{
    static const struct oa_route_data_field actual[] = {
        {"addresses", json_type_array}, {"vehicle", json_type_object}, {"trip_costs", json_type_double},
        {"trip_costs_formatted", json_type_string}, {"links", json_type_object}, {"trip_time_formatted", json_type_string},
        {"scenario_label", json_type_string}, {"description", json_type_string}, {"trip_distance", json_type_double},
        {"trip_time", json_type_int}, {"algorithm_type", json_type_int}, {"label", json_type_string},
        {"raw_track", json_type_array}, {"trip_distance_formatted", json_type_string}, {"path", json_type_string},
        {NULL, json_type_null}
    };
    static const struct oa_route_data_field data[] = {
        {"vehicle", json_type_object}, {"depots", json_type_array}, {"savings", json_type_object},
        {"routes", json_type_object}, {NULL, json_type_null}
    };
    static const struct oa_route_data_field metadata[] = {
        {"links", json_type_object}, {"is_round_trip", json_type_boolean}, {"origin_route_id", json_type_string},
        {"is_eligible", json_type_boolean}, {"analyzed_route_id", json_type_string}, {NULL, json_type_null}
    };
    if (!json_object_is_type(reply, json_type_object))
        return false;
    if (view == OA_ROUTE_DATA_ACTUAL)
        return match_route_data_fields(reply, actual);
    if (view == OA_ROUTE_DATA_COMBINED) {
        json_object *field = NULL;
        return (!json_object_object_get_ex(reply, "data", &field) || match_route_data_fields(field, data)) &&
               (!json_object_object_get_ex(reply, "metadata", &field) || match_route_data_fields(field, metadata));
    }
    return true;
}

int get_oa_route_data_proxy(enum OaRouteDataView view, const char *id)
{
    static const char *const endpoints[] = {
        [OA_ROUTE_DATA_PLANNED] = "https://oa.route4me.com/api/v1/route-data-proxy/",
        [OA_ROUTE_DATA_ACTUAL] = "https://oa.route4me.com/api/v1/route-data-proxy/actual/",
        [OA_ROUTE_DATA_COMBINED] = "https://oa.route4me.com/api/v1/route-data-proxy/combined/"
    };
    if ((unsigned)view >= sizeof(endpoints) / sizeof(endpoints[0]) || !*m_key || !valid_path_id(id))
        return ERR_PARAM;
    char *url = url_with_api_key(endpoints[view], id, "?");
    int result = request_json_url(REQ_GET, url, NULL, STRICT_2XX_JSON, true);
    curl_free(url);
    if (!result && !valid_oa_route_data(view, getJSONResponse())) {
        const char *message = "Unexpected OA route data response";
        json_object_put(current_response.m_json_resp);
        current_response.m_json_resp = NULL;
        setCurrentResponse(ERR_JSON, message, strlen(message));
        return ERR_JSON;
    }
    return result;
}

#define DEPOT_APP_URL "https://apps.route4me.com/depots"
#define DEPOT_API_URL DEPOT_APP_URL "/api/v0.1"

void free_depot_http_response(struct DepotHttpResponse *response)
{
    if (response) {
        free(response->headers);
        free(response->body);
        *response = (struct DepotHttpResponse){0};
    }
}

static int receive_raw_http(enum ReqType method, const char *url, curl_mime *form, struct curl_slist *request_headers,
                            long *status, struct byte_buffer *headers, struct byte_buffer *body)
{
    int result = ERR_CURL;
    curl_easy_reset(curl);
    if (curl_easy_setopt(curl, CURLOPT_URL, url) == CURLE_OK &&
        curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, read_http_resp) == CURLE_OK &&
        curl_easy_setopt(curl, CURLOPT_WRITEDATA, body) == CURLE_OK &&
        curl_easy_setopt(curl, CURLOPT_HEADERFUNCTION, read_http_resp) == CURLE_OK &&
        curl_easy_setopt(curl, CURLOPT_HEADERDATA, headers) == CURLE_OK &&
        (!request_headers || curl_easy_setopt(curl, CURLOPT_HTTPHEADER, request_headers) == CURLE_OK) &&
        (!form || curl_easy_setopt(curl, CURLOPT_MIMEPOST, form) == CURLE_OK) &&
        (method != REQ_PUT || curl_easy_setopt(curl, CURLOPT_CUSTOMREQUEST, "PUT") == CURLE_OK)) {
        CURLcode transfer = curl_easy_perform(curl);
        CURLcode info = curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, status);
        result = transfer == CURLE_OK && info == CURLE_OK ? 0 : ERR_CURL_RESP;
    }
    curl_easy_reset(curl);
    return result;
}

static int receive_depot_response(enum ReqType method, const char *url, curl_mime *form,
                                  struct DepotHttpResponse *response)
{
    struct byte_buffer headers = {0}, body = {0};
    int result = receive_raw_http(method, url, form, NULL, &response->status, &headers, &body);
    response->headers = headers.memory;
    response->headers_size = headers.size;
    response->body = body.memory;
    response->body_size = body.size;
    if (!result && (response->status < 200 || response->status >= 300))
        return ERR_CURL_RESP;
    return result;
}

void free_account_http_response(struct AccountHttpResponse *response)
{
    if (response) {
        free(response->headers);
        free(response->body);
        *response = (struct AccountHttpResponse){0};
    }
}

static int post_account_form(const char *endpoint, curl_mime *form, bool accept_json, struct AccountHttpResponse *response)
{
    char *key = escape_form_value(m_key, 0);
    char *url = key ? curl_maprintf("%s?api_key=%s", endpoint, key) : NULL;
    curl_free(key);
    struct curl_slist *request_headers = accept_json ? curl_slist_append(NULL, "Accept: application/json") : NULL;
    struct byte_buffer headers = {0}, body = {0};
    int result = ERR_CURL;
    if (url && (!accept_json || request_headers))
        result = receive_raw_http(REQ_POST, url, form, request_headers, &response->status, &headers, &body);
    curl_slist_free_all(request_headers);
    curl_free(url);
    response->headers = headers.memory;
    response->headers_size = headers.size;
    response->body = body.memory;
    response->body_size = body.size;
    if (!result && response->status != 200)
        return ERR_CURL_RESP;
    return result;
}

int upload_team_file_v5(const char *path, const char *tags, struct AccountHttpResponse *response)
{
    if (!response || !*m_key || str_empty(path) || strpbrk(path, "\r\n")) {
        free_account_http_response(response);
        return ERR_PARAM;
    }
    const char *filename = path;
    for (const char *p = path; *p; ++p)
        if (*p == '/' || *p == '\\')
            filename = p + 1;
    if (!valid_path_id(filename)) {
        free_account_http_response(response);
        return ERR_PARAM;
    }
    struct AccountHttpResponse next = {0};
    curl_mime *form = curl_mime_init(curl);
    curl_mimepart *part = form ? curl_mime_addpart(form) : NULL;
    int result = ERR_CURL;
    if (part && curl_mime_name(part, "upload_file") == CURLE_OK && curl_mime_filedata(part, path) == CURLE_OK &&
        curl_mime_filename(part, filename) == CURLE_OK && curl_mime_type(part, "application/octet-stream") == CURLE_OK &&
        (!tags || add_mime_text_field(form, "tags", tags)))
        result = post_account_form("https://wh.route4me.com/modules/api/v5.0/team/files", form, true, &next);
    curl_mime_free(form);
    free_account_http_response(response);
    *response = next;
    return result;
}

int update_account_geofence_settings(const char *type, const char *size, const char *time_on_site,
                                     struct AccountHttpResponse *response)
{
    if (!response || !*m_key || !type || !size || !time_on_site) {
        free_account_http_response(response);
        return ERR_PARAM;
    }
    struct AccountHttpResponse next = {0};
    curl_mime *form = curl_mime_init(curl);
    int result = ERR_CURL;
    if (form && add_mime_text_field(form, "geofence_type", type) && add_mime_text_field(form, "geofence_size", size) &&
        add_mime_text_field(form, "geofence_time_on_site", time_on_site))
        result = post_account_form("https://api.route4me.com/actions/myAccount_settings_action.php", form, false, &next);
    curl_mime_free(form);
    free_account_http_response(response);
    *response = next;
    return result;
}

static int read_depot_job_bytes(const char *prefix, const char *id, struct DepotHttpResponse *response)
{
    if (!response || !valid_path_id(id)) {
        free_depot_http_response(response);
        return ERR_PARAM;
    }
    char *escaped = curl_easy_escape(curl, id, 0);
    char *url = escaped ? curl_maprintf("%s%s", prefix, escaped) : NULL;
    free_depot_http_response(response);
    int result = url ? receive_depot_response(REQ_GET, url, NULL, response) : ERR_CURL;
    curl_free(url);
    curl_free(escaped);
    return result;
}

int view_depot_job(const char *id, struct DepotHttpResponse *response)
{
    return read_depot_job_bytes(DEPOT_API_URL "/job/view/", id, response);
}

int download_depot_job(const char *id, struct DepotHttpResponse *response)
{
    return read_depot_job_bytes(DEPOT_API_URL "/job/download/", id, response);
}

int get_depot_channel(struct DepotHttpResponse *response)
{
    free_depot_http_response(response);
    if (!response)
        return ERR_PARAM;
    return receive_depot_response(REQ_GET, DEPOT_API_URL "/channel/", NULL, response);
}

int list_depot_territories(uint64_t page, struct DepotHttpResponse *response)
{
    free_depot_http_response(response);
    if (!response || !*m_key)
        return ERR_PARAM;
    char number[32];
    snprintf(number, sizeof(number), "%" PRIu64, page);
    char *url = url_with_api_key(DEPOT_APP_URL "/territory/api/v1.0/territory/", NULL, "?");
    int result = ERR_CURL;
    if (url && append_query_filter(&url, "page", number))
        result = receive_depot_response(REQ_GET, url, NULL, response);
    curl_free(url);
    return result;
}

int create_legacy_depot_territory(const char *vendors, const char *stores, struct DepotHttpResponse *response)
{
    if (!response || !*m_key || !vendors || !vendors[strspn(vendors, " \t\r\n\v\f")]) {
        free_depot_http_response(response);
        return ERR_PARAM;
    }
    char *url = url_with_api_key("https://route4me.com/depot.php/territory/api/v1.0/territory/", NULL, "?");
    curl_mime *form = curl_mime_init(curl);
    int result = ERR_CURL;
    if (url && form && add_mime_text_field(form, "vendors", vendors) &&
        (!stores || add_mime_text_field(form, "stores", stores)))
        result = 0;
    free_depot_http_response(response);
    if (!result)
        result = receive_depot_response(REQ_POST, url, form, response);
    curl_mime_free(form);
    curl_free(url);
    return result;
}

static int write_depot_fields(const char *prefix, const char *id, const struct form_field *fields,
                              size_t count, struct DepotHttpResponse *response)
{
    if (!response || !valid_path_id(id) || !*m_key) {
        free_depot_http_response(response);
        return ERR_PARAM;
    }
    char *escaped = curl_easy_escape(curl, id, 0);
    char *url = escaped ? curl_maprintf("%s%s", prefix, escaped) : NULL;
    curl_mime *form = curl_mime_init(curl);
    int result = ERR_CURL;
    if (url && form) {
        for (size_t i = 0; i < count; ++i) {
            if (!fields[i].value)
                continue;
            curl_mimepart *part = curl_mime_addpart(form);
            if (!part || curl_mime_name(part, fields[i].name) != CURLE_OK ||
                curl_mime_data(part, fields[i].value, CURL_ZERO_TERMINATED) != CURLE_OK)
                goto done;
        }
        result = 0;
    }
done:
    free_depot_http_response(response);
    if (!result)
        result = receive_depot_response(REQ_PUT, url, form, response);
    curl_mime_free(form);
    curl_free(url);
    curl_free(escaped);
    return result;
}

int update_depot_job(const char *id, const struct DepotJobUpdate *update, struct DepotHttpResponse *response)
{
    const struct form_field fields[] = {
        {"api_key", m_key, false},
        {"fuel_cost_per_gallon", update ? update->fuel_cost_per_gallon : NULL, false},
        {"annual_inflation", update ? update->annual_inflation : NULL, false},
        {"miles_per_gallon", update ? update->miles_per_gallon : NULL, false}
    };
    return write_depot_fields(DEPOT_API_URL "/job/", id, fields, sizeof(fields) / sizeof(fields[0]), response);
}

int update_depot(const char *id, const struct DepotUpdate *update, struct DepotHttpResponse *response)
{
    if (!update || str_empty(update->name)) {
        free_depot_http_response(response);
        return ERR_PARAM;
    }
    const struct form_field fields[] = {
        {"api_key", m_key, false},
        {"name", update->name, false},
        {"cost_per_driver_per_hour", update->cost_per_driver_per_hour, false},
        {"cost_per_vehicle_per_hour", update->cost_per_vehicle_per_hour, false},
        {"onetime_fee", update->onetime_fee, false},
        {"recurring_fee", update->recurring_fee, false}
    };
    return write_depot_fields(DEPOT_API_URL "/depot/", id, fields, sizeof(fields) / sizeof(fields[0]), response);
}

static int add_simulation_file(curl_mime *form, const char *field, const char *path)
{
    if (!path)
        return ERR_PARAM;
    const char *name = path;
    for (const char *p = path; *p; ++p)
        if (*p == '/' || *p == '\\')
            name = p + 1;
    if (!valid_path_id(name) || strpbrk(name, "\r\n"))
        return ERR_PARAM;
    char *bytes = NULL;
    size_t length = 0;
    if (r4m_read_file_bytes(path, &bytes, &length))
        return ERR_PARAM;
    curl_mimepart *part = curl_mime_addpart(form);
    int result = part && curl_mime_name(part, field) == CURLE_OK &&
                 curl_mime_filename(part, name) == CURLE_OK &&
                 curl_mime_type(part, "application/octet-stream") == CURLE_OK &&
                 curl_mime_data(part, bytes, length) == CURLE_OK ? 0 : ERR_CURL;
    free(bytes);
    return result;
}

int create_depot_simulation(const char *depots_csv, const char *locations_csv, json_object *fields,
                            struct DepotHttpResponse *response)
{
    if (!response || !*m_key || (fields && !json_object_is_type(fields, json_type_object))) {
        free_depot_http_response(response);
        return ERR_PARAM;
    }
    curl_mime *form = curl_mime_init(curl);
    int result = ERR_CURL;
    curl_mimepart *key = form ? curl_mime_addpart(form) : NULL;
    if (!key || curl_mime_name(key, "api_key") != CURLE_OK ||
        curl_mime_data(key, m_key, CURL_ZERO_TERMINATED) != CURLE_OK)
        goto done;
    if (fields) {
        json_object_object_foreach(fields, name, value) {
            if (!*name || strpbrk(name, "\r\n") || !strcmp(name, "api_key") ||
                !strcmp(name, "depots") || !strcmp(name, "locations") || !json_object_is_type(value, json_type_string)) {
                result = ERR_PARAM;
                goto done;
            }
            curl_mimepart *part = curl_mime_addpart(form);
            if (!part || curl_mime_name(part, name) != CURLE_OK ||
                curl_mime_data(part, json_object_get_string(value), (size_t)json_object_get_string_len(value)) != CURLE_OK)
                goto done;
        }
    }
    result = add_simulation_file(form, "depots", depots_csv);
    if (!result)
        result = add_simulation_file(form, "locations", locations_csv);
done:
    free_depot_http_response(response);
    if (!result)
        result = receive_depot_response(REQ_POST, DEPOT_API_URL "/optimization/", form, response);
    curl_mime_free(form);
    return result;
}

enum depot_reply { DEPOT_JOBS, DEPOT_ROUTES, DEPOT_DOCS };

static int read_depot_json(const char *url, enum depot_reply expected)
{
    int result = request_json_url(REQ_GET, url, NULL, STRICT_2XX_JSON, false);
    if (result)
        return result;
    json_object *reply = getJSONResponse(), *field = NULL;
    const char *message = NULL;
    if (expected == DEPOT_JOBS) {
        if (!json_object_is_type(reply, json_type_array)) {
            message = "Expected an array of depot jobs";
        } else {
            size_t count = json_object_array_length(reply);
            for (size_t i = 0; i < count; ++i) {
                if (!json_object_is_type(json_object_array_get_idx(reply, i), json_type_object)) {
                    message = "Expected a depot job object";
                    break;
                }
            }
        }
    } else if (expected == DEPOT_ROUTES) {
        if (!json_object_object_get_ex(reply, "routes", &field) || !json_object_is_type(field, json_type_array))
            message = "Expected a depot response with a routes array";
    } else if (!json_object_object_get_ex(reply, "swagger", &field) || !json_object_is_type(field, json_type_string) ||
               !json_object_object_get_ex(reply, "paths", &field) || !json_object_is_type(field, json_type_object)) {
        message = "Expected a depot API description with a Swagger version and paths";
    }
    if (message) {
        json_object_put(current_response.m_json_resp);
        current_response.m_json_resp = NULL;
        setCurrentResponse(ERR_JSON, message, strlen(message));
        return ERR_JSON;
    }
    return 0;
}

static int read_depot_resource(const char *endpoint, const char *id, const char *page, enum depot_reply expected)
{
    if (!*m_key || (page && !*page))
        return ERR_PARAM;
    char *url = url_with_api_key(endpoint, id, "?");
    if (!url)
        return ERR_CURL;
    int result = ERR_CURL;
    if (append_query_filter(&url, "page", page))
        result = read_depot_json(url, expected);
    curl_free(url);
    return result;
}

int list_depot_jobs(void)
{
    return read_depot_resource(DEPOT_API_URL "/jobs/", NULL, NULL, DEPOT_JOBS);
}

int get_depot_job(const char *id, const char *page)
{
    if (!valid_path_id(id))
        return ERR_PARAM;
    return read_depot_resource(DEPOT_API_URL "/jobs/", id, page, DEPOT_JOBS);
}

int delete_depot_job(const char *id)
{
    if (!*m_key || !valid_path_id(id))
        return ERR_PARAM;
    return request_with_api_key_format(REQ_DELETE, DEPOT_API_URL "/jobs/", id, "?", NULL, STRICT_204_EMPTY);
}

int get_depot_routes(const char *id)
{
    if (!valid_path_id(id))
        return ERR_PARAM;
    return read_depot_resource(DEPOT_API_URL "/routes/", id, NULL, DEPOT_ROUTES);
}

int get_depot_docs(void)
{
    return read_depot_json(DEPOT_APP_URL "/docs/", DEPOT_DOCS);
}

#define OA_ANALYSIS_URL "https://oa.route4me.com/api/v1/analysis"

int get_oa_grouped_statistics(enum OaStatistic statistic, int64_t from_ts, int64_t trim_ts)
{
    static const char *const paths[] = {
        "gps-track/received", "analysis-session/created", "depot/detected", "route/created",
        "route-destination/created", "stop/detected", "telematic-connection/created"
    };
    if (!*m_key || (unsigned)statistic >= sizeof(paths) / sizeof(paths[0]) || from_ts < 0 || from_ts > trim_ts)
        return ERR_PARAM;
    char *key = curl_easy_escape(curl, m_key, 0);
    if (!key)
        return ERR_CURL;
    char *url = curl_maprintf("https://oa.route4me.com/api/v1/statistics/%s/count-grouped"
                              "?api_key=%s&from_ts=%" PRId64 "&trim_ts=%" PRId64,
                              paths[statistic], key, from_ts, trim_ts);
    curl_free(key);
    int result = request_json_url(REQ_GET, url, NULL, STRICT_2XX_JSON, true);
    curl_free(url);
    if (result)
        return result;
    json_object *rows = NULL;
    bool valid = json_object_object_get_ex(getJSONResponse(), "data", &rows) && json_object_is_type(rows, json_type_array);
    for (size_t i = 0; valid && i < json_object_array_length(rows); ++i) {
        json_object *row = json_object_array_get_idx(rows, i), *time = NULL, *counter = NULL;
        valid = json_object_object_get_ex(row, "time", &time) && json_object_is_type(time, json_type_string) &&
                json_object_object_get_ex(row, "counter", &counter) && json_object_is_type(counter, json_type_int);
    }
    if (valid)
        return 0;
    json_object_put(current_response.m_json_resp);
    current_response.m_json_resp = NULL;
    const char message[] = "Expected grouped statistics with time and counter fields";
    setCurrentResponse(ERR_JSON, message, sizeof(message) - 1);
    return ERR_JSON;
}

/* Owns the URL allocated by url_with_api_key, including on validation errors. */
static int oa_analysis_get(char *url, const struct OaAnalysisSections *sections, size_t *download_size)
{
    if (!url)
        return ERR_CURL;
    int result = ERR_CURL;
    if (sections) {
        const struct {
            const char *name;
            const int *value;
        } flags[] = {
            {"show_savings", sections->show_savings},
            {"show_business_summary", sections->show_business_summary},
            {"show_location_analysis_summary", sections->show_location_analysis_summary},
            {"show_location_analysis", sections->show_location_analysis},
            {"show_detailed_routes_analysis", sections->show_detailed_routes_analysis}
        };
        for (size_t i = 0; i < sizeof(flags) / sizeof(flags[0]); ++i) {
            if (!flags[i].value)
                continue;
            int value = *flags[i].value;
            if (value != 0 && value != 1) {
                result = ERR_PARAM;
                goto done;
            }
            if (!append_query_filter(&url, flags[i].name, value ? "1" : "0"))
                goto done;
        }
    }
    if (download_size) {
        struct curl_slist *headers = curl_slist_append(NULL,
            "Accept: application/vnd.openxmlformats-officedocument.spreadsheetml.sheet");
        if (headers) {
            result = transfer_request_with_size(REQ_GET, url, NULL, NULL, headers, OA_ANALYSIS_DOWNLOAD, download_size);
            curl_easy_setopt(curl, CURLOPT_HTTPHEADER, (struct curl_slist *)NULL);
            curl_slist_free_all(headers);
        }
    } else {
        result = request_json_url(REQ_GET, url, NULL, OA_ANALYSIS_JSON, true);
    }
done:
    curl_free(url);
    return result;
}

static int oa_analysis_item(const char *prefix, const char *id, const struct OaAnalysisSections *sections)
{
    if (!valid_path_id(id))
        return ERR_PARAM;
    return oa_analysis_get(url_with_api_key(prefix, id, "?"), sections, NULL);
}

int get_oa_analysis_report(const char *report_id, const struct OaAnalysisSections *sections)
{
    return oa_analysis_item(OA_ANALYSIS_URL "/report/", report_id, sections);
}

int get_oa_analysis_original_route_summary(const char *route_id, const struct OaAnalysisSections *sections)
{
    return oa_analysis_item(OA_ANALYSIS_URL "/summary/", route_id, sections);
}

int get_oa_analysis_route_summary(const char *route_id, const struct OaAnalysisSections *sections)
{
    return oa_analysis_item(OA_ANALYSIS_URL "/route/", route_id, sections);
}

static int oa_member_analysis(int64_t member_id, int64_t from_ts, int64_t trim_ts,
                              const struct OaAnalysisSections *sections, size_t *download_size)
{
    if (member_id <= 0 || from_ts < 0 || trim_ts < from_ts)
        return ERR_PARAM;
    char *prefix = curl_maprintf("%s?member_id=%lld&from_ts=%lld&trim_ts=%lld%s",
                                 download_size ? OA_ANALYSIS_URL "/download/report" : OA_ANALYSIS_URL "/summary",
                                 (long long)member_id, (long long)from_ts, (long long)trim_ts,
                                 download_size ? "&format=xls" : "");
    if (!prefix)
        return ERR_CURL;
    char *url = url_with_api_key(prefix, NULL, "&");
    curl_free(prefix);
    return oa_analysis_get(url, sections, download_size);
}

int get_oa_analysis_member_summary(int64_t member_id, int64_t from_ts, int64_t trim_ts,
                                   const struct OaAnalysisSections *sections)
{
    return oa_member_analysis(member_id, from_ts, trim_ts, sections, NULL);
}

int download_oa_analysis_report(int64_t member_id, int64_t from_ts, int64_t trim_ts, size_t *size)
{
    if (!size)
        return ERR_PARAM;
    *size = 0;
    return oa_member_analysis(member_id, from_ts, trim_ts, NULL, size);
}

int download_oa_routes_comparison_report(const char *analyzed_route_id, size_t *size)
{
    if (!size)
        return ERR_PARAM;
    *size = 0;
    if (!valid_path_id(analyzed_route_id))
        return ERR_PARAM;
    char *url = url_with_api_key(OA_ANALYSIS_URL "/routes_comparison/", analyzed_route_id,
                                 "/download/report?format=xls&");
    if (!url)
        return ERR_CURL;
    if (!append_query_filter(&url, "analyzed_route_id", analyzed_route_id)) {
        curl_free(url);
        return ERR_CURL;
    }
    return oa_analysis_get(url, NULL, size);
}

int get_oa_analysis_monitoring(int start, int length, int64_t ts_from, int64_t ts_to)
{
    if (start < 0 || length <= 0 || ts_from < 0 || ts_to < ts_from)
        return ERR_PARAM;
    char *prefix = curl_maprintf(OA_ANALYSIS_URL "/monitoring?start=%d&length=%d&ts_to=%lld&ts_from=%lld",
                                 start, length, (long long)ts_to, (long long)ts_from);
    if (!prefix)
        return ERR_CURL;
    char *url = url_with_api_key(prefix, NULL, "&");
    curl_free(prefix);
    return oa_analysis_get(url, NULL, NULL);
}

int detect_oa_stops(const char *json_body)
{
    if (!*m_key)
        return ERR_PARAM;
    json_object *request = NULL;
    int result = parse_object_body(json_body, &request);
    if (result)
        return result;
    json_object_put(request);
    char *url = url_with_api_key("https://oa.route4me.com/api/v1/stops/detect", NULL, "?");
    result = request_json_url(REQ_POST, url, json_body, STRICT_2XX_JSON, true);
    curl_free(url);
    if (result)
        return result;
    json_object *stops = NULL;
    if (json_object_object_get_ex(getJSONResponse(), "stops", &stops) && json_object_is_type(stops, json_type_array))
        return 0;
    json_object_put(current_response.m_json_resp);
    current_response.m_json_resp = NULL;
    const char message[] = "Expected a stop detection object containing a stops array";
    setCurrentResponse(ERR_JSON, message, sizeof(message) - 1);
    return ERR_JSON;
}

#define OA_AUDIT_MEMBERS_URL "https://oa.route4me.com/api/v1/audit/members/"

static int oa_detected_routes(int64_t member_id, const char *route_id, int64_t from, int64_t to)
{
    if (member_id <= 0 || from < 0 || to < from)
        return ERR_PARAM;
    char prefix[sizeof(OA_AUDIT_MEMBERS_URL "/detected-routes/") + sizeof(member_id) * CHAR_BIT];
    snprintf(prefix, sizeof(prefix), OA_AUDIT_MEMBERS_URL "%" PRId64 "/detected-routes%s",
             member_id, route_id ? "/" : "");
    char *base = url_with_api_key(prefix, route_id, "?");
    if (!base)
        return ERR_CURL;
    char *url = curl_maprintf("%s&timestamp_from=%lld&timestamp_to=%lld", base, (long long)from, (long long)to);
    curl_free(base);
    int result = request_json_url(REQ_GET, url, NULL, OA_AUDIT_JSON, true);
    curl_free(url);
    return result;
}

int get_oa_detected_routes(int64_t member_id, int64_t timestamp_from, int64_t timestamp_to)
{
    return oa_detected_routes(member_id, NULL, timestamp_from, timestamp_to);
}

int get_oa_detected_route(int64_t member_id, const char *internal_route_id,
                          int64_t timestamp_from, int64_t timestamp_to)
{
    if (!valid_path_id(internal_route_id))
        return ERR_PARAM;
    return oa_detected_routes(member_id, internal_route_id, timestamp_from, timestamp_to);
}

int list_telematics_connections_v5(int page, int per_page, const char *connection_token)
{
    if (page < 0 || per_page < 0 || per_page > 100)
        return ERR_PARAM;
    char page_text[sizeof(int) * CHAR_BIT + 1], per_page_text[sizeof(int) * CHAR_BIT + 1];
    if (page)
        snprintf(page_text, sizeof(page_text), "%d", page);
    if (per_page)
        snprintf(per_page_text, sizeof(per_page_text), "%d", per_page);
    const struct query_filter filters[] = {
        {"page", page ? page_text : NULL}, {"per_page", per_page ? per_page_text : NULL},
        {"connection_token", str_empty(connection_token) ? NULL : connection_token}
    };
    return get_with_filters("https://wh.route4me.com/modules/api/v5.0/telematics/connections",
                            filters, sizeof(filters) / sizeof(filters[0]), true);
}

#define TELEMATICS_CONNECTIONS_URL "https://api.route4me.com/api.v4/telematics/connections.php"

int register_telematics_member(int64_t member_id)
{
    if (member_id <= 0)
        return ERR_PARAM;
    char id[32];
    snprintf(id, sizeof(id), "%" PRId64, member_id);
    return request_with_api_key(REQ_GET, "https://api.route4me.com/api.v4/telematics/register.php?member_id=",
                                id, "&", NULL);
}

static int write_telematics_connection(enum ReqType method, const char *api_token,
                                       const char *connection_token, const char *body)
{
    if (str_empty(api_token) || (method != REQ_POST && str_empty(connection_token)) ||
        (method != REQ_DELETE && str_empty(body)))
        return ERR_PARAM;

    char *api = curl_easy_escape(curl, api_token, 0);
    char *connection = connection_token ? curl_easy_escape(curl, connection_token, 0) : NULL;
    char *url = NULL;
    if (api && (!connection_token || connection))
        url = curl_maprintf("%s?api_token=%s%s%s", TELEMATICS_CONNECTIONS_URL, api,
                            connection ? "&connection_token=" : "", connection ? connection : "");
    curl_free(connection);
    curl_free(api);
    int result = request_json_url(method, url, body, STRICT_JSON, false);
    curl_free(url);
    return result;
}

int create_telematics_connection(const char *api_token, const char *json_body)
{
    return write_telematics_connection(REQ_POST, api_token, NULL, json_body);
}

int update_telematics_connection(const char *api_token, const char *connection_token, const char *json_body)
{
    return write_telematics_connection(REQ_PUT, api_token, connection_token, json_body);
}

int delete_telematics_connection(const char *api_token, const char *connection_token)
{
    return write_telematics_connection(REQ_DELETE, api_token, connection_token, NULL);
}

int get_telematics_connections(const char *api_token)
{
    if (str_empty(api_token))
        return ERR_PARAM;
    return request_with_api_key(REQ_GET, TELEMATICS_CONNECTIONS_URL "?api_token=", api_token, "&", NULL);
}

int get_telematics_connection(const char *api_token, const char *connection_token)
{
    if (str_empty(api_token) || str_empty(connection_token))
        return ERR_PARAM;
    const struct query_filter tokens[] = {
        {"api_token", api_token},
        {"connection_token", connection_token}
    };
    return get_with_filters(TELEMATICS_CONNECTIONS_URL, tokens, sizeof(tokens) / sizeof(tokens[0]), false);
}

int get_telematics_gateway_vendors(const char *api_token)
{
    if (str_empty(api_token))
        return ERR_PARAM;
    return request_with_api_key(REQ_GET, "https://api.route4me.com/api.v4/telematics/vendors.php?api_token=",
                                api_token, "&", NULL);
}

#define TELEMATICS_GATEWAY_URL "https://production-api-telematics.route4me.com/api"

/* Send the gateway request and release the URL allocated by curl_maprintf. */
static int gateway_get_url(char *url, const char *accept, enum response_format format)
{
    if (!url)
        return ERR_CURL;
    int result = ERR_CURL;
    struct curl_slist *headers = curl_slist_append(NULL, accept);
    if (headers) {
        result = transfer_request(REQ_GET, url, NULL, NULL, headers, format);
        curl_easy_setopt(curl, CURLOPT_HTTPHEADER, (struct curl_slist *)NULL);
        if (format == PRIVATE_JSON)
            curl_easy_reset(curl);
        curl_slist_free_all(headers);
    }
    curl_free(url);
    return result;
}

static int gateway_resource(const char *api_token, const char *collection, const char *item_id, const char *resource,
                            bool accept_json, enum response_format format)
{
    if (str_empty(api_token) || (resource && !valid_path_id(item_id)))
        return ERR_PARAM;
    char *token = accept_json ? escape_form_value(api_token, 0) : curl_easy_escape(curl, api_token, 0);
    char *id = resource ? curl_easy_escape(curl, item_id, 0) : NULL;
    char *url = NULL;
    if (token && (!resource || id)) {
        url = curl_maprintf(TELEMATICS_GATEWAY_URL "%s%s%s%s?api_token=%s",
                            collection, resource ? "/" : "", id ? id : "", resource ? resource : "", token);
    }
    curl_free(id);
    curl_free(token);
    return gateway_get_url(url, accept_json ? "Accept: application/json" : "Accept: text/html", format);
}

static int gateway_get(const char *api_token, const char *collection, const char *item_id, const char *resource)
{
    return gateway_resource(api_token, collection, item_id, resource, false, STRICT_2XX_JSON);
}

int list_gateway_connections(const char *api_token)
{
    return gateway_get(api_token, "/connections", NULL, NULL);
}

static int gateway_detail_error(int result, const char *message)
{
    cleanCurrentResponse();
    setCurrentResponse(result, message, strlen(message));
    return result;
}

int register_telematics_vendor_account(int64_t member_id, int is_virtual)
{
    cleanCurrentResponse();
    if (!*m_key || member_id <= 0 || (is_virtual != 0 && is_virtual != 1))
        return ERR_PARAM;
    char id[sizeof(member_id) * CHAR_BIT + 1];
    snprintf(id, sizeof(id), "%" PRId64, member_id);
    char *url = url_with_api_key(TELEMATICS_GATEWAY_URL, NULL, "?");
    if (!url || !append_query_filter(&url, "member_id", id) ||
        !append_query_filter(&url, "is_virtual", is_virtual ? "true" : "false")) {
        curl_free(url);
        return ERR_CURL;
    }
    int result = gateway_get_url(url, "Accept: text/html", PRIVATE_JSON);
    if (result)
        return result;
    json_object *token = NULL;
    if (!json_object_object_get_ex(getJSONResponse(), "api_token", &token) ||
        !json_object_is_type(token, json_type_string))
        return gateway_detail_error(ERR_JSON, "Expected a gateway account response");
    return 0;
}

int get_gateway_connection(const char *api_token, const char *connection_token)
{
    cleanCurrentResponse();
    int result = gateway_resource(api_token, "/connections", connection_token, "", true, PRIVATE_JSON);
    if (result)
        return gateway_detail_error(result, "Gateway connection request failed");
    if (getJSONResponse() && !json_object_is_type(getJSONResponse(), json_type_object))
        return gateway_detail_error(ERR_JSON, "Expected a gateway connection object or null");
    return 0;
}

static bool gateway_record_id(json_object *record, const char *name, int64_t *id)
{
    json_object *value = NULL;
    if (!json_object_is_type(record, json_type_object) || !json_object_object_get_ex(record, name, &value) ||
        !json_object_is_type(value, json_type_int) || json_object_get_uint64(value) > INT64_MAX)
        return false;
    *id = json_object_get_int64(value);
    return *id > 0;
}

int get_gateway_connection_vendor(const char *api_token, const char *connection_token)
{
    int result = get_gateway_connection(api_token, connection_token);
    if (result)
        return result;
    if (!getJSONResponse())
        return gateway_detail_error(ERR_API, "Gateway connection was not found");
    int64_t vendor_id, returned_id;
    if (!gateway_record_id(getJSONResponse(), "vendor_id", &vendor_id))
        return gateway_detail_error(ERR_JSON, "Expected a positive gateway vendor ID");
    cleanCurrentResponse();
    char id[sizeof(vendor_id) * CHAR_BIT + 1];
    snprintf(id, sizeof(id), "%" PRId64, vendor_id);
    result = gateway_resource(api_token, "/vendors", id, "", false, PRIVATE_JSON);
    if (result)
        return gateway_detail_error(result, "Gateway vendor request failed");
    if (!gateway_record_id(getJSONResponse(), "id", &returned_id) || returned_id != vendor_id)
        return gateway_detail_error(ERR_JSON, "Expected the vendor referenced by the connection");
    return 0;
}

int list_gateway_vehicles(const char *api_token, const char *connection_token)
{
    return gateway_get(api_token, "/connections", connection_token, "/vehicles");
}

int get_gateway_vehicle_locations(const char *api_token, const char *connection_token)
{
    return gateway_get(api_token, "/connections", connection_token, "/vehicles/locations");
}

int resync_gateway_vehicles(const char *api_token, const char *connection_token)
{
    return gateway_get(api_token, "/connections", connection_token, "/vehicles/resync");
}

static int gateway_vehicle_info(const char *api_token, const char *vehicle_id, const char *resource,
                                enum json_type expected)
{
    int result = gateway_get(api_token, resource ? "/info/vehicle" : "/info/vehicles", vehicle_id, resource);
    if (result || json_object_is_type(getJSONResponse(), expected))
        return result;
    json_object_put(current_response.m_json_resp);
    current_response.m_json_resp = NULL;
    const char *message = expected == json_type_array ? "Expected a gateway vehicle array" : "Expected a gateway vehicle object";
    setCurrentResponse(ERR_JSON, message, strlen(message));
    return ERR_JSON;
}

int list_gateway_vehicle_info(const char *api_token)
{
    return gateway_vehicle_info(api_token, NULL, NULL, json_type_array);
}

int get_gateway_vehicle_info(const char *api_token, const char *vehicle_id)
{
    return gateway_vehicle_info(api_token, vehicle_id, "", json_type_object);
}

int get_gateway_vehicle_track(const char *api_token, const char *vehicle_id)
{
    return gateway_vehicle_info(api_token, vehicle_id, "/track", json_type_array);
}

int list_gateway_errors(const char *api_token, int limit, int page)
{
    if (str_empty(api_token) || limit < 0 || page < 0)
        return ERR_PARAM;
    char limit_field[sizeof("&limit=") + sizeof(limit) * CHAR_BIT] = "";
    char page_field[sizeof("&page=") + sizeof(page) * CHAR_BIT] = "";
    if (limit)
        snprintf(limit_field, sizeof(limit_field), "&limit=%d", limit);
    if (page)
        snprintf(page_field, sizeof(page_field), "&page=%d", page);
    char *token = curl_easy_escape(curl, api_token, 0);
    if (!token)
        return ERR_CURL;
    char *url = curl_maprintf(TELEMATICS_GATEWAY_URL "/errors?api_token=%s%s%s", token, limit_field, page_field);
    curl_free(token);
    return gateway_get_url(url, "Accept: text/html", STRICT_2XX_JSON);
}

/* ORDERS */
static const char ORDER_CUSTOM_FIELDS_URL[] = "https://api.route4me.com/api.v4/order_custom_user_fields.php";
#define ORDERS_PLATFORM_FIELDS_URL "https://wh.route4me.com/modules/api/v5.0/orders-platform/order-custom-user-fields"

int list_order_custom_user_fields(void)
{
    return request_with_api_key(REQ_GET, ORDER_CUSTOM_FIELDS_URL, NULL, "?", NULL);
}

int create_order_custom_user_field(const char *json_body)
{
    if (str_empty(json_body))
        return ERR_PARAM;
    return request_with_api_key(REQ_POST, ORDER_CUSTOM_FIELDS_URL, NULL, "?", json_body);
}

int update_order_custom_user_field(const char *json_body)
{
    if (str_empty(json_body))
        return ERR_PARAM;
    return request_with_api_key(REQ_PUT, ORDER_CUSTOM_FIELDS_URL, NULL, "?", json_body);
}

int remove_order_custom_user_field(int64_t field_id)
{
    if (field_id <= 0)
        return ERR_PARAM;
    char body[64];
    snprintf(body, sizeof(body), "{\"order_custom_field_id\":%" PRId64 "}", field_id);
    return request_with_api_key(REQ_DELETE, ORDER_CUSTOM_FIELDS_URL, NULL, "?", body);
}

int list_orders_platform_custom_fields(void)
{
    return request_with_api_key(REQ_GET, ORDERS_PLATFORM_FIELDS_URL, NULL, "?", NULL);
}

int create_orders_platform_custom_field(const char *json_body)
{
    if (str_empty(json_body))
        return ERR_PARAM;
    return request_with_api_key(REQ_POST, ORDERS_PLATFORM_FIELDS_URL, NULL, "?", json_body);
}

int update_orders_platform_custom_field(const char *field_uuid, const char *json_body)
{
    if (!valid_path_id(field_uuid) || str_empty(json_body))
        return ERR_PARAM;
    return request_with_api_key(REQ_PUT, ORDERS_PLATFORM_FIELDS_URL "/", field_uuid, "?", json_body);
}

int remove_orders_platform_custom_field(const char *field_uuid)
{
    if (!valid_path_id(field_uuid))
        return ERR_PARAM;
    return request_with_api_key(REQ_DELETE, ORDERS_PLATFORM_FIELDS_URL "/", field_uuid, "?", NULL);
}

int list_order_custom_fields_catalog(void)
{
    return request_with_api_key(REQ_GET, "https://wh.route4me.com/modules/api/v5.0/order-custom-user-fields",
                                NULL, "?", NULL);
}

static int write_order_v4(enum ReqType method, json_object *data, int redirect)
{
    char *url = url_with_api_key("https://www.route4me.com/api.v4/order.php", NULL, "?");
    char redirect_value[32];
    snprintf(redirect_value, sizeof(redirect_value), "%d", redirect);
    int result = ERR_CURL;
    if (url && (method == REQ_POST || append_query_filter(&url, "redirect", redirect_value)))
        result = transfer_request(method, url, json_payload(data), NULL, NULL, LEGACY_CONTAINER_JSON);
    curl_free(url);
    return result;
}

int add_order(json_object *data)
{
    return write_order_v4(REQ_POST, data, 0);
}

int add_order_to_route(const char *id, json_object *data, int redirect)
{
    if (str_empty(id))
        return ERR_PARAM;
    char *key = curl_easy_escape(curl, m_key, 0), *route = curl_easy_escape(curl, id, 0);
    char *url = key && route ? curl_maprintf("%s%s?api_key=%s&redirect=%d&route_id=%s",
                                             ROUTE4ME_HOST, ROUTE_HOST, key, redirect, route) : NULL;
    const char *payload = json_payload(data);
    int result = url && (!data || payload) ?
                 request_json_url(REQ_PUT, url, payload, ORDER_ROUTE_RESPONSE, false) : ERR_CURL;
    curl_free(url);
    curl_free(route);
    curl_free(key);
    return result;
}

#define ORDER_FILTER_URL "https://api.route4me.com/api.v4/order.php?"
#define ORDER_CHANGES_URL "https://api.route4me.com/api.v4/orders/changes.php"

int filter_orders(const char *json_filter, const uint32_t *limit, const uint32_t *offset)
{
    if (str_empty(json_filter))
        return ERR_PARAM;

    char limit_query[sizeof("limit=4294967295&")] = "";
    char offset_query[sizeof("offset=4294967295&")] = "";
    char url[sizeof(ORDER_FILTER_URL) + sizeof(limit_query) + sizeof(offset_query)];
    if (limit)
        snprintf(limit_query, sizeof(limit_query), "limit=%" PRIu32 "&", *limit);
    if (offset)
        snprintf(offset_query, sizeof(offset_query), "offset=%" PRIu32 "&", *offset);
    snprintf(url, sizeof(url), ORDER_FILTER_URL "%s%s", limit_query, offset_query);
    return request_with_api_key(REQ_POST, url, NULL, "", json_filter);
}

int get_orders_updates(const int64_t *last_known_ts)
{
    if (!last_known_ts)
        return request_with_api_key(REQ_GET, ORDER_CHANGES_URL, NULL, "?", NULL);

    char timestamp[sizeof("-9223372036854775808")];
    snprintf(timestamp, sizeof(timestamp), "%" PRId64, *last_known_ts);
    return request_with_api_key(REQ_GET, ORDER_CHANGES_URL "?last_known_ts=", timestamp, "&", NULL);
}

#define V5_ORDERS_BASE "https://wh.route4me.com/modules/api/v5.0"

static int reject_order_reply(const char *message)
{
    json_object_put(current_response.m_json_resp);
    current_response.m_json_resp = NULL;
    setCurrentResponse(ERR_JSON, message, strlen(message));
    return ERR_JSON;
}

static int order_page_result(int result, const char *items_name)
{
    if (result)
        return result;
    json_object *reply = getJSONResponse(), *items = NULL, *cursor = NULL;
    if (json_object_is_type(reply, json_type_object) &&
        (!json_object_object_get_ex(reply, items_name, &items) || !items || json_object_is_type(items, json_type_array)) &&
        (!json_object_object_get_ex(reply, "next_page_cursor", &cursor) || !cursor ||
         json_object_is_type(cursor, json_type_string)))
        return 0;
    return reject_order_reply("Expected an order page with an optional array and string cursor");
}

int list_archived_orders_bearer_v5(const char *json_query)
{
    const char *query = json_query ? json_query : "{}";
    json_object *params = NULL;
    int result = parse_object_body(query, &params);
    if (result)
        return result;
    json_object_put(params);
    result = bearer_request_format(REQ_POST, V5_ORDERS_BASE "/orders/archive", query, true, V5_STATUS_RESPONSE);
    return order_page_result(result, "items");
}

int get_order_history_bearer_v5(const int64_t *order_id, const char *tracking_number)
{
    if ((order_id && *order_id <= 0) || (tracking_number && !*tracking_number))
        return ERR_PARAM;
    char *url = curl_maprintf("%s", V5_ORDERS_BASE "/orders/history");
    if (!url)
        return ERR_CURL;
    char number[32];
    if (order_id)
        snprintf(number, sizeof(number), "%" PRId64, *order_id);
    int result = ERR_CURL;
    if (append_query_filter(&url, "order_id", order_id ? number : NULL) &&
        append_query_filter(&url, "tracking_number", tracking_number))
        result = bearer_request_format(REQ_GET, url, NULL, true, V5_STATUS_RESPONSE);
    curl_free(url);
    return order_page_result(result, "results");
}

int remove_orders_platform_custom_field_bearer_v5(const char *field_uuid)
{
    if (!valid_path_id(field_uuid))
        return ERR_PARAM;
    char *id = curl_easy_escape(curl, field_uuid, 0);
    char *url = id ? curl_maprintf(ORDERS_PLATFORM_FIELDS_URL "/%s", id) : NULL;
    curl_free(id);
    if (!url)
        return ERR_CURL;
    int result = bearer_request_format(REQ_DELETE, url, "{}", true, V5_STATUS_RESPONSE);
    curl_free(url);
    if (result)
        return result;
    json_object *reply = getJSONResponse();
    if (!json_object_is_type(reply, json_type_object))
        return reject_order_reply("Expected an order custom field response object");
    json_object_object_foreach(reply, name, field) {
        if (curl_strequal(name, "data") && field && !json_object_is_type(field, json_type_object))
            return reject_order_reply("Expected an order custom field record or null");
    }
    return 0;
}

static bool order_group_date(json_object *value)
{
    if (!json_object_is_type(value, json_type_string))
        return false;
    const char *date = json_object_get_string(value);
    size_t length = (size_t)json_object_get_string_len(value);
    if (length < 8 || length > 10 || date[4] != '-' || strspn(date, "0123456789") != 4)
        return false;
    const char *month = date + 5;
    size_t digits = strspn(month, "0123456789");
    if (!digits || digits > 2 || month[digits] != '-')
        return false;
    const char *day = month + digits + 1;
    digits = strspn(day, "0123456789");
    if (!digits || digits > 2 || (size_t)(day + digits - date) != length)
        return false;
    int y = atoi(date), m = atoi(month), d = atoi(day);
    static const int days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (!y || m < 1 || m > 12 || d < 1)
        return false;
    bool leap = m == 2 && y % 4 == 0 && (y % 100 != 0 || y % 400 == 0);
    return d <= days[m - 1] + leap;
}

int get_grouped_order_items_bearer_v5(const char *json_filters, size_t *raw_size)
{
    size_t size = 0;
    if (raw_size)
        *raw_size = 0;
    json_object *params = NULL, *filters = NULL, *dates = NULL, *statuses = NULL;
    int result = parse_object_body(json_filters, &params);
    if (result)
        return result;
    bool valid = json_object_object_get_ex(params, "filters", &filters) &&
                 json_object_object_get_ex(filters, "scheduled_for_range", &dates) && json_object_is_type(dates, json_type_array) &&
                 json_object_object_get_ex(filters, "statuses", &statuses) && json_object_is_type(statuses, json_type_array);
    if (valid) {
        size_t count = json_object_array_length(dates);
        for (size_t i = 0; i < count && valid; ++i)
            valid = order_group_date(json_object_array_get_idx(dates, i));
    }
    json_object_put(params);
    if (!valid)
        return ERR_PARAM;
    result = bearer_request_with_accept(REQ_POST, V5_ORDERS_BASE "/orders/aggregation/combined", json_filters,
                                        "Accept: application/json, */*;q=0.8", PYTHON_GROUPED_ORDERS, &size);
    if (raw_size)
        *raw_size = size;
    if (result)
        return result;
    json_object *reply = getJSONResponse(), *data = NULL, *items = NULL;
    if (!json_object_is_type(reply, json_type_object))
        return 0;
    if (json_object_object_get_ex(reply, "data", &data) && !json_object_is_type(data, json_type_object))
        return reject_order_reply("Expected an order group data object");
    if (json_object_object_get_ex(data, "items", &items))
        json_object_get(items);
    else if (!(items = json_object_new_array()))
        return ERR_CURL;
    current_response.m_json_resp = items;
    json_object_put(reply);
    return 0;
}

int list_archived_orders_v5(const char *json_query)
{
    if (json_query && !*json_query)
        return ERR_PARAM;
    return request_with_api_key(REQ_POST, V5_ORDERS_BASE "/orders/archive", NULL, "?", json_query);
}

int search_orders_v5(const char *json_query)
{
    if (str_empty(json_query))
        return ERR_PARAM;
    return request_with_api_key(REQ_POST, V5_ORDERS_BASE "/orders-platform", NULL, "?", json_query);
}

#define ORDER_BATCH_BASE V5_ORDERS_BASE "/orders-platform/batch-"

static int batch_order_request(enum ReqType method, const char *endpoint, const char *body,
                               const char *organization_api_key)
{
    if (str_empty(body) || (organization_api_key && !*organization_api_key))
        return ERR_PARAM;
    if (!organization_api_key)
        return request_with_api_key(method, endpoint, NULL, "?", body);

    char *prefix = curl_maprintf("%s?organization_api_key=", endpoint);
    if (!prefix)
        return ERR_CURL;
    int result = request_with_api_key(method, prefix, organization_api_key, "&", body);
    curl_free(prefix);
    return result;
}

int batch_create_orders_v5(const char *json_body, const char *organization_api_key)
{
    return batch_order_request(REQ_POST, ORDER_BATCH_BASE "create", json_body, organization_api_key);
}

int batch_delete_orders_v5(const char *json_body)
{
    return batch_order_request(REQ_POST, ORDER_BATCH_BASE "delete", json_body, NULL);
}

int batch_update_orders_v5(const char *json_body)
{
    return batch_order_request(REQ_POST, ORDER_BATCH_BASE "update", json_body, NULL);
}

int batch_update_orders_by_filter_v5(const char *json_body, const char *organization_api_key)
{
    return batch_order_request(REQ_PUT, ORDER_BATCH_BASE "update/filter", json_body, organization_api_key);
}

int get_grouped_orders_v5(const char *json_filters)
{
    if (str_empty(json_filters))
        return ERR_PARAM;
    return request_with_api_key(REQ_POST, V5_ORDERS_BASE "/orders/aggregation/combined", NULL, "?", json_filters);
}

int get_order_history_v5(const int64_t *order_id, const char *tracking_number)
{
    if ((order_id && *order_id <= 0) || (tracking_number && !*tracking_number))
        return ERR_PARAM;

    char *url = url_with_api_key(V5_ORDERS_BASE "/orders/history", NULL, "?");
    if (!url)
        return ERR_CURL;
    int result = ERR_CURL;
    char number[32];
    if (order_id)
        snprintf(number, sizeof(number), "%" PRId64, *order_id);
    if (append_query_filter(&url, "order_id", order_id ? number : NULL) &&
        append_query_filter(&url, "tracking_number", tracking_number))
        result = transfer_request(REQ_GET, url, NULL, NULL, NULL, STRICT_JSON);
    curl_free(url);
    return result;
}

int get_order(const char *id)
{
    json_object* props = json_object_new_object();
    json_object_object_add(props, "api_key", json_object_new_string(m_key));
    json_object_object_add(props, "id", json_object_new_string(id));
    return request_with_owned_query(REQ_GET, ORDER_HOST, props, NULL);
}

int get_all_orders(void)
{
    json_object* props = json_object_new_object();
    json_object_object_add(props, "api_key", json_object_new_string(m_key));
    return request_with_owned_query(REQ_GET, ORDER_HOST, props, NULL);
}

int get_orders_by_date(const char *date, int redirect)
{
    json_object* props = json_object_new_object();
    json_object_object_add(props, "api_key", json_object_new_string(m_key));
    json_object_object_add(props, "redirect", json_object_new_int(redirect));
    json_object_object_add(props, "day_added_YYMMDD", json_object_new_string(date));
    return request_with_owned_query(REQ_GET, ORDER_HOST, props, NULL);
}

int get_orders_by_scheduled(const char *date, int redirect)
{
    json_object* props = json_object_new_object();
    json_object_object_add(props, "api_key", json_object_new_string(m_key));
    json_object_object_add(props, "redirect", json_object_new_int(redirect));
    json_object_object_add(props, "scheduled_for_YYMMDD", json_object_new_string(date));
    return request_with_owned_query(REQ_GET, ORDER_HOST, props, NULL);
}

int get_orders_query(const char *query, const struct Limit *pLimit)
{
    json_object* props = json_object_new_object();
    json_object_object_add(props, "api_key", json_object_new_string(m_key));
    json_object_object_add(props, "query", json_object_new_string(query));
    json_object_object_add(props, "offset", json_object_new_int(pLimit->offset));
    json_object_object_add(props, "limit", json_object_new_int(pLimit->limit));
    return request_with_owned_query(REQ_GET, ORDER_HOST, props, NULL);
}

int get_custom_orders(const char *fields, const struct Limit *pLimit)
{
    json_object* props = json_object_new_object();
    json_object_object_add(props, "api_key", json_object_new_string(m_key));
    json_object_object_add(props, "fields", json_object_new_string(fields));
    json_object_object_add(props, "offset", json_object_new_int(pLimit->offset));
    json_object_object_add(props, "limit", json_object_new_int(pLimit->limit));
    return request_with_owned_query(REQ_GET, ORDER_HOST, props, NULL);
}

int update_order(json_object *data, int redirect)
{
    return write_order_v4(REQ_PUT, data, redirect);
}

int remove_order(json_object *data, int redirect)
{
    return write_order_v4(REQ_DELETE, data, redirect);
}

/* CONFIGURATION */
int get_config(const char *key)
{
    json_object* props = json_object_new_object();
    json_object_object_add(props, "api_key", json_object_new_string(m_key));
    if (!str_empty(key))
    {
        json_object_object_add(props, "config_key", json_object_new_string(key));
    }
    return request_with_owned_query(REQ_GET, CONFIG_SERVICE, props, NULL);
}

int modify_config(const char* value, enum ReqType method)
{
    json_object* props = json_object_new_object();
    json_object_object_add(props, "api_key", json_object_new_string(m_key));
    return request_with_owned_query(method, CONFIG_SERVICE, props, value);
}

int remove_config(const char *key)
{
    if (str_empty(key))
        return ERR_PARAM;

    json_object *props = json_object_new_object();
    json_object *body = json_object_new_object();
    struct curl_slist *headers = curl_slist_append(NULL, "Content-Type: application/json");
    int result = ERR_CURL;
    if (props && body && headers) {
        json_object_object_add(props, "api_key", json_object_new_string(m_key));
        json_object_object_add(body, "config_key", json_object_new_string(key));
        result = perform_request(REQ_DELETE, CONFIG_SERVICE, props, json_payload(body),
                                 NULL, NULL, headers);
        curl_easy_setopt(curl, CURLOPT_HTTPHEADER, (struct curl_slist *)NULL);
    }
    curl_slist_free_all(headers);
    json_object_put(body);
    json_object_put(props);
    return result;
}

/* FILES */
int upload_addresses_for_geocoding(const char *json_body)
{
    if (str_empty(json_body))
        return ERR_PARAM;
    return request_with_api_key(REQ_POST, "https://api.route4me.com/actions/upload/json-geocode.php",
                                NULL, "?", json_body);
}

int geocode_uploaded_file(const char *upload_id, const char *filename)
{
    if (str_empty(upload_id) || (filename && str_empty(filename)))
        return ERR_PARAM;
    const char *prefix = "https://api.route4me.com/actions/upload/csv-xls-geocode.php?strUploadID=";
    if (!filename)
        return request_with_api_key(REQ_POST, prefix, upload_id, "&", NULL);

    char *url = url_with_api_key(prefix, upload_id, "&");
    if (!url)
        return ERR_CURL;
    int result = ERR_CURL;
    curl_mime *form = curl_mime_init(curl);
    curl_mimepart *part = form ? curl_mime_addpart(form) : NULL;
    if (part && curl_mime_name(part, "strFilename") == CURLE_OK &&
        curl_mime_filedata(part, filename) == CURLE_OK) {
        result = transfer_request(REQ_POST, url, NULL, form, NULL, STRICT_JSON);
        curl_easy_setopt(curl, CURLOPT_MIMEPOST, (curl_mime *)NULL);
    }
    curl_mime_free(form);
    curl_free(url);
    return result;
}

int preview_file(const char *id, const char *format)
{
    json_object* props = json_object_new_object();
    json_object_object_add(props, "api_key", json_object_new_string(m_key));
    json_object_object_add(props, "strUploadID", json_object_new_string(id));
    json_object_object_add(props, "format", json_object_new_string(format));
    return request_with_owned_query(REQ_GET, PREVIEW_SERVICE, props, NULL);
}

int upload_file(const char *file_name, const char *format)
{
    if (str_empty(file_name) || !format)
        return ERR_PARAM;

    json_object *props = json_object_new_object();
    if (!props)
        return ERR_CURL;
    json_object_object_add(props, "api_key", json_object_new_string(m_key));
    json_object_object_add(props, "format", json_object_new_string(format));
    const struct form_field field = {"strFilename", file_name, true};
    int result = post_form(NULL, props, &field, 1, UPLOAD_URL);
    json_object_put(props);
    return result;
}

/* Territories */
#define AUTOMATIC_TERRITORIES_URL "https://wh.route4me.com/modules/api/v5.0/automatic-territories"

int update_territory(const char *id, const char *json_body)
{
    if (str_empty(id) || str_empty(json_body))
        return ERR_PARAM;
    return request_with_api_key(REQ_PUT, "https://api.route4me.com/api.v4/territory.php?territory_id=",
                             id, "&", json_body);
}

int create_automatic_territories_job(const char *json_body)
{
    if (str_empty(json_body))
        return ERR_PARAM;
    return request_with_api_key(REQ_POST, AUTOMATIC_TERRITORIES_URL, NULL, "?", json_body);
}

int get_automatic_territories_job_status(const char *job_id)
{
    if (!valid_path_id(job_id))
        return ERR_PARAM;
    return request_with_api_key(REQ_GET, AUTOMATIC_TERRITORIES_URL "/job-tracker/status/",
                             job_id, "?", NULL);
}

int get_automatic_territories_job_result(const char *job_id)
{
    if (!valid_path_id(job_id))
        return ERR_PARAM;
    return request_with_api_key(REQ_GET, AUTOMATIC_TERRITORIES_URL "/job-tracker/result/",
                             job_id, "?", NULL);
}

int get_territories_with_addresses(void)
{
    return request_with_api_key(REQ_GET, "https://wh.route4me.com/modules/api/v5.0/territories?addresses=1",
                             NULL, "&", NULL);
}

int add_territory(const char *json_body)
{
    json_object* props = json_object_new_object();
    json_object_object_add(props, "api_key", json_object_new_string(m_key));
    return request_with_owned_query(REQ_POST, TERRITORY_HOST, props, json_body);
}

int get_territory(const char *id)
{
    json_object* props = json_object_new_object();
    json_object_object_add(props, "api_key", json_object_new_string(m_key));
    json_object_object_add(props, "territory_id", json_object_new_string(id));
    return request_with_owned_query(REQ_GET, TERRITORY_HOST, props, NULL);
}

int get_all_territories(void)
{
    return request_with_api_key_format(REQ_GET, "https://www.route4me.com/api.v4/territory.php", NULL,
                                       "?", NULL, LEGACY_CONTAINER_JSON);
}

int remove_territory(const char *id)
{
    json_object* props = json_object_new_object();
    json_object_object_add(props, "api_key", json_object_new_string(m_key));
    json_object_object_add(props, "territory_id", json_object_new_string(id));
    return request_with_owned_query(REQ_DELETE, TERRITORY_HOST, props, NULL);
}

static int request_v5_json(enum ReqType method, const char *endpoint, const char *id, const char *body)
{
    char *url = url_with_api_key(endpoint, id, "?");
    int result = request_json_url(method, url, body, STRICT_JSON, true);
    curl_free(url);
    return result;
}

static int request_v5_json_body(enum ReqType method, const char *endpoint, const char *json_body)
{
    if (str_empty(json_body))
        return ERR_PARAM;
    return request_v5_json(method, endpoint, NULL, json_body);
}

#define OPTIMIZATION_PROFILES_URL "https://wh.route4me.com/modules/api/v5.0/optimization-profiles"

int list_optimization_profiles_v5(void)
{
    return request_v5_json(REQ_GET, OPTIMIZATION_PROFILES_URL "/data-list", NULL, NULL);
}

int create_optimization_profile_v5(const char *json_body)
{
    return request_v5_json_body(REQ_POST, OPTIMIZATION_PROFILES_URL, json_body);
}

static int optimization_profile_item(enum ReqType method, const char *profile_id, const char *body)
{
    if (!valid_path_id(profile_id))
        return ERR_PARAM;
    return request_v5_json(method, OPTIMIZATION_PROFILES_URL "/", profile_id, body);
}

int get_optimization_profile_v5(const char *profile_id)
{
    return optimization_profile_item(REQ_GET, profile_id, NULL);
}

int update_optimization_profile_v5(const char *profile_id, const char *json_body)
{
    if (str_empty(json_body))
        return ERR_PARAM;
    return optimization_profile_item(REQ_PUT, profile_id, json_body);
}

int delete_optimization_profile_v5(const char *profile_id)
{
    return optimization_profile_item(REQ_DELETE, profile_id, NULL);
}

int save_optimization_profile_entities_v5(const char *json_body)
{
    return request_v5_json_body(REQ_POST, OPTIMIZATION_PROFILES_URL "/save-entities", json_body);
}

int delete_optimization_profile_entities_v5(const char *json_body)
{
    return request_v5_json_body(REQ_POST, OPTIMIZATION_PROFILES_URL "/delete-entities", json_body);
}

int assign_optimization_profile_to_order_group_v5(const char *group_id, const char *profile_id)
{
    if (str_empty(group_id) || str_empty(profile_id))
        return ERR_PARAM;
    json_object *body = json_object_new_object();
    if (!body)
        return ERR_CURL;
    int result = ERR_CURL;
    if (add_json_member(body, "group_id", json_object_new_string(group_id)) &&
        add_json_member(body, "optimization_profile_id", json_object_new_string(profile_id))) {
        const char *payload = json_payload(body);
        if (payload)
            result = request_v5_json(REQ_POST, "https://wh.route4me.com/modules/api/v5.0/orders/aggregation/"
                                     "assign-optimization-profile", NULL, payload);
    }
    json_object_put(body);
    return result;
}

#define FACILITIES_V5_URL "https://wh.route4me.com/modules/api/v5.0/facilities"

int create_facility_v5(const char *json_body)
{
    return request_v5_json_body(REQ_POST, FACILITIES_V5_URL, json_body);
}

static int facility_request(enum ReqType method, const char *url, const char *body)
{
    int result = bearer_request_format(method, url, body, true, STRICT_2XX_JSON);
    if (result)
        return result;
    enum json_type expected = method == REQ_DELETE ? json_type_array : json_type_object;
    if (!json_object_is_type(getJSONResponse(), expected)) {
        json_object_put(current_response.m_json_resp);
        current_response.m_json_resp = NULL;
        const char *message = method == REQ_DELETE ? "Expected an array of facilities" : "Expected a facility response object";
        setCurrentResponse(ERR_JSON, message, strlen(message));
        return ERR_JSON;
    }
    return 0;
}

int list_facilities_v5(const struct FacilityListQuery *query)
{
    if (!query)
        return facility_request(REQ_GET, FACILITIES_V5_URL, NULL);
    char *url = curl_maprintf("%s", FACILITIES_V5_URL);
    if (!url)
        return ERR_CURL;
    const struct { const char *name; const int *value; } numbers[] = {
        {"page", query->page}, {"per_page", query->per_page}, {"status", query->status},
        {"facility_type_id", query->facility_type_id}
    };
    int result = ERR_CURL;
    for (size_t i = 0; i < sizeof(numbers) / sizeof(numbers[0]); ++i) {
        if (numbers[i].value) {
            char number[sizeof(int) * CHAR_BIT + 1];
            snprintf(number, sizeof(number), "%d", *numbers[i].value);
            if (!append_query_filter(&url, numbers[i].name, number))
                goto done;
        }
    }
    if (append_query_filter(&url, "search_query", query->search_query))
        result = facility_request(REQ_GET, url, NULL);
done:
    curl_free(url);
    return result;
}

static int facility_item_request(enum ReqType method, const char *facility_id, const char *body)
{
    if (!valid_path_id(facility_id) || !facility_id[strspn(facility_id, " \t\r\n\v\f")])
        return ERR_PARAM;
    char *id = curl_easy_escape(curl, facility_id, 0);
    if (!id)
        return ERR_CURL;
    char *url = curl_maprintf(FACILITIES_V5_URL "/%s", id);
    curl_free(id);
    if (!url)
        return ERR_CURL;
    int result = facility_request(method, url, body);
    curl_free(url);
    return result;
}

int get_facility_v5(const char *facility_id)
{
    return facility_item_request(REQ_GET, facility_id, NULL);
}

int update_facility_v5(const char *facility_id, const char *json_body)
{
    int result = validate_object_body(json_body, NULL);
    if (result)
        return result;
    return facility_item_request(REQ_PUT, facility_id, json_body);
}

int delete_facility_v5(const char *facility_id)
{
    return facility_item_request(REQ_DELETE, facility_id, "{}");
}

int list_facility_types_v5(void)
{
    return facility_request(REQ_GET, FACILITIES_V5_URL "/types", NULL);
}

int get_facility_type_v5(int type_id)
{
    if (type_id <= 0)
        return ERR_PARAM;
    char url[sizeof(FACILITIES_V5_URL "/types/") + sizeof(int) * CHAR_BIT];
    snprintf(url, sizeof(url), FACILITIES_V5_URL "/types/%d", type_id);
    return facility_request(REQ_GET, url, NULL);
}

#define POD_WORKFLOWS_URL "https://wh.route4me.com/modules/api/v5.0/workflows"

static int pod_workflow_url(enum PodWorkflowAuth auth, const char *guid, char **url)
{
    if (!*m_key || (auth != POD_WORKFLOW_BEARER && auth != POD_WORKFLOW_QUERY_KEY))
        return ERR_PARAM;
    if (auth == POD_WORKFLOW_QUERY_KEY) {
        *url = url_with_api_key(guid ? POD_WORKFLOWS_URL "/" : POD_WORKFLOWS_URL, guid, "?");
    } else if (guid) {
        char *encoded = curl_easy_escape(curl, guid, 0);
        if (!encoded)
            return ERR_CURL;
        *url = curl_maprintf(POD_WORKFLOWS_URL "/%s", encoded);
        curl_free(encoded);
    } else {
        *url = curl_maprintf("%s", POD_WORKFLOWS_URL);
    }
    return *url ? 0 : ERR_CURL;
}

static int pod_workflow_request(enum PodWorkflowAuth auth, enum ReqType method, const char *url,
                                const char *body, enum json_type data_type)
{
    enum response_format format = method == REQ_DELETE ? STRICT_2XX_JSON_OR_EMPTY : STRICT_2XX_JSON;
    int result = auth == POD_WORKFLOW_BEARER ? bearer_request_format(method, url, body, true, format) :
                                              request_json_url(method, url, body, format, true);
    if (result)
        return result;
    json_object *reply = getJSONResponse(), *field = NULL;
    const char *message = NULL;
    if (method == REQ_DELETE) {
        if (!reply && !*getRawResponse())
            return 0;
        if (!json_object_is_type(reply, json_type_object) ||
            (json_object_object_get_ex(reply, "status", &field) && !json_object_is_type(field, json_type_boolean)))
            message = "Expected a workflow deletion acknowledgement";
    } else if (!json_object_object_get_ex(reply, "data", &field) || !json_object_is_type(field, data_type)) {
        message = data_type == json_type_array ? "Expected a workflow collection with a data array" :
                                                "Expected a workflow response with a data object";
    }
    if (message) {
        json_object_put(current_response.m_json_resp);
        current_response.m_json_resp = NULL;
        setCurrentResponse(ERR_JSON, message, strlen(message));
        return ERR_JSON;
    }
    return 0;
}

int list_pod_workflows_v5(enum PodWorkflowAuth auth, const struct PodWorkflowListQuery *query)
{
    if (query && (query->per_page < 0 || (query->order_by_count && !query->order_by)))
        return ERR_PARAM;
    char *url;
    int result = pod_workflow_url(auth, NULL, &url);
    if (result)
        return result;
    struct byte_buffer ordered = {0};
    if (query) {
        char per_page[sizeof(int) * CHAR_BIT + 1];
        if (query->per_page)
            snprintf(per_page, sizeof(per_page), "%d", query->per_page);
        result = ERR_CURL;
        if (!append_query_filter(&url, "per_page", query->per_page ? per_page : NULL) ||
            !append_query_filter(&url, "cursor", query->cursor) ||
            !append_query_filter(&url, "search_query", query->search_query))
            goto done;
        if (query->order_by_count && !append_text(&ordered, url))
            goto done;
        char separator = strchr(url, '?') ? '&' : '?';
        for (size_t i = 0; i < query->order_by_count; ++i) {
            const struct PodWorkflowSort *sort = &query->order_by[i];
            if (str_empty(sort->field) || !sort->direction ||
                (strcmp(sort->direction, "asc") && strcmp(sort->direction, "desc"))) {
                result = ERR_PARAM;
                goto done;
            }
            if (!append_order_pair(&ordered, i, separator, sort->field, sort->direction))
                goto done;
            separator = '&';
        }
    }
    result = pod_workflow_request(auth, REQ_GET, ordered.memory ? ordered.memory : url, NULL, json_type_array);
done:
    free(ordered.memory);
    curl_free(url);
    return result;
}

static int pod_workflow_item(enum PodWorkflowAuth auth, enum ReqType method, const char *guid, const char *body)
{
    if (method != REQ_POST && (!valid_path_id(guid) || !guid[strspn(guid, " \t\r\n\v\f")]))
        return ERR_PARAM;
    if (method == REQ_POST || method == REQ_PUT) {
        int result = validate_object_body(body, NULL);
        if (result)
            return result;
    }
    char *url;
    int result = pod_workflow_url(auth, guid, &url);
    if (result)
        return result;
    result = pod_workflow_request(auth, method, url, body, json_type_object);
    curl_free(url);
    return result;
}

int get_pod_workflow_v5(enum PodWorkflowAuth auth, const char *workflow_guid)
{
    return pod_workflow_item(auth, REQ_GET, workflow_guid, NULL);
}

int create_pod_workflow_v5(enum PodWorkflowAuth auth, const char *json_body)
{
    return pod_workflow_item(auth, REQ_POST, NULL, json_body);
}

int update_pod_workflow_v5(enum PodWorkflowAuth auth, const char *workflow_guid, const char *json_body)
{
    return pod_workflow_item(auth, REQ_PUT, workflow_guid, json_body);
}

int delete_pod_workflow_v5(enum PodWorkflowAuth auth, const char *workflow_guid)
{
    return pod_workflow_item(auth, REQ_DELETE, workflow_guid, auth == POD_WORKFLOW_BEARER ? "{}" : NULL);
}

#define LOCATION_TYPES_V5_URL "https://wh.route4me.com/modules/api/v5.0/address-book/locations/types"

int create_location_type_v5(const char *json_body)
{
    return request_v5_json_body(REQ_POST, LOCATION_TYPES_V5_URL, json_body);
}

static int location_type_request(enum ReqType method, const char *url, const char *body, bool collection)
{
    int result = bearer_request_format(method, url, body, true, STRICT_2XX_JSON);
    if (result)
        return result;
    json_object *reply = getJSONResponse();
    json_object *field = NULL;
    const char *message = NULL;
    if (!json_object_is_type(reply, json_type_object))
        message = "Expected a location type response object";
    else if (collection && (!json_object_object_get_ex(reply, "data", &field) || !json_object_is_type(field, json_type_array)))
        message = "Expected a location type collection with a data array";
    else if (method == REQ_DELETE && (!json_object_object_get_ex(reply, "status", &field) || !json_object_is_type(field, json_type_boolean)))
        message = "Expected a boolean location type deletion status";
    if (message) {
        json_object_put(current_response.m_json_resp);
        current_response.m_json_resp = NULL;
        setCurrentResponse(ERR_JSON, message, strlen(message));
        return ERR_JSON;
    }
    return 0;
}

static int location_type_item(enum ReqType method, const char *id, const char *body)
{
    if (!valid_path_id(id) || !id[strspn(id, " \t\r\n\v\f")])
        return ERR_PARAM;
    char *encoded = curl_easy_escape(curl, id, 0);
    if (!encoded)
        return ERR_CURL;
    char *url = curl_maprintf(LOCATION_TYPES_V5_URL "/%s", encoded);
    curl_free(encoded);
    if (!url)
        return ERR_CURL;
    int result = location_type_request(method, url, body, false);
    curl_free(url);
    return result;
}

int list_location_types_v5(void)
{
    return location_type_request(REQ_GET, LOCATION_TYPES_V5_URL, NULL, true);
}

int get_location_type_v5(const char *id)
{
    return location_type_item(REQ_GET, id, NULL);
}

int update_location_type_v5(const char *id, const char *json_body)
{
    int result = validate_object_body(json_body, "name");
    if (result)
        return result;
    return location_type_item(REQ_PUT, id, json_body);
}

int delete_location_type_v5(const char *id)
{
    return location_type_item(REQ_DELETE, id, "{}");
}

/* ADDRESS BOOK */
#define V5_ADDRESSES_URL "https://wh.route4me.com/modules/api/v5.0/address-book/addresses"
#define V5_LOCATIONS_URL "https://wh.route4me.com/modules/api/v5.0/address-book/locations"

enum location_reply { LOCATION_VIEW, LOCATION_COLUMNS, LOCATION_EXPORT_STATUS };

static int post_location_query(const char *url, const char *json_body, enum location_reply expected)
{
    int result = validate_object_body(json_body, NULL);
    if (result)
        return result;
    enum response_format format = expected == LOCATION_EXPORT_STATUS ? STRICT_2XX_JSON_OR_EMPTY : STRICT_2XX_JSON;
    result = bearer_request_format(REQ_POST, url, json_body, true, format);
    if (result)
        return result;
    if (expected == LOCATION_EXPORT_STATUS && !*getRawResponse())
        return 0;

    json_object *reply = getJSONResponse();
    json_object *status = NULL;
    const char *message = NULL;
    if (expected == LOCATION_COLUMNS) {
        if (!json_object_is_type(reply, json_type_array))
            message = "Expected an array of location export columns";
    } else if (!json_object_is_type(reply, json_type_object)) {
        message = "Expected a location response object";
    } else if (expected == LOCATION_EXPORT_STATUS && json_object_object_get_ex(reply, "status", &status) &&
               status && !json_object_is_type(status, json_type_boolean)) {
        message = "Expected a boolean location export status";
    }
    if (message) {
        json_object_put(current_response.m_json_resp);
        current_response.m_json_resp = NULL;
        setCurrentResponse(ERR_JSON, message, strlen(message));
        return ERR_JSON;
    }
    return 0;
}

int get_locations_combined_v5(const char *json_body)
{
    return post_location_query(V5_LOCATIONS_URL "/list/combined", json_body, LOCATION_VIEW);
}

int list_locations_v5(const char *json_body)
{
    return post_location_query(V5_LOCATIONS_URL "/list", json_body, LOCATION_VIEW);
}

int get_locations_clustering_v5(const char *json_body)
{
    return post_location_query(V5_LOCATIONS_URL "/clustering", json_body, LOCATION_VIEW);
}

int get_locations_heatmap_v5(const char *json_body)
{
    return post_location_query(V5_LOCATIONS_URL "/heatmap", json_body, LOCATION_VIEW);
}

int get_locations_territories_v5(const char *json_body)
{
    return post_location_query(V5_LOCATIONS_URL "/territories", json_body, LOCATION_VIEW);
}

int get_locations_export_columns_v5(const char *json_body)
{
    return post_location_query(V5_LOCATIONS_URL "/export/columns", json_body, LOCATION_COLUMNS);
}

int export_locations_v5(const char *json_body)
{
    return post_location_query(V5_LOCATIONS_URL "/export", json_body, LOCATION_EXPORT_STATUS);
}

int batch_create_address_book_contacts_v5(const char *json_body)
{
    if (str_empty(json_body))
        return ERR_PARAM;
    return request_with_api_key(REQ_POST, V5_ADDRESSES_URL "/batch-create", NULL, "?", json_body);
}

int batch_update_address_book_contacts_v5(const char *json_body)
{
    if (str_empty(json_body))
        return ERR_PARAM;
    return request_with_api_key(REQ_PUT, V5_ADDRESSES_URL "/batch-update", NULL, "?", json_body);
}

int add_address_book_contact_v5(const char *json_body)
{
    return request_v5_json_body(REQ_POST, V5_ADDRESSES_URL, json_body);
}

int update_address_book_contact_v5(int64_t address_id, const char *json_body)
{
    if (address_id <= 0)
        return ERR_PARAM;
    char endpoint[sizeof(V5_ADDRESSES_URL "/") + sizeof(address_id) * CHAR_BIT];
    snprintf(endpoint, sizeof(endpoint), V5_ADDRESSES_URL "/%" PRId64, address_id);
    return request_v5_json_body(REQ_PUT, endpoint, json_body);
}

enum { CONTACT_BATCH_MAX_IN_FLIGHT = 32 };

struct contact_batch {
    CURL *easy;
    bool attached;
    json_object *body;
    struct byte_buffer reply;
    size_t start;
    size_t count;
};

static void release_contact_batch(struct contact_batch *batch)
{
    if (batch->easy)
        curl_easy_cleanup(batch->easy);
    json_object_put(batch->body);
    free(batch->reply.memory);
    *batch = (struct contact_batch){0};
}

static bool start_contact_batch(struct contact_batch *batch, CURLM *multi, const char *url,
                                struct curl_slist *headers, const json_object *ids,
                                size_t start, size_t count)
{
    batch->start = start;
    batch->count = count;
    batch->body = json_object_new_object();
    batch->easy = curl_easy_init();
    if (!batch->body || !batch->easy)
        return false;
    json_object *items = json_object_new_array();
    if (!items || json_object_object_add(batch->body, "address_ids", items)) {
        json_object_put(items);
        return false;
    }
    for (size_t i = 0; i < count; ++i) {
        json_object *id = json_object_get(json_object_array_get_idx(ids, start + i));
        if (json_object_array_add(items, id)) {
            json_object_put(id);
            return false;
        }
    }
    const char *body = json_object_to_json_string_ext(batch->body, JSON_C_TO_STRING_PLAIN);
    CURL *easy = batch->easy;
    if (!body || curl_easy_setopt(easy, CURLOPT_URL, url) != CURLE_OK ||
        curl_easy_setopt(easy, CURLOPT_CUSTOMREQUEST, "DELETE") != CURLE_OK ||
        curl_easy_setopt(easy, CURLOPT_HTTPHEADER, headers) != CURLE_OK ||
        curl_easy_setopt(easy, CURLOPT_POSTFIELDS, body) != CURLE_OK ||
        curl_easy_setopt(easy, CURLOPT_WRITEFUNCTION, read_http_resp) != CURLE_OK ||
        curl_easy_setopt(easy, CURLOPT_WRITEDATA, &batch->reply) != CURLE_OK ||
        curl_easy_setopt(easy, CURLOPT_PRIVATE, batch) != CURLE_OK ||
        curl_easy_setopt(easy, CURLOPT_USERAGENT, "libcurl-agent/1.0") != CURLE_OK ||
        (verbose && curl_easy_setopt(easy, CURLOPT_VERBOSE, 1L) != CURLE_OK) ||
        curl_multi_add_handle(multi, easy) != CURLM_OK)
        return false;
    batch->attached = true;
    return true;
}

static int contact_batch_result(const struct contact_batch *batch, CURLcode transfer)
{
    long http_status = 0;
    if (transfer != CURLE_OK ||
        curl_easy_getinfo(batch->easy, CURLINFO_RESPONSE_CODE, &http_status) != CURLE_OK || http_status != 200)
        return ERR_CURL_RESP;
    if (!batch->reply.size || batch->reply.size >= INT_MAX)
        return ERR_JSON;

    struct json_tokener *tokener = json_tokener_new();
    if (!tokener)
        return ERR_CURL;
    json_tokener_set_flags(tokener, JSON_TOKENER_STRICT);
    json_object *reply = json_tokener_parse_ex(tokener, batch->reply.memory, (int)batch->reply.size + 1);
    json_object *status;
    int result = ERR_JSON;
    if (json_tokener_get_error(tokener) == json_tokener_success &&
        json_tokener_get_parse_end(tokener) >= batch->reply.size &&
        json_object_object_get_ex(reply, "status", &status) && json_object_is_type(status, json_type_boolean))
        result = json_object_get_boolean(status) ? 0 : ERR_API;
    json_object_put(reply);
    json_tokener_free(tokener);
    return result;
}

static int run_contact_batches(CURLM *multi, struct contact_batch *slots, size_t limit,
                               const char *url, struct curl_slist *headers, const json_object *ids,
                               size_t batch_size, size_t *confirmed)
{
    const size_t total = json_object_array_length(ids);
    size_t next = 0, active = 0, first_failure = total;
    int result = 0;
    while (next < total || active) {
        for (size_t i = 0; i < limit && next < total; ++i) {
            if (slots[i].easy)
                continue;
            size_t count = total - next < batch_size ? total - next : batch_size;
            if (!start_contact_batch(&slots[i], multi, url, headers, ids, next, count))
                return ERR_CURL;
            next += count;
            ++active;
        }

        int running;
        if (curl_multi_perform(multi, &running) != CURLM_OK)
            return ERR_CURL;
        int queued;
        CURLMsg *message;
        while ((message = curl_multi_info_read(multi, &queued))) {
            if (message->msg != CURLMSG_DONE)
                continue;
            char *private_data = NULL;
            if (curl_easy_getinfo(message->easy_handle, CURLINFO_PRIVATE, &private_data) != CURLE_OK || !private_data)
                return ERR_CURL;
            struct contact_batch *batch = (struct contact_batch *)private_data;
            int status = contact_batch_result(batch, message->data.result);
            if (status == 0)
                *confirmed += batch->count;
            else if (batch->start < first_failure) {
                first_failure = batch->start;
                result = status;
            }
            if (curl_multi_remove_handle(multi, batch->easy) != CURLM_OK)
                return ERR_CURL;
            release_contact_batch(batch);
            --active;
        }
        /* Fill newly available slots before waiting on outstanding transfers. */
        if (active && (next == total || active == limit) &&
            curl_multi_poll(multi, NULL, 0, 1000, NULL) != CURLM_OK)
            return ERR_CURL;
    }
    return result;
}

int fast_remove_address_book_contacts_v5(const json_object *address_ids, size_t batch_size,
                                         size_t max_in_flight, size_t *confirmed)
{
    if (!confirmed)
        return ERR_PARAM;
    *confirmed = 0;
    if (!json_object_is_type(address_ids, json_type_array) || max_in_flight > CONTACT_BATCH_MAX_IN_FLIGHT)
        return ERR_PARAM;
    size_t total = json_object_array_length(address_ids);
    for (size_t i = 0; i < total; ++i) {
        json_object *id = json_object_array_get_idx(address_ids, i);
        if (!json_object_is_type(id, json_type_int) || json_object_get_int64(id) <= 0 ||
            json_object_get_uint64(id) > INT64_MAX)
            return ERR_PARAM;
    }
    if (!total)
        return 0;
    if (!batch_size)
        batch_size = 300;
    if (!max_in_flight)
        max_in_flight = 4;

    struct contact_batch slots[CONTACT_BATCH_MAX_IN_FLIGHT] = {0};
    char *url = url_with_api_key(V5_ADDRESSES_URL "/delete", NULL, "?");
    struct curl_slist *headers = curl_slist_append(NULL, "Content-Type: application/json");
    CURLM *multi = curl_multi_init();
    int result = ERR_CURL;
    if (url && headers && multi)
        result = run_contact_batches(multi, slots, max_in_flight, url, headers, address_ids, batch_size, confirmed);

    /* A setup or multi error may leave active transfers and a partially configured slot. */
    if (multi) {
        for (size_t i = 0; i < max_in_flight; ++i) {
            if (slots[i].attached)
                curl_multi_remove_handle(multi, slots[i].easy);
        }
        curl_multi_cleanup(multi);
    }
    for (size_t i = 0; i < max_in_flight; ++i)
        release_contact_batch(&slots[i]);
    curl_slist_free_all(headers);
    curl_free(url);
    return result;
}

int remove_address_book_contacts_by_areas_v5(const char *json_body)
{
    return request_v5_json_body(REQ_DELETE, V5_ADDRESSES_URL "/delete-by-areas", json_body);
}

int export_address_book_by_area_ids_v5(const char *json_body)
{
    return request_v5_json_body(REQ_POST, V5_ADDRESSES_URL "/export-by-area-ids", json_body);
}

int export_address_book_by_areas_v5(const char *json_body)
{
    return request_v5_json_body(REQ_POST, V5_ADDRESSES_URL "/export-by-areas", json_body);
}

int get_address_book_depots_v5(void)
{
    return request_with_api_key(REQ_GET, V5_ADDRESSES_URL "/depots", NULL, "?", NULL);
}

int get_address_book_index_v5(const struct AddressBookIndexQuery *query)
{
    const char *endpoint = V5_ADDRESSES_URL "/index/all";
    if (!query)
        return request_with_api_key(REQ_GET, endpoint, NULL, "?", NULL);
    if ((query->offset && *query->offset < 0) || (query->limit && *query->limit < 0))
        return ERR_PARAM;

    char *url = url_with_api_key(endpoint, NULL, "?");
    if (!url)
        return ERR_CURL;
    char offset[sizeof(int) * CHAR_BIT + 1], limit[sizeof(int) * CHAR_BIT + 1];
    if (query->offset)
        snprintf(offset, sizeof(offset), "%d", *query->offset);
    if (query->limit)
        snprintf(limit, sizeof(limit), "%d", *query->limit);
    int result = ERR_CURL;
    if (append_query_filter(&url, "offset", query->offset ? offset : NULL) &&
        append_query_filter(&url, "limit", query->limit ? limit : NULL) &&
        append_query_filter(&url, "display", query->display) &&
        append_query_filter(&url, "fields", query->fields) &&
        append_query_filter(&url, "query", query->query))
        result = transfer_request(REQ_GET, url, NULL, NULL, NULL, STRICT_JSON);
    curl_free(url);
    return result;
}

int get_address_book_page_v5(const struct AddressBookPageQuery *query)
{
    const char *endpoint = V5_ADDRESSES_URL "/index/pagination";
    if (!query)
        return get_with_filters(endpoint, NULL, 0, true);
    char page[sizeof(uint32_t) * CHAR_BIT + 1], per_page[sizeof(uint32_t) * CHAR_BIT + 1];
    if (query->page)
        snprintf(page, sizeof(page), "%" PRIu32, *query->page);
    if (query->per_page)
        snprintf(per_page, sizeof(per_page), "%" PRIu32, *query->per_page);
    const struct query_filter filters[] = {
        {"page", query->page ? page : NULL}, {"per_page", query->per_page ? per_page : NULL},
        {"display", query->display}, {"fields", query->fields}, {"query", query->query}
    };
    return get_with_filters(endpoint, filters, sizeof(filters) / sizeof(filters[0]), true);
}

int search_address_book_index_v5(const char *json_body)
{
    return request_v5_json_body(REQ_POST, V5_ADDRESSES_URL "/index/all", json_body);
}

int search_address_book_page_v5(const char *json_body)
{
    return request_v5_json_body(REQ_POST, V5_ADDRESSES_URL "/index/pagination", json_body);
}

int get_address_book_contacts_by_ids_v5(const char *json_body)
{
    return request_v5_json_body(REQ_POST, V5_ADDRESSES_URL "/show", json_body);
}

int get_address_book_contact_v5(int64_t address_id)
{
    if (!*m_key || address_id <= 0)
        return ERR_PARAM;
    char id[sizeof("9223372036854775807")];
    snprintf(id, sizeof(id), "%" PRId64, address_id);
    char *url = url_with_api_key(V5_ADDRESSES_URL "/show?address_id=", id, "&");
    int result = request_json_url(REQ_GET, url, NULL, STRICT_200_JSON, true);
    curl_free(url);
    if (result || json_object_is_type(getJSONResponse(), json_type_object))
        return result;
    json_object_put(current_response.m_json_resp);
    current_response.m_json_resp = NULL;
    const char message[] = "Expected an address book contact object";
    setCurrentResponse(ERR_JSON, message, sizeof(message) - 1);
    return ERR_JSON;
}

int get_address_book_contacts_by_ids_bearer_v5(const char *json_body)
{
    if (str_empty(json_body))
        return ERR_PARAM;
    return route_bearer_request(REQ_POST, V5_ADDRESSES_URL "/show", json_body, true);
}

int save_geocoded_addresses(const char *optimization_problem_id)
{
    if (str_empty(optimization_problem_id))
        return ERR_PARAM;
    json_object *request_body = json_object_new_object();
    if (!request_body)
        return ERR_CURL;
    int result = ERR_CURL;
    if (add_json_member(request_body, "optimization_problem_id", json_object_new_string(optimization_problem_id))) {
        const char *body = json_object_to_json_string_ext(request_body, JSON_C_TO_STRING_PLAIN);
        if (body)
            result = request_with_api_key(REQ_POST, "https://api.route4me.com/api/address_book/save_geocoded.php",
                                          NULL, "?", body);
    }
    json_object_put(request_body);
    return result;
}

int get_address_custom_fields_v5(void)
{
    return request_with_api_key(REQ_GET, V5_ADDRESSES_URL "/custom-fields", NULL, "?", NULL);
}

int get_address_job_result_v5(const char *job_id)
{
    if (!valid_path_id(job_id))
        return ERR_PARAM;
    return request_with_api_key(REQ_GET, V5_ADDRESSES_URL "/job-tracker/result/", job_id, "?", NULL);
}

static int finish_address_job(int result, long *http_status, bool allow_empty_204)
{
    /* Only these outcomes followed a completed transfer. Setup errors may leave
     * the previous transfer's status on the shared handle. */
    if (result != 0 && result != ERR_CURL_EMPTY && result != ERR_JSON)
        return result;
    long code = 0;
    if (curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &code) != CURLE_OK || code == 0)
        return ERR_CURL_RESP;
    if (http_status)
        *http_status = code;
    if (code < 200 || code >= 300) {
        const char message[] = "Address book job returned an unsuccessful HTTP status";
        setCurrentResponse(ERR_CURL_RESP, message, sizeof(message) - 1);
        return ERR_CURL_RESP;
    }
    if (result == ERR_CURL_EMPTY && (code == 202 || (allow_empty_204 && code == 204))) {
        cleanCurrentResponse();
        current_response.m_raw_resp = calloc(1, 1);
        return current_response.m_raw_resp ? 0 : ERR_CURL;
    }
    return result;
}

static int read_address_job(enum AddressJobAuth auth, const char *prefix, const char *job_id, long *http_status)
{
    if (http_status)
        *http_status = 0;
    if (!valid_path_id(job_id) || (auth != ADDRESS_JOB_QUERY_KEY && auth != ADDRESS_JOB_BEARER))
        return ERR_PARAM;

    char *url;
    if (auth == ADDRESS_JOB_BEARER) {
        char *id = curl_easy_escape(curl, job_id, 0);
        url = id ? curl_maprintf("%s%s", prefix, id) : NULL;
        curl_free(id);
    } else {
        url = url_with_api_key(prefix, job_id, "?");
    }
    if (!url)
        return ERR_CURL;

    cleanCurrentResponse();
    int result = auth == ADDRESS_JOB_BEARER ? route_bearer_request(REQ_GET, url, NULL, true) :
                                              request_json_url(REQ_GET, url, NULL, STRICT_JSON, true);
    curl_free(url);
    return finish_address_job(result, http_status, true);
}

int submit_address_book_job_v5(enum AddressBookJobOperation operation, enum AddressJobAuth auth,
                               const char *json_body, struct AddressBookJobResult *job)
{
    if (!job)
        return ERR_PARAM;
    *job = (struct AddressBookJobResult){0};
    if (str_empty(json_body) || (auth != ADDRESS_JOB_QUERY_KEY && auth != ADDRESS_JOB_BEARER))
        return ERR_PARAM;

    const char *endpoint;
    enum ReqType method = REQ_POST;
    switch (operation) {
        case ADDRESS_BOOK_EXPORT_IDS: endpoint = V5_ADDRESSES_URL "/export"; break;
        case ADDRESS_BOOK_EXPORT_AREA_IDS: endpoint = V5_ADDRESSES_URL "/export-by-area-ids"; break;
        case ADDRESS_BOOK_EXPORT_AREAS: endpoint = V5_ADDRESSES_URL "/export-by-areas"; break;
        case ADDRESS_BOOK_UPDATE_AREAS:
            endpoint = V5_ADDRESSES_URL "/update-by-areas";
            method = REQ_PUT;
            break;
        default: return ERR_PARAM;
    }

    cleanCurrentResponse();
    int result;
    if (auth == ADDRESS_JOB_BEARER) {
        result = bearer_request_format(method, endpoint, json_body, true, ADDRESS_JOB_SUBMISSION);
    } else {
        char *url = url_with_api_key(endpoint, NULL, "?");
        result = request_json_url(method, url, json_body, ADDRESS_JOB_SUBMISSION, true);
        curl_free(url);
    }
    result = finish_address_job(result, &job->http_status, false);
    if (job->http_status < 200 || job->http_status >= 300)
        return result;

    struct curl_header *header = NULL;
    CURLHcode found = curl_easy_header(curl, "Location", 0, CURLH_HEADER, -1, &header);
    if (found == CURLHE_OK)
        job->location = header->value;
    else if (found != CURLHE_MISSING && found != CURLHE_NOHEADERS && !result)
        return ERR_CURL;
    return result;
}

int get_address_job_status_v5(enum AddressJobAuth auth, const char *job_id, long *http_status)
{
    return read_address_job(auth, V5_ADDRESSES_URL "/job-tracker/status/", job_id, http_status);
}

int get_address_job_result_with_status_v5(enum AddressJobAuth auth, const char *job_id, long *http_status)
{
    return read_address_job(auth, V5_ADDRESSES_URL "/job-tracker/result/", job_id, http_status);
}

int get_address_clusters_v5(const char *display, const char *query)
{
    char *url = url_with_api_key(V5_ADDRESSES_URL "/index/clustering", NULL, "?");
    if (!url)
        return ERR_CURL;
    int result = ERR_CURL;
    if (append_query_filter(&url, "display", display) && append_query_filter(&url, "query", query))
        result = transfer_request(REQ_GET, url, NULL, NULL, NULL, STRICT_JSON);
    curl_free(url);
    return result;
}

int query_address_clusters_v5(const char *json_body)
{
    if (str_empty(json_body))
        return ERR_PARAM;
    return request_with_api_key(REQ_POST, V5_ADDRESSES_URL "/index/clustering", NULL, "?", json_body);
}

#define ADDRESS_BOOK_GROUP_URL "https://api.route4me.com/api.v4/address_book_group.php"

#define V5_ADDRESS_BOOK_GROUPS_URL "https://wh.route4me.com/modules/api/v5.0/address-book/groups"

int list_address_book_groups_v5(void)
{
    return request_with_api_key(REQ_GET, V5_ADDRESS_BOOK_GROUPS_URL, NULL, "?", NULL);
}

int filter_addresses_by_group_rules_v5(const char *json_body)
{
    return request_v5_json_body(REQ_POST, V5_ADDRESS_BOOK_GROUPS_URL "/filter/all", json_body);
}

int list_address_book_groups(const struct Limit *page)
{
    if (!page)
        return request_with_api_key(REQ_GET, ADDRESS_BOOK_GROUP_URL, NULL, "?", NULL);
    if (page->offset < 0 || page->limit <= 0)
        return ERR_PARAM;

    char *prefix = curl_maprintf(ADDRESS_BOOK_GROUP_URL "?offset=%d&limit=%d",
                                 page->offset, page->limit);
    if (!prefix)
        return ERR_CURL;
    int result = request_with_api_key(REQ_GET, prefix, NULL, "&", NULL);
    curl_free(prefix);
    return result;
}

int get_address_book_group(const char *group_id)
{
    if (str_empty(group_id))
        return ERR_PARAM;
    return request_with_api_key(REQ_GET, ADDRESS_BOOK_GROUP_URL "?group_id=", group_id, "&", NULL);
}

int search_address_book_group_contacts(const char *json_body)
{
    if (str_empty(json_body))
        return ERR_PARAM;
    return request_with_api_key(REQ_POST, "https://api.route4me.com/api/address_book/get_search_group_addresses.php",
                                NULL, "?", json_body);
}

int search_address_book_groups_v4(const char *json_body, const char *app_version)
{
    if (str_empty(json_body) || (app_version && !*app_version))
        return ERR_PARAM;
    char *url = url_with_api_key("https://api.route4me.com/api.v4/address_book.php", NULL, "?");
    if (!url)
        return ERR_CURL;
    int result = ERR_CURL;
    if (!app_version)
        result = transfer_request(REQ_POST, url, json_body, NULL, NULL, GROUP_SEARCH_RESPONSE);
    else if (append_query_filter(&url, "app_version", app_version))
        result = request_json_url(REQ_POST, url, json_body, GROUP_SEARCH_RESPONSE, false);
    curl_free(url);
    json_object *errors = NULL;
    if (!result && json_object_object_get_ex(getJSONResponse(), "errors", &errors) && errors) {
        const char message[] = "Address book group search returned errors";
        setCurrentResponse(ERR_API, message, sizeof(message) - 1);
        result = ERR_API;
    }
    return result;
}

int create_address_book_group(const char *json_body)
{
    if (str_empty(json_body))
        return ERR_PARAM;
    return request_with_api_key(REQ_POST, ADDRESS_BOOK_GROUP_URL, NULL, "?", json_body);
}

int update_address_book_group(const char *json_body)
{
    if (str_empty(json_body))
        return ERR_PARAM;
    return request_with_api_key(REQ_PUT, ADDRESS_BOOK_GROUP_URL, NULL, "?", json_body);
}

int remove_address_book_group(const char *group_id)
{
    if (str_empty(group_id))
        return ERR_PARAM;
    json_object *body = json_object_new_object();
    if (!body)
        return ERR_CURL;

    int result = ERR_CURL;
    if (add_json_member(body, "group_id", json_object_new_string(group_id))) {
        const char *payload = json_payload(body);
        if (payload)
            result = request_with_api_key(REQ_DELETE, ADDRESS_BOOK_GROUP_URL, NULL, "?", payload);
    }
    json_object_put(body);
    return result;
}

#define CONTACTS_V4_URL "https://www.route4me.com/api.v4/address_book.php"

/* V4 callers could supply form-encoded query values before these helpers
 * accepted plain text. Retain existing %HH escapes and '+' as a form space. */
static char *escape_v4_contact_filter(const char *value)
{
    char *encoded = curl_easy_escape(curl, value, 0);
    if (!encoded)
        return NULL;
    char *dst = encoded, *src = encoded;
    while (*src) {
        if (!strncmp(src, "%25", 3) && isxdigit((unsigned char)src[3]) && isxdigit((unsigned char)src[4])) {
            *dst++ = '%';
            src += 3;
            *dst++ = *src++;
            *dst++ = *src++;
        } else if (!strncmp(src, "%2B", 3)) {
            *dst++ = '+';
            src += 3;
        } else {
            *dst++ = *src++;
        }
    }
    *dst = '\0';
    return encoded;
}

static int request_v4_contact(enum ReqType method, const char *id, const char *body)
{
    char *base = url_with_api_key(CONTACTS_V4_URL, NULL, "?");
    if (!base)
        return ERR_CURL;
    char *url = base;
    if (id) {
        char *encoded = escape_v4_contact_filter(id);
        url = encoded ? curl_maprintf("%s&address_id=%s", base, encoded) : NULL;
        curl_free(encoded);
        curl_free(base);
    }
    int result = url ? transfer_request(method, url, body, NULL, NULL, LEGACY_JSON) : ERR_CURL;
    curl_free(url);
    return result;
}

int add_address_book_contact(const char *json_body)
{
    return request_v4_contact(REQ_POST, NULL, json_body);
}

int add_address_book_contact_for_member_v4(int64_t member_id, const char *json_body)
{
    if (member_id <= 0 || str_empty(json_body))
        return ERR_PARAM;
    char member[sizeof(member_id) * CHAR_BIT + 1];
    snprintf(member, sizeof(member), "%" PRId64, member_id);
    return request_with_api_key(REQ_POST, "https://api.route4me.com/api.v4/address_book.php?member_id=",
                                member, "&", json_body);
}

int get_address_book_by_text(const char *text, const struct Limit* pLimit)
{
    if (!text)
        return ERR_PARAM;
    char *url = url_with_api_key(CONTACTS_V4_URL, NULL, "?");
    char *escaped = escape_v4_contact_filter(text);
    char *query = NULL;
    if (url && escaped) {
        if (pLimit)
            query = curl_maprintf("%s&limit=%d&offset=%d&query=%s", url, pLimit->limit, pLimit->offset, escaped);
        else
            query = curl_maprintf("%s&query=%s", url, escaped);
    }
    curl_free(escaped);
    curl_free(url);
    if (!query)
        return ERR_CURL;
    int result = transfer_request(REQ_GET, query, NULL, NULL, NULL, LEGACY_JSON);
    curl_free(query);
    return result;
}

int get_address_book_contacts(const char *id)
{
    return !id ? ERR_PARAM : request_v4_contact(REQ_GET, id, NULL);
}

int get_all_address_book_contacts(const struct Limit *pLimit)
{
    json_object *props = json_object_new_object();
    if (!props)
        return ERR_CURL;
    int result = ERR_CURL;
    if (!add_json_member(props, "api_key", json_object_new_string(m_key)))
        goto done;
    if (pLimit && (!add_json_member(props, "limit", json_object_new_int(pLimit->limit)) ||
                   !add_json_member(props, "offset", json_object_new_int(pLimit->offset))))
        goto done;
    result = request(REQ_GET, ADDRESS_BOOK_HOST, props, NULL, NULL);
done:
    json_object_put(props);
    return result;
}

enum { query_int_capacity = sizeof(int) * CHAR_BIT + 1 };

static const char *optional_query_int(const int *value, char buffer[query_int_capacity])
{
    if (!value)
        return NULL;
    snprintf(buffer, query_int_capacity, "%d", *value);
    return buffer;
}

#define CUSTOMERS_V5_URL "https://wh.route4me.com/modules/api/v5.0/customers"

int list_customers_v5(const char *json_body)
{
    if (str_empty(json_body))
        return ERR_PARAM;
    return route_bearer_request(REQ_POST, CUSTOMERS_V5_URL "/list", json_body, true);
}

static int customer_item_request(enum ReqType method, const char *customer_id, const char *body)
{
    if (!valid_path_id(customer_id))
        return ERR_PARAM;
    char *id = curl_easy_escape(curl, customer_id, 0);
    if (!id)
        return ERR_CURL;
    char *url = method == REQ_PUT ? curl_maprintf(CUSTOMERS_V5_URL "/%s?customer_id=%s", id, id)
                                  : curl_maprintf(CUSTOMERS_V5_URL "/%s", id);
    curl_free(id);
    if (!url)
        return ERR_CURL;
    int result = bearer_request_format(method, url, body, true, CUSTOMER_RESPONSE);
    curl_free(url);
    return result;
}

int create_customer_v5(const char *json_body)
{
    int result = validate_object_body(json_body, NULL);
    if (result)
        return result;
    return bearer_request_format(REQ_POST, CUSTOMERS_V5_URL, json_body, true, CUSTOMER_RESPONSE);
}

int get_customer_v5(const char *customer_id)
{
    return customer_item_request(REQ_GET, customer_id, NULL);
}

int update_customer_v5(const char *customer_id, const char *json_body)
{
    int result = validate_object_body(json_body, NULL);
    if (result)
        return result;
    return customer_item_request(REQ_PUT, customer_id, json_body);
}

int delete_customer_v5(const char *customer_id)
{
    return customer_item_request(REQ_DELETE, customer_id, "{}");
}

static const char *nonzero_customer_number(uint64_t value, char *text, size_t size)
{
    if (!value)
        return NULL;
    snprintf(text, size, "%" PRIu64, value);
    return text;
}

int list_customer_contacts_v4(const struct CustomerContactQueryV4 *query)
{
    const struct CustomerContactQueryV4 empty = {0};
    if (!query)
        query = &empty;
    char limit[sizeof(uint64_t) * CHAR_BIT + 1], offset[sizeof(limit)], start[sizeof(limit)];
    const struct query_filter filters[] = {
        {"format", "json"},
        {"address_id", str_empty(query->address_ids) ? NULL : query->address_ids},
        {"limit", nonzero_customer_number(query->limit, limit, sizeof(limit))},
        {"offset", nonzero_customer_number(query->offset, offset, sizeof(offset))},
        {"start", nonzero_customer_number(query->start, start, sizeof(start))},
        {"query", str_empty(query->query) ? NULL : query->query},
        {"fields", str_empty(query->fields) ? NULL : query->fields},
        {"display", str_empty(query->display) ? NULL : query->display}
    };
    return get_with_filters("https://www.route4me.com/api.v4/address_book.php", filters,
                            sizeof(filters) / sizeof(filters[0]), false);
}

int get_address_book_locations_v4(const struct AddressBookLocationQuery *query)
{
    const char *endpoint = "https://www.route4me.com/api.v4/address_book.php";
    if (!query)
        return get_with_filters(endpoint, NULL, 0, false);
    if ((query->offset && *query->offset < 0) || (query->limit && *query->limit < 0))
        return ERR_PARAM;

    char offset[query_int_capacity], limit[query_int_capacity];
    char start[query_int_capacity], end[query_int_capacity];
    const struct query_filter filters[] = {
        {"address_id", query->address_ids},
        {"offset", optional_query_int(query->offset, offset)},
        {"limit", optional_query_int(query->limit, limit)},
        {"fields", query->fields}, {"display", query->display}, {"query", query->query},
        {"start", optional_query_int(query->start, start)},
        {"end", optional_query_int(query->end, end)}
    };
    return get_with_filters(endpoint, filters, sizeof(filters) / sizeof(filters[0]), false);
}

int update_address_book_contact(const char *id, const char *json_body)
{
    if (id)
        return request_v4_contact(REQ_PUT, id, json_body);
    json_object *contact = NULL, *identifier = NULL;
    int result = parse_object_body(json_body, &contact);
    if (result)
        return result;
    bool valid = json_object_object_get_ex(contact, "address_id", &identifier) &&
                 ((json_object_is_type(identifier, json_type_int) && json_object_get_int64(identifier) > 0) ||
                  (json_object_is_type(identifier, json_type_string) && json_object_get_string_len(identifier) > 0));
    json_object_put(contact);
    if (!valid || !*m_key)
        return ERR_PARAM;
    return request_with_api_key_format(REQ_PUT, CONTACTS_V4_URL, NULL, "?", json_body, STRICT_2XX_JSON);
}

int remove_address_book_contacts_v4(json_object *address_ids)
{
    if (!json_object_is_type(address_ids, json_type_array))
        return ERR_PARAM;
    size_t count = json_object_array_length(address_ids);
    if (!count)
        return ERR_PARAM;
    for (size_t i = 0; i < count; ++i) {
        json_object *id = json_object_array_get_idx(address_ids, i);
        if (json_object_get_string_len(id) == 0)
            return ERR_PARAM;
    }

    json_object *body = json_object_new_object();
    if (!body)
        return ERR_CURL;
    int result = ERR_CURL;
    if (add_json_member(body, "address_ids", json_object_get(address_ids))) {
        const char *payload = json_payload(body);
        if (payload)
            result = request_with_api_key(REQ_DELETE, "https://api.route4me.com/api.v4/address_book.php",
                                          NULL, "?", payload);
    }
    json_object_put(body);
    return result;
}

int remove_address_book_contact(const char *id)
{
    return !id ? ERR_PARAM : request_v4_contact(REQ_DELETE, id, NULL);
}
