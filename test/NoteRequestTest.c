#include <curl/curl.h>
#include <route4me.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

struct expected_field {
    const char *name;
    const char *value;
    size_t length;
    int seen;
};

static struct expected_field *expected;
static size_t expected_count;
static size_t next_field;
static const char *current_name;
static const char *url;
static const char *note_type_body, *note_type_reply, *post_fields;
static const char *note_type_url, *note_type_method, *custom_method;
static int note_bearer, note_exact_body;
static struct curl_slist *headers;
static long http_status;
static curl_mime *active_form;
static curl_write_callback write_response;
static void *response_data;
static int mismatch, post, transfers, attached, detached, released, options;
static int fail_mime_data;

CURLcode __real_curl_mime_name(curl_mimepart *, const char *);
CURLcode __real_curl_mime_data(curl_mimepart *, const char *, size_t);
void __real_curl_mime_free(curl_mime *);

CURLcode __wrap_curl_mime_name(curl_mimepart *part, const char *name)
{
    current_name = name;
    return __real_curl_mime_name(part, name);
}

CURLcode __wrap_curl_mime_data(curl_mimepart *part, const char *data, size_t length)
{
    if (fail_mime_data)
        return CURLE_BAD_FUNCTION_ARGUMENT;
    if (length == CURL_ZERO_TERMINATED)
        length = strlen(data);
    int matched = 0;
    for (size_t i = 0; i < expected_count; ++i) {
        if (current_name && strcmp(current_name, expected[i].name) == 0) {
            if (i != next_field || expected[i].seen || length != expected[i].length ||
                memcmp(data, expected[i].value, length) != 0)
                mismatch = 1;
            ++next_field;
            ++expected[i].seen;
            matched = 1;
            break;
        }
    }
    if (!matched)
        mismatch = 1;
    return __real_curl_mime_data(part, data, length);
}

CURLcode __wrap_curl_mime_filedata(curl_mimepart *part, const char *filename)
{
    (void)part;
    (void)filename;
    mismatch = 1;
    return CURLE_BAD_FUNCTION_ARGUMENT;
}

CURLcode __wrap_curl_easy_setopt(CURL *handle, CURLoption option, ...)
{
    (void)handle;
    ++options;
    va_list args;
    va_start(args, option);
    switch (option) {
        case CURLOPT_URL: url = va_arg(args, const char *); break;
        case CURLOPT_POST: post = va_arg(args, long) == 1; break;
        case CURLOPT_POSTFIELDS:
            post_fields = va_arg(args, const char *);
            if (!note_type_reply)
                mismatch = 1;
            break;
        case CURLOPT_HTTPHEADER: headers = va_arg(args, struct curl_slist *); break;
        case CURLOPT_CUSTOMREQUEST:
            custom_method = va_arg(args, const char *);
            if (!note_type_reply)
                mismatch = 1;
            break;
        case CURLOPT_MIMEPOST:
            active_form = va_arg(args, curl_mime *);
            if (active_form)
                ++attached;
            else
                ++detached;
            break;
        case CURLOPT_WRITEFUNCTION: write_response = va_arg(args, curl_write_callback); break;
        case CURLOPT_WRITEDATA: response_data = va_arg(args, void *); break;
        default: break;
    }
    va_end(args);
    return CURLE_OK;
}

CURLcode __wrap_curl_easy_getinfo(CURL *handle, CURLINFO info, ...)
{
    (void)handle;
    if (info != CURLINFO_RESPONSE_CODE)
        return CURLE_UNKNOWN_OPTION;
    va_list args;
    va_start(args, info);
    *va_arg(args, long *) = http_status;
    va_end(args);
    return CURLE_OK;
}

static int note_headers_match(void)
{
    struct curl_slist *p = headers;
    if (note_bearer) {
        if (!p || strcmp(p->data, "Authorization: Bearer off+ key"))
            return 0;
        p = p->next;
    }
    if (note_type_body) {
        if (!p || strcmp(p->data, "Content-Type: application/json"))
            return 0;
        p = p->next;
    }
    if (note_bearer) {
        if (!p || strcmp(p->data, "Accept: application/json"))
            return 0;
        p = p->next;
    }
    return p == NULL;
}

