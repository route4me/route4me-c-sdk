#include <curl/curl.h>
#include <route4me.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum operation { SHARE, OA, PATCH, VENDORS };
static enum operation expected_op;
static char expected_url[160], reply[32];
static const char *expected_body;
static int session, sequence, transfers;
static CURL *session_handle;
static curl_mime *owned_form;
static struct curl_slist *owned_headers;
static struct {
    const char *url, *method, *body;
    long post;
    curl_mime *form;
    struct curl_slist *headers;
    curl_write_callback writer;
    void *context;
} wire;

#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "Session %d request %d, line %d: %s\n", session, sequence, __LINE__, #expr); \
    abort(); \
} } while (0)

void __real_curl_easy_reset(CURL *);
CURLcode __real_curl_easy_setopt(CURL *, CURLoption, ...);
void __real_curl_slist_free_all(struct curl_slist *);
void __real_curl_mime_free(curl_mime *);

void __wrap_curl_easy_reset(CURL *handle)
{
    __real_curl_easy_reset(handle);
    memset(&wire, 0, sizeof(wire));
}

CURLcode __wrap_curl_easy_setopt(CURL *handle, CURLoption option, ...)
{
    va_list args;
    va_start(args, option);
    CURLcode rc;
    /* Forward each option with its original argument type to the real handle. */
#define FORWARD(field, type) do { wire.field = va_arg(args, type); \
    rc = __real_curl_easy_setopt(handle, option, wire.field); } while (0)
    switch (option) {
        case CURLOPT_URL: FORWARD(url, const char *); break;
        case CURLOPT_CUSTOMREQUEST: FORWARD(method, const char *); break;
        case CURLOPT_POSTFIELDS: FORWARD(body, const char *); break;
        case CURLOPT_POST: FORWARD(post, long); break;
        case CURLOPT_WRITEFUNCTION: FORWARD(writer, curl_write_callback); break;
        case CURLOPT_WRITEDATA: FORWARD(context, void *); break;
        case CURLOPT_USERAGENT: rc = __real_curl_easy_setopt(handle, option, va_arg(args, const char *)); break;
        case CURLOPT_MIMEPOST:
            FORWARD(form, curl_mime *);
            if (wire.form) {
                CHECK(!owned_form);
                owned_form = wire.form;
            }
            break;
        case CURLOPT_HTTPHEADER:
            FORWARD(headers, struct curl_slist *);
            if (wire.headers) {
                CHECK(!owned_headers);
                owned_headers = wire.headers;
            }
            break;
        default: CHECK(0 && "unexpected request option"); rc = CURLE_UNKNOWN_OPTION;
    }
#undef FORWARD
    va_end(args);
    return rc;
}

void __wrap_curl_slist_free_all(struct curl_slist *list)
{
    if (list) {
        CHECK(list == owned_headers && !wire.headers);
        owned_headers = NULL;
    }
    __real_curl_slist_free_all(list);
}

void __wrap_curl_mime_free(curl_mime *form)
{
    if (form) {
        CHECK(form == owned_form && !wire.form);
        owned_form = NULL;
    }
    __real_curl_mime_free(form);
}

CURLcode __wrap_curl_easy_perform(CURL *handle)
{
    if (!session_handle)
        session_handle = handle;
    CHECK(handle == session_handle && ++transfers == 1);
    CHECK(wire.url && !strcmp(wire.url, expected_url));
    CHECK(wire.post == (expected_op == SHARE) && (wire.form != NULL) == (expected_op == SHARE));
    if (expected_op == PATCH) {
        CHECK(wire.method && !strcmp(wire.method, "PATCH"));
        CHECK(wire.body && !strcmp(wire.body, expected_body));
    } else {
        CHECK(!wire.method && !wire.body);
    }
    if (expected_op == OA || expected_op == PATCH) {
        const char *header = expected_op == OA ? "Accept: application/json" : "Content-Type: application/json";
        CHECK(wire.headers && !wire.headers->next && wire.headers->data && !strcmp(wire.headers->data, header));
    } else {
        CHECK(!wire.headers);
    }
    CHECK(wire.writer && wire.context);
    size_t length = strlen(reply);
    CHECK(wire.writer(reply, 1, length, wire.context) == length);
    return CURLE_OK;
}

static int has_tag(json_object *object, int tag)
{
    json_object *value;
    return object && json_object_object_get_ex(object, "tag", &value) &&
           json_object_is_type(value, json_type_int) && json_object_get_int(value) == tag;
}

int main(void)
{
    char keys[][10] = {"offline-a", "offline-b"};
    const char *const bodies[] = {"{\"vehicle_name\":\"unit-0\"}", "{\"vehicle_name\":\"unit-1\"}"};
    const char *const urls[] = {
        "https://www.route4me.com/actions/route/share_route.php?api_key=%s&route_id=mixed&format=json",
        "https://oa.route4me.com/api/v1/vendors?api_key=%s",
        "https://wh.route4me.com/modules/api/v5.0/vehicles/unit?api_key=%s",
        "https://telematics.route4me.com/api/vendors.php?api_key=%s"
    };
    const enum operation order[] = {
        SHARE, SHARE, OA, OA, PATCH, PATCH, VENDORS, VENDORS,
        SHARE, OA, PATCH, VENDORS, SHARE, OA, PATCH, VENDORS
    };
    for (session = 0; session < 2; ++session) {
        session_handle = NULL;
        json_object *held = NULL;
        int previous_tag = 0;
        expected_body = bodies[session];
        init(keys[session], 0);
        for (sequence = 0; sequence < (int)(sizeof(order) / sizeof(order[0])); ++sequence) {
            expected_op = order[sequence];
            int tag = 100 * session + sequence;
            snprintf(expected_url, sizeof(expected_url), urls[expected_op], keys[session]);
            snprintf(reply, sizeof(reply), "{\"tag\":%d}", tag);
            transfers = 0;
            switch (expected_op) {
                case SHARE: CHECK(share_routes("mixed", "team@example.invalid", "json") == 0); break;
                case OA: CHECK(get_oa_vendors() == 0); break;
                case PATCH: CHECK(update_vehicle_v5("unit", expected_body) == 0); break;
                case VENDORS: CHECK(get_telematics_vendors(NULL) == 0); break;
            }
            struct response_data response = getCurrentResponse();
            CHECK(transfers == 1 && !owned_form && !owned_headers);
            CHECK(response.m_raw_resp && response.m_raw_resp == getRawResponse() && !strcmp(response.m_raw_resp, reply));
            CHECK(response.m_json_resp == getJSONResponse() && has_tag(response.m_json_resp, tag));
            CHECK(!response.m_err_code && !response.m_err_msg && (!held || has_tag(held, previous_tag)));
            json_object_put(held);
            held = json_object_get(response.m_json_resp);
            previous_tag = tag;
        }
        cleanUp();
        CHECK(!getRawResponse() && !getJSONResponse() && !getErrorCode() && !getErrorMessage());
        CHECK(has_tag(held, previous_tag));
        json_object_put(held);
    }
    return 0;
}
