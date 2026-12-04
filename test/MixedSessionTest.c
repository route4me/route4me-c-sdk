#include <curl/curl.h>
#include <route4me.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

int mixed_active_operation = -1;
int mixed_fast;

static char keys[2][10] = {"offline-a", "offline-b"};
static const char *const urls[] = {
    "https://www.route4me.com/actions/route/share_route.php?api_key=%s&route_id=mixed&format=json",
    "https://oa.route4me.com/api/v1/vendors?api_key=%s",
    "https://wh.route4me.com/modules/api/v5.0/vehicles/unit?api_key=%s",
    "https://telematics.route4me.com/api/vendors.php?api_key=%s"
};
static char expected_url[4][160], replies[16][16];
static int key_index, active, mismatch, transfers, header_frees, form_frees, current_tag, held_tag;
static unsigned serial;
static const char *expected_body;
static json_object *held;
static CURL *session_handle;
static struct curl_slist *owned_headers;
static curl_mime *owned_form;
static struct {
    const char *url, *method, *body, *agent;
    long post;
    curl_mime *form;
    struct curl_slist *headers;
    curl_write_callback writer;
    void *context;
} wire;

void __real_curl_easy_reset(CURL *);
CURLcode __real_curl_easy_setopt(CURL *, CURLoption, ...);
void __real_curl_slist_free_all(struct curl_slist *);
void __real_curl_mime_free(curl_mime *);

void __wrap_curl_easy_reset(CURL *h)
{
    __real_curl_easy_reset(h);
    memset(&wire, 0, sizeof(wire));
}

CURLcode __wrap_curl_easy_setopt(CURL *h, CURLoption option, ...)
{
    va_list args;
    va_start(args, option);
    CURLcode result;
    switch (option) {
        case CURLOPT_URL:
            wire.url = va_arg(args, const char *);
            result = __real_curl_easy_setopt(h, option, wire.url);
            break;
        case CURLOPT_CUSTOMREQUEST:
            wire.method = va_arg(args, const char *);
            result = __real_curl_easy_setopt(h, option, wire.method);
            break;
        case CURLOPT_POSTFIELDS:
            wire.body = va_arg(args, const char *);
            result = __real_curl_easy_setopt(h, option, wire.body);
            break;
        case CURLOPT_USERAGENT:
            wire.agent = va_arg(args, const char *);
            result = __real_curl_easy_setopt(h, option, wire.agent);
            break;
        case CURLOPT_POST:
            wire.post = va_arg(args, long);
            result = __real_curl_easy_setopt(h, option, wire.post);
            break;
        case CURLOPT_MIMEPOST:
            wire.form = va_arg(args, curl_mime *);
            if (wire.form) {
                mismatch |= owned_form != NULL;
                owned_form = wire.form;
            }
            result = __real_curl_easy_setopt(h, option, wire.form);
            break;
        case CURLOPT_HTTPHEADER:
            wire.headers = va_arg(args, struct curl_slist *);
            if (wire.headers) {
                mismatch |= owned_headers != NULL;
                owned_headers = wire.headers;
            }
            result = __real_curl_easy_setopt(h, option, wire.headers);
            break;
        case CURLOPT_WRITEFUNCTION:
            wire.writer = va_arg(args, curl_write_callback);
            result = __real_curl_easy_setopt(h, option, wire.writer);
            break;
        case CURLOPT_WRITEDATA:
            wire.context = va_arg(args, void *);
            result = __real_curl_easy_setopt(h, option, wire.context);
            break;
        default:
            mismatch = 1;
            result = CURLE_UNKNOWN_OPTION;
    }
    va_end(args);
    return result;
}

void __wrap_curl_slist_free_all(struct curl_slist *list)
{
    if (list) {
        mismatch |= list != owned_headers || wire.headers != NULL;
        owned_headers = NULL;
        ++header_frees;
    }
    __real_curl_slist_free_all(list);
}

void __wrap_curl_mime_free(curl_mime *form)
{
    if (form) {
        mismatch |= form != owned_form || wire.form != NULL;
        owned_form = NULL;
        ++form_frees;
    }
    __real_curl_mime_free(form);
}

static int matches(int op)
{
    const char *header = op == 1 ? "Accept: application/json" : op == 2 ? "Content-Type: application/json" : NULL;
    if (!wire.url || strcmp(wire.url, expected_url[op]) || !wire.agent || strcmp(wire.agent, "libcurl-agent/1.0"))
        return 0;
    if (header ? (!wire.headers || !wire.headers->data || strcmp(wire.headers->data, header) || wire.headers->next)
               : wire.headers != NULL)
        return 0;
    if (wire.post != (op == 0) || (wire.form != NULL) != (op == 0))
        return 0;
    if (op == 2)
        return wire.method && !strcmp(wire.method, "PATCH") && wire.body && !strcmp(wire.body, expected_body);
    return !wire.method && !wire.body;
}