CURLcode __wrap_curl_easy_perform(CURL *handle)
{
    (void)handle;
    ++transfers;
    if (note_type_reply) {
        const char *method = custom_method ? custom_method : (post ? "POST" : "GET");
        if (!url || strcmp(url, note_type_url) || strcmp(method, note_type_method) || active_form || !note_headers_match())
            mismatch = 1;
        if (note_type_body) {
            json_object *payload = post_fields ? json_tokener_parse(post_fields) : NULL;
            json_object *expected_payload = json_tokener_parse(note_type_body);
            if (!payload || !expected_payload || !json_object_equal(payload, expected_payload) ||
                (note_exact_body && strcmp(post_fields, note_type_body)))
                mismatch = 1;
            json_object_put(payload);
            json_object_put(expected_payload);
        } else if (post_fields) {
            mismatch = 1;
        }
        size_t size = strlen(note_type_reply);
        return write_response && write_response((char *)note_type_reply, 1, size, response_data) == size ?
                   CURLE_OK : CURLE_WRITE_ERROR;
    }
    const char expected_url[] = "https://www.route4me.com/actions/addRouteNotes.php?"
        "api_key=offline&route_id=route&address_id=destination&dev_lat=40.25&dev_lng=-73.75&device_type=web";
    if (!url || strcmp(url, expected_url) != 0 || !post || !active_form || attached != 1)
        mismatch = 1;
    char response[] = "{\"ok\":true}\n";
    if (!write_response || write_response(response, 1, sizeof(response) - 1, response_data) != sizeof(response) - 1)
        mismatch = 1;
    return CURLE_OK;
}

void __wrap_curl_mime_free(curl_mime *form)
{
    if (form)
        ++released;
    __real_curl_mime_free(form);
}

static void reset_capture(struct expected_field *fields, size_t count)
{
    expected = fields;
    expected_count = count;
    next_field = 0;
    for (size_t i = 0; i < count; ++i)
        fields[i].seen = 0;
    current_name = NULL;
    url = NULL;
    note_type_reply = note_type_body = post_fields = NULL;
    note_bearer = note_exact_body = 0;
    custom_method = NULL;
    http_status = 200;
    active_form = NULL;
    write_response = NULL;
    response_data = NULL;
    mismatch = post = transfers = attached = detached = released = options = 0;
    fail_mime_data = 0;
}

static void expect_note_type(const char *payload, const char *reply, long status)
{
    reset_capture(NULL, 0);
    note_type_url = "https://wh.route4me.com/modules/api/v5.0/custom-note-type?api_key=off%2B%20key";
    note_type_method = payload ? "POST" : "GET";
    note_type_body = payload;
    note_type_reply = reply;
    http_status = status;
}

static void expect_v4_note_type(const char *method, const char *payload, const char *reply, long status)
{
    expect_note_type(payload, reply, status);
    note_type_url = "https://api.route4me.com/api.v4/note_custom_types.php?api_key=off%2B%20key";
    note_type_method = method;
}

static int matched_note_type(void)
{
    return transfers == 1 && !mismatch && !headers && !attached;
}

static void expect_route_note(const char *url, const char *method, const char *body,
                              int bearer, const char *reply, long status)
{
    expect_note_type(body, reply, status);
    note_type_url = url;
    note_type_method = method;
    note_bearer = bearer;
    note_exact_body = 1;
}

static int sent_expected_fields(void)
{
    for (size_t i = 0; i < expected_count; ++i)
        if (expected[i].seen != 1)
            return 0;
    return !mismatch && transfers == 1 && attached == 1 && detached == 1 && released == 1;
}

#define FIELD(name, value) {name, value, sizeof(value) - 1, 0}
#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "Route note check failed at line %d: %s\n", __LINE__, #condition); \
        result = 1; \
        goto done; \
    } \
} while (0)

#define NOTES_URL "https://wh.route4me.com/modules/api/v5.0/notes"
#define NOTE_ITEM NOTES_URL "/n%20%2F%26%3F"

static int received_route_note(void)
{
    return matched_note_type() && getRawResponse() && !strcmp(getRawResponse(), note_type_reply);
}

static int check_route_notes_v5(void)
{
    int result = 0;
    json_object *field = NULL;
    const char *id = "n /&?";
    const char create[] = "{ \"route_id\":\"r-1\", \"strNoteContents\":\"Door \\\"B\\\" & stairs\", \"extra\":null }\n";
    const char item[] = "{\"note_id\":17,\"note_uuid\":\"n-1\"}";
    const char update[] = "{ \"strNoteContents\" : \"Dock closed / Gate B\" }\n";
    const char page[] = "{\"data\":[{\"note_id\":17}],\"meta\":{\"current_page\":2}}";
    const char type[] = "{ \"note_custom_type\":\"Door\", \"note_custom_type_values\":[\"Side A\",\"B & C\"],"
                        "\"note_custom_field_type\":2 }";
    const char types[] = "{\"status\":true,\"code\":200,\"data\":[{\"note_custom_type_id\":31}]}";
    const char bulk[] = "{ \"notes\":[{\"route_id\":\"r-1\",\"strNoteContents\":\"Dock A\"},"
                        "{\"route_id\":\"r-2\",\"strNoteContents\":\"Dock B\"}] }\n";

    expect_route_note(NOTES_URL, "POST", create, 1, item, 201);
    CHECK(create_route_note_v5(ROUTE_NOTE_BEARER, create) == 0 && received_route_note());
    CHECK(json_object_object_get_ex(getJSONResponse(), "note_id", &field) && json_object_get_int(field) == 17);
    expect_route_note(NOTES_URL "?api_key=off%2B%20key", "POST", create, 0, item, 200);
    CHECK(create_route_note_v5(ROUTE_NOTE_QUERY_KEY, create) == 0 && received_route_note());
    expect_route_note(NOTE_ITEM, "GET", NULL, 1, item, 200);
    CHECK(get_route_note_v5(id) == 0 && received_route_note());
    CHECK(json_object_object_get_ex(getJSONResponse(), "note_uuid", &field) &&
          !strcmp(json_object_get_string(field), "n-1"));
    expect_route_note(NOTE_ITEM, "POST", update, 1, item, 200);
    CHECK(update_route_note_v5(id, update) == 0 && received_route_note());
    expect_route_note(NOTE_ITEM, "DELETE", "{}", 1, "{\"status\":false}", 200);
    CHECK(delete_route_note_v5(id) == 0 && received_route_note());
    CHECK(json_object_object_get_ex(getJSONResponse(), "status", &field) &&
          json_object_is_type(field, json_type_boolean) && !json_object_get_boolean(field));

    expect_route_note(NOTES_URL "/route/r%2F1%20%26?page=2&per_page=7", "GET", NULL, 1, page, 200);
    CHECK(list_route_notes_v5("r/1 &", 2, 7) == 0 && received_route_note());
    CHECK(json_object_object_get_ex(getJSONResponse(), "data", &field) &&
          json_object_is_type(field, json_type_array) && json_object_array_length(field) == 1);
    expect_route_note(NOTES_URL "/destination/d%2F1%20%3F?per_page=1", "GET", NULL, 1, "{\"data\":[]}", 200);
    CHECK(list_destination_notes_v5("d/1 ?", 0, 1) == 0 && received_route_note());
    expect_route_note(NOTES_URL "/route/r", "GET", NULL, 1, "{\"data\":[]}", 200);
    CHECK(list_route_notes_v5("r", 0, 0) == 0 && received_route_note());
    expect_route_note(NOTES_URL "/custom-types", "GET", NULL, 1, types, 200);
    CHECK(list_route_note_custom_types_v5() == 0 && received_route_note());
    expect_route_note(NOTES_URL "/custom-types", "POST", type, 1, types, 201);
    CHECK(create_route_note_custom_type_v5(type) == 0 && received_route_note());
    CHECK(json_object_object_get_ex(getJSONResponse(), "data", &field) && json_object_array_length(field) == 1);
    expect_route_note(NOTES_URL "/bulk-create", "POST", bulk, 1, "{\"status\":true,\"async\":true}", 202);
    CHECK(bulk_create_route_notes_v5(bulk) == 0 && received_route_note());
    CHECK(json_object_object_get_ex(getJSONResponse(), "async", &field) && json_object_get_boolean(field));

    expect_route_note(NOTE_ITEM, "GET", NULL, 1, "{\"error\":true}", 403);
    CHECK(get_route_note_v5(id) == ERR_CURL_RESP && matched_note_type() && !getJSONResponse());
    expect_route_note(NOTE_ITEM, "POST", update, 1, "{} trailing", 200);
    CHECK(update_route_note_v5(id, update) == ERR_JSON && received_route_note() && !getJSONResponse());
    expect_route_note(NOTE_ITEM, "GET", NULL, 1, "[]", 200);
    CHECK(get_route_note_v5(id) == ERR_JSON && received_route_note() && !getJSONResponse());
    expect_route_note(NOTES_URL "/custom-types", "GET", NULL, 1, "{\"data\":{}}", 200);
    CHECK(list_route_note_custom_types_v5() == ERR_JSON && received_route_note() && !getJSONResponse());
    expect_route_note(NOTE_ITEM, "DELETE", "{}", 1, "", 204);
    CHECK(delete_route_note_v5(id) == ERR_JSON && received_route_note() && !getJSONResponse());
    expect_route_note(NOTES_URL "/bulk-create", "POST", bulk, 1, "{\"status\":1}", 200);
    CHECK(bulk_create_route_notes_v5(bulk) == ERR_JSON && received_route_note() && !getJSONResponse());
    expect_route_note(NOTE_ITEM, "DELETE", "{}", 1, "{\"status\":true}", 200);
    CHECK(delete_route_note_v5(id) == 0 && received_route_note() && !getErrorCode());

    reset_capture(NULL, 0);
    CHECK(create_route_note_v5((enum RouteNoteAuth)99, create) == ERR_PARAM);
    CHECK(create_route_note_v5(ROUTE_NOTE_QUERY_KEY, "{\"route_id\":\"r\"}") == ERR_PARAM);
    CHECK(get_route_note_v5("..") == ERR_PARAM && delete_route_note_v5("") == ERR_PARAM);
    CHECK(update_route_note_v5(id, "[]") == ERR_PARAM && list_route_notes_v5("r", -1, 0) == ERR_PARAM);
    CHECK(list_destination_notes_v5(NULL, 1, 1) == ERR_PARAM && list_destination_notes_v5("d", 1, -1) == ERR_PARAM);
    CHECK(create_route_note_custom_type_v5("{\"note_custom_type\":\"Door\",\"note_custom_type_values\":[]}") == ERR_PARAM);
    CHECK(bulk_create_route_notes_v5("{\"notes\":[{\"route_id\":\"r\"}]}") == ERR_PARAM);
    CHECK(!transfers && !attached);
done:
    return result;
}