CURLcode __wrap_curl_easy_perform(CURL *h)
{
    if (!session_handle)
        session_handle = h;
    int op = mixed_active_operation;
    if (op < 0 || op > 3 || session_handle != h || !wire.writer || !wire.context)
        return CURLE_BAD_FUNCTION_ARGUMENT;
    ++transfers;
    if (!mixed_fast && !matches(op))
        mismatch = 1;
    char *reply = replies[current_tag];
    return wire.writer(reply, 1, 10, wire.context) == 10 ? CURLE_OK : CURLE_WRITE_ERROR;
}

static int has_tag(json_object *object, int tag)
{
    json_object *value;
    return object && json_object_object_get_ex(object, "tag", &value) &&
           json_object_is_type(value, json_type_int) && json_object_get_int(value) == 10 + tag;
}

int mixed_start(int key)
{
    if (active || key < 0 || key > 1 || held || owned_headers || owned_form ||
        getRawResponse() || getJSONResponse() || getErrorCode() || getErrorMessage())
        return 1;
    key_index = key;
    active = 1;
    mismatch = 0;
    serial = 0;
    session_handle = NULL;
    memset(&wire, 0, sizeof(wire));
    for (int i = 0; i < 4; ++i)
        snprintf(expected_url[i], sizeof(expected_url[i]), urls[i], keys[key]);
    for (int i = 0; i < 16; ++i)
        snprintf(replies[i], sizeof(replies[i]), "{\"tag\":%d}", 10 + i);
    init(keys[key], 0);
    return 0;
}

int mixed_request(int op, const char *json_body)
{
    if (!active || op < 0 || op > 3 || (op == 2 && !json_body))
        return 1;
    current_tag = 8 * key_index + 2 * op + (int)(serial++ % 2);
    expected_body = json_body;
    transfers = header_frees = form_frees = 0;
    mixed_active_operation = op;
    int rc;
    switch (op) {
        case 0: rc = share_routes("mixed", "team@example.invalid", "json"); break;
        case 1: rc = get_oa_vendors(); break;
        case 2: rc = update_vehicle_v5("unit", json_body); break;
        default: rc = get_telematics_vendors(NULL);
    }
    mixed_active_operation = -1;
    struct response_data response = getCurrentResponse();
    if (rc || mismatch || transfers != 1 || owned_headers || owned_form || !response.m_json_resp || !response.m_raw_resp)
        return 1;
    if (!mixed_fast && (header_frees != (op == 1 || op == 2) || form_frees != (op == 0) ||
        response.m_raw_resp != getRawResponse() || response.m_json_resp != getJSONResponse() ||
        response.m_err_code || response.m_err_msg || strcmp(response.m_raw_resp, replies[current_tag]) ||
        !has_tag(response.m_json_resp, current_tag) || (held && !has_tag(held, held_tag))))
        return 1;
    json_object *next = json_object_get(response.m_json_resp);
    json_object_put(held);
    held = next;
    held_tag = current_tag;
    return 0;
}

int mixed_end(void)
{
    if (!active)
        return 1;
    mixed_active_operation = 4;
    cleanUp();
    mixed_active_operation = -1;
    active = 0;
    int failed = mismatch || owned_headers || owned_form || getRawResponse() || getJSONResponse() ||
                 getErrorCode() || getErrorMessage() || (held && !has_tag(held, held_tag));
    json_object_put(held);
    held = NULL;
    return failed;
}

#ifndef MIXED_STUDY
int main(void)
{
    const int order[] = {0,0,1,1,2,2,3,3, 0,1,2,3,0,1,2,3};
    const char *const bodies[] = {"{\"vehicle_name\":\"unit-0\"}", "{\"vehicle_name\":\"unit-1\"}"};
    for (int key = 0; key < 2; ++key) {
        if (mixed_start(key))
            return 1;
        for (size_t i = 0; i < sizeof(order) / sizeof(order[0]); ++i) {
            if (mixed_request(order[i], bodies[key])) {
                fprintf(stderr, "Mixed session %d request %zu failed\n", key, i);
                mixed_end();
                return 1;
            }
        }
        if (mixed_end())
            return 1;
    }
    return 0;
}
#endif