int main(void)
{
    int result = 0;
    json_object *values = NULL, *bad_values = NULL;
    char key[] = "offline";
    const struct MapPoint point = {40.25, -73.75};
    const char note[] = "Delivered \"in person\" & signed.\nNext line + 100%";
    struct expected_field text_fields[] = {FIELD("strNoteContents", note)};
    init(key, 0);

    reset_capture(text_fields, 1);
    CHECK(add_route_notes("route", "destination", note, "web", &point, NULL) == 0);
    CHECK(sent_expected_fields());
    reset_capture(text_fields, 1);
    CHECK(add_route_notes("route", "destination", note, "web", &point, "") == 0);
    CHECK(sent_expected_fields());

    char metadata[] = "{\"strUpdateType\":\"dropoff\",\"custom_note_type[11]\":\"slippery\","
        "\"strNoteContents\":\"old\",\"quantity\":7,\"confirmed\":true,\"optional\":null,"
        "\"details\":{\"scan\":1},\"strFilename\":\"keep-as-text.csv\"}";
    char original[sizeof(metadata)];
    memcpy(original, metadata, sizeof(metadata));
    struct expected_field metadata_fields[] = {
        FIELD("strUpdateType", "dropoff"), FIELD("custom_note_type[11]", "slippery"),
        FIELD("strNoteContents", note), FIELD("quantity", "7"), FIELD("confirmed", "true"),
        FIELD("optional", "null"), FIELD("details", "{\"scan\":1}"),
        FIELD("strFilename", "keep-as-text.csv")
    };
    reset_capture(metadata_fields, sizeof(metadata_fields) / sizeof(metadata_fields[0]));
    CHECK(add_route_notes("route", "destination", note, "web", &point, metadata) == 0);
    CHECK(sent_expected_fields() && memcmp(metadata, original, sizeof(metadata)) == 0);

    struct expected_field fallback_fields[] = {
        FIELD("strNoteContents", "from data"), FIELD("strUpdateType", "pickup")
    };
    reset_capture(fallback_fields, 2);
    CHECK(add_route_notes("route", "destination", NULL, "web", &point,
        "{\"strNoteContents\":\"from data\",\"strUpdateType\":\"pickup\"}") == 0);
    CHECK(sent_expected_fields());

    struct expected_field empty_fields[] = {FIELD("strNoteContents", "")};
    reset_capture(empty_fields, 1);
    CHECK(add_route_notes("route", "destination", "", "web", &point,
        "{\"strNoteContents\":\"old\"} \r\n\t") == 0);
    CHECK(sent_expected_fields());

    struct expected_field binary_fields[] = {FIELD("strNoteContents", "a\0b")};
    reset_capture(binary_fields, 1);
    CHECK(add_route_notes("route", "destination", NULL, "web", &point,
        "{\"strNoteContents\":\"a\\u0000b\"}") == 0);
    CHECK(sent_expected_fields());

    struct expected_field nested_fields[] = {
        FIELD("parts", "[null,false,\"x\\u0000y\",{\"label\":\"caf\xc3\xa9\"}]"),
        FIELD("id", "18446744073709551615"), FIELD("text", "a\0b")
    };
    reset_capture(nested_fields, 3);
    CHECK(add_route_notes("route", "destination", NULL, "web", &point,
        "{\"parts\":[ null, false, \"x\\u0000y\", { \"label\" : \"caf\\u00e9\" } ],"
        "\"id\":18446744073709551615,\"text\":\"a\\u0000b\"}") == 0);
    CHECK(sent_expected_fields());

    const char *invalid[] = {"[]", "null", "\"text\"", "7", "true", "{broken", "{}garbage", "{} {}", " \t"};
    for (size_t i = 0; i < sizeof(invalid) / sizeof(invalid[0]); ++i) {
        reset_capture(NULL, 0);
        CHECK(add_route_notes("route", "destination", note, "web", &point, invalid[i]) == ERR_PARAM);
        CHECK(getErrorCode() == ERR_PARAM && getErrorMessage() &&
              strcmp(getErrorMessage(), "Route note data must be a JSON object") == 0);
        CHECK(options == 0 && transfers == 0 && released == 0);
    }
    reset_capture(NULL, 0);
    CHECK(add_route_notes("route", "destination", note, "web", NULL, "{}") == ERR_PARAM);
    CHECK(add_route_notes("route", "destination", note, "web", NULL, "{broken") == ERR_PARAM);
    CHECK(getErrorCode() == ERR_PARAM && getErrorMessage() &&
          strcmp(getErrorMessage(), "Route notes require a location point") == 0);
    CHECK(options == 0 && transfers == 0 && released == 0);

    reset_capture(text_fields, 1);
    fail_mime_data = 1;
    CHECK(add_route_notes("route", "destination", note, "web", &point, NULL) == ERR_CURL);
    CHECK(options == 0 && transfers == 0 && attached == 0 && released == 1);

    cleanUp();
    char note_type_key[] = "off+ key";
    init(note_type_key, 0);
    CHECK(check_route_notes_v5() == 0);
    const char collection[] = "[{\"note_custom_type_id\":17,\"note_custom_type\":\"Door\",\"note_custom_type_values\":[]}]";
    expect_note_type(NULL, collection, 200);
    CHECK(list_custom_note_types_v5() == 0 && matched_note_type());
    CHECK(getRawResponse() && !strcmp(getRawResponse(), collection));
    CHECK(json_object_is_type(getJSONResponse(), json_type_array) && json_object_array_length(getJSONResponse()) == 1);
    json_object *field = NULL;
    CHECK(json_object_object_get_ex(json_object_array_get_idx(getJSONResponse(), 0), "note_custom_type_id", &field));
    CHECK(json_object_get_int(field) == 17);

    const char payload[] = "{\"type\":\"A & B\",\"values\":[\"\\\"yes\\\"\",\"\"]}";
    const char choices[] = "[\"\\\"yes\\\"\",\"\"]";
    values = json_tokener_parse(choices);
    CHECK(values);

    expect_v4_note_type("GET", NULL, collection, 200);
    CHECK(list_custom_note_types_v4() == 0 && matched_note_type());
    CHECK(json_object_is_type(getJSONResponse(), json_type_array) && json_object_array_length(getJSONResponse()) == 1);
    CHECK(json_object_object_get_ex(json_object_array_get_idx(getJSONResponse(), 0), "note_custom_type_id", &field) &&
          json_object_get_int(field) == 17);
    expect_v4_note_type("POST", payload, "{\"result\":\"OK\",\"affected\":1}", 200);
    CHECK(create_custom_note_type_v4("A & B", values) == 0 && matched_note_type());
    CHECK(json_object_object_get_ex(getJSONResponse(), "result", &field) &&
          json_object_is_type(field, json_type_string) && !strcmp(json_object_get_string(field), "OK"));
    CHECK(json_object_object_get_ex(getJSONResponse(), "affected", &field) && json_object_get_int(field) == 1);
    CHECK(!strcmp(json_object_to_json_string_ext(values, JSON_C_TO_STRING_PLAIN), choices));
    expect_v4_note_type("DELETE", "{\"id\":4294967321}", "{\"result\":\"unchanged\",\"affected\":0}", 200);
    CHECK(delete_custom_note_type_v4(INT64_C(4294967321)) == 0 && matched_note_type());
    CHECK(json_object_object_get_ex(getJSONResponse(), "affected", &field) && json_object_get_int(field) == 0);
    expect_v4_note_type("DELETE", "{\"id\":17}", "{\"error\":true}", 403);
    CHECK(delete_custom_note_type_v4(17) == ERR_CURL_RESP && matched_note_type() && !getJSONResponse());
    expect_v4_note_type("GET", NULL, "{}", 200);
    CHECK(list_custom_note_types_v4() == ERR_JSON && matched_note_type() && !getJSONResponse());
    expect_v4_note_type("POST", "{}", "[]", 200);
    CHECK(create_custom_note_type_v4(NULL, NULL) == ERR_JSON && matched_note_type() && !getJSONResponse());
    expect_v4_note_type("GET", NULL, "[] trailing", 200);
    CHECK(list_custom_note_types_v4() == ERR_JSON && matched_note_type() && !getJSONResponse());
    expect_v4_note_type("GET", NULL, "[]", 200);
    CHECK(list_custom_note_types_v4() == 0 && matched_note_type() && !getErrorCode());
    CHECK(json_object_is_type(getJSONResponse(), json_type_array) && json_object_array_length(getJSONResponse()) == 0);

    expect_note_type(payload, payload, 201);
    CHECK(create_custom_note_type_v5("A & B", values) == 0 && matched_note_type());
    CHECK(json_object_object_get_ex(getJSONResponse(), "values", &field) && json_object_equal(field, values));
    CHECK(!strcmp(json_object_to_json_string_ext(values, JSON_C_TO_STRING_PLAIN), choices));

    expect_note_type(payload, "{\"error\":\"denied\"}", 403);
    CHECK(create_custom_note_type_v5("A & B", values) == ERR_CURL_RESP && matched_note_type() && !getJSONResponse());
    expect_note_type(NULL, "[] trailing", 200);
    CHECK(list_custom_note_types_v5() == ERR_JSON && matched_note_type() && !getJSONResponse());
    CHECK(getRawResponse() && !strcmp(getRawResponse(), "[] trailing"));
    json_object_put(values);
    values = json_object_new_array();
    CHECK(values);
    expect_note_type("{\"type\":\"Open\",\"values\":[]}", "{\"result\":true,\"affected\":1}", 200);
    CHECK(create_custom_note_type_v5("Open", values) == 0 && matched_note_type());
    CHECK(json_object_object_get_ex(getJSONResponse(), "affected", &field) && json_object_get_int(field) == 1);
    CHECK(json_object_array_length(values) == 0);
    expect_note_type("{\"type\":\"\"}", "{}", 200);
    CHECK(create_custom_note_type_v5("", NULL) == 0 && matched_note_type());
    expect_note_type("{\"values\":[]}", "{}", 200);
    CHECK(create_custom_note_type_v5(NULL, values) == 0 && matched_note_type());
    expect_note_type("{}", "{}", 200);
    CHECK(create_custom_note_type_v5(NULL, NULL) == 0 && matched_note_type());

    expect_note_type(NULL, "[]", 200);
    bad_values = json_object_new_object();
    CHECK(bad_values);
    CHECK(create_custom_note_type_v5("Open", bad_values) == ERR_PARAM);
    CHECK(create_custom_note_type_v4("Open", bad_values) == ERR_PARAM);
    CHECK(delete_custom_note_type_v4(0) == ERR_PARAM && delete_custom_note_type_v4(-1) == ERR_PARAM);
    CHECK(json_object_array_add(values, json_object_new_int(7)) == 0);
    CHECK(create_custom_note_type_v5("Open", values) == ERR_PARAM && json_object_array_length(values) == 1);
    CHECK(create_custom_note_type_v4("Open", values) == ERR_PARAM && json_object_array_length(values) == 1);
    CHECK(json_object_array_put_idx(values, 0, NULL) == 0);
    CHECK(create_custom_note_type_v5(NULL, values) == ERR_PARAM);
    CHECK(!transfers);
done:
    json_object_put(bad_values);
    json_object_put(values);
    cleanUp();
    return result;
}
