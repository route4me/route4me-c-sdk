#include <route4me.h>
#include <curl/curl.h>
#include <stdint.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#define CHECK(expr) do { if (!(expr)) { fprintf(stderr, "Batch check failed at line %d\n", __LINE__); return 1; } } while (0)
#define DELETE_URL "https://wh.route4me.com/modules/api/v5.0/address-book/addresses/delete?api_key=key%20%2F%2B"

enum outcome { OK, HTTP_ERROR, HTTP_CREATED, TRANSPORT_ERROR, INVALID_JSON, MISSING_STATUS, NONBOOLEAN, REJECTED };
static enum outcome outcomes[8];

struct capture {
    CURL *easy;
    const char *url, *method, *body;
    struct curl_slist *headers;
    curl_write_callback write;
    void *writer_data, *private_data;
    size_t ordinal;
    int active, queued;
};

static struct capture captures[33]; /* Up to 32 simultaneous batches plus the ordinary SDK handle. */
static CURLMsg messages[32];
static size_t next_message, message_count, issued, active, peak, removed, polls, performed;
static const json_object *expected_ids;
static size_t expected_batch;
static int mismatch, fail_multi;

static struct capture *capture(CURL *handle)
{
    struct capture *unused = NULL;
    for (size_t i = 0; i < sizeof(captures) / sizeof(captures[0]); ++i) {
        if (captures[i].easy == handle)
            return &captures[i];
        if (!captures[i].easy && !unused)
            unused = captures + i;
    }
    if (unused)
        unused->easy = handle;
    return unused;
}

CURLcode __wrap_curl_easy_setopt(CURL *handle, CURLoption option, ...)
{
    struct capture *c = capture(handle);
    if (!c)
        return CURLE_OUT_OF_MEMORY;
    va_list args;
    va_start(args, option);
    switch (option) {
    case CURLOPT_URL: c->url = va_arg(args, const char *); break;
    case CURLOPT_CUSTOMREQUEST: c->method = va_arg(args, const char *); break;
    case CURLOPT_HTTPHEADER: c->headers = va_arg(args, struct curl_slist *); break;
    case CURLOPT_POSTFIELDS: c->body = va_arg(args, const char *); break;
    case CURLOPT_WRITEFUNCTION: c->write = va_arg(args, curl_write_callback); break;
    case CURLOPT_WRITEDATA: c->writer_data = va_arg(args, void *); break;
    case CURLOPT_PRIVATE: c->private_data = va_arg(args, void *); break;
    default: break;
    }
    va_end(args);
    return CURLE_OK;
}

CURLcode __wrap_curl_easy_perform(CURL *handle)
{
    struct capture *c = capture(handle);
    char reply[] = "{\"legacy\":51}";
    if (!c || c->method || c->body || !c->url || !c->write ||
        c->write(reply, 1, sizeof(reply) - 1, c->writer_data) != sizeof(reply) - 1)
        return CURLE_WRITE_ERROR;
    return CURLE_OK;
}

static enum outcome response_for(const struct capture *c)
{
    return c->ordinal < sizeof(outcomes) / sizeof(outcomes[0]) ? outcomes[c->ordinal] : OK;
}

CURLcode __wrap_curl_easy_getinfo(CURL *handle, CURLINFO info, ...)
{
    struct capture *c = capture(handle);
    if (!c) return CURLE_BAD_FUNCTION_ARGUMENT;
    va_list args;
    va_start(args, info);
    CURLcode result = CURLE_OK;
    if (info == CURLINFO_PRIVATE)
        *va_arg(args, char **) = c->private_data;
    else if (info == CURLINFO_RESPONSE_CODE) {
        enum outcome outcome = response_for(c);
        *va_arg(args, long *) = outcome == HTTP_ERROR ? 403L : outcome == HTTP_CREATED ? 201L : 200L;
    } else
        result = CURLE_UNKNOWN_OPTION;
    va_end(args);
    return result;
}

static int matches_request(const struct capture *c)
{
    if (!c->url || strcmp(c->url, DELETE_URL) || !c->method || strcmp(c->method, "DELETE") ||
        !c->body || !c->private_data || !c->write || !c->writer_data)
        return 0;
    int json_header = 0;
    for (const struct curl_slist *h = c->headers; h; h = h->next)
        if (!strcmp(h->data, "Content-Type: application/json"))
            json_header = 1;
    json_object *body = json_tokener_parse(c->body), *ids = NULL;
    size_t start = c->ordinal * expected_batch;
    size_t total = json_object_array_length(expected_ids);
    size_t count = start < total ? total - start : 0;
    if (count > expected_batch) count = expected_batch;
    int valid = json_header && count && body && json_object_object_length(body) == 1 &&
                !strcmp(json_object_to_json_string_ext(body, JSON_C_TO_STRING_PLAIN), c->body) &&
                json_object_object_get_ex(body, "address_ids", &ids) &&
                json_object_is_type(ids, json_type_array) && json_object_array_length(ids) == count;
    for (size_t i = 0; valid && i < count; ++i)
        valid = json_object_equal(json_object_array_get_idx(ids, i),
                                  json_object_array_get_idx(expected_ids, start + i));
    json_object_put(body);
    return valid;
}

CURLMcode __wrap_curl_multi_add_handle(CURLM *multi, CURL *handle)
{
    (void)multi;
    struct capture *c = capture(handle);
    if (!c || c->active || active >= 32)
        return CURLM_BAD_EASY_HANDLE;
    c->ordinal = issued++;
    c->active = 1;
    if (++active > peak) peak = active;
    if (!matches_request(c)) mismatch = 1;
    return CURLM_OK;
}

CURLMcode __wrap_curl_multi_remove_handle(CURLM *multi, CURL *handle)
{
    (void)multi;
    struct capture *c = capture(handle);
    if (!c || !c->active) return CURLM_BAD_EASY_HANDLE;
    memset(c, 0, sizeof(*c));
    --active;
    ++removed;
    return CURLM_OK;
}

CURLMcode __wrap_curl_multi_perform(CURLM *multi, int *running)
{
    (void)multi;
    *running = (int)active;
    if (fail_multi) return CURLM_INTERNAL_ERROR;
    /* Require one poll per wave and deliver DONE messages in reverse handle order. */
    if (performed++ % 2 == 0) return CURLM_OK;
    next_message = message_count = 0;
    static const char *const replies[] = {
        "{\"status\":true}", "{\"status\":true}", "{\"status\":true}", "",
        "{\"status\":true} extra", "{}", "{\"status\":1}", "{\"status\":false}"
    };
    for (size_t i = sizeof(captures) / sizeof(captures[0]); i > 0; --i) {
        struct capture *c = &captures[i - 1];
        if (!c->active || c->queued) continue;
        c->queued = 1;
        enum outcome outcome = response_for(c);
        const char *s = replies[outcome];
        size_t len = strlen(s), half = len / 2;
        if (len && (c->write((char *)s, 1, half, c->writer_data) != half ||
                    c->write((char *)s + half, 1, len - half, c->writer_data) != len - half))
            mismatch = 1;
        CURLMsg *done = &messages[message_count++];
        done->msg = CURLMSG_DONE;
        done->easy_handle = c->easy;
        done->data.result = outcome == TRANSPORT_ERROR ? CURLE_RECV_ERROR : CURLE_OK;
    }
    *running = 0;
    return CURLM_OK;
}

CURLMsg *__wrap_curl_multi_info_read(CURLM *multi, int *remaining)
{
    (void)multi;
    CURLMsg *next = next_message < message_count ? messages + next_message++ : NULL;
    *remaining = (int)(message_count - next_message);
    return next;
}

CURLMcode __wrap_curl_multi_poll(CURLM *multi, struct curl_waitfd extra[], unsigned nfds,
                                  int timeout, int *ready)
{
    (void)multi; (void)extra; (void)nfds; (void)timeout;
    if (ready) *ready = (int)active;
    ++polls;
    return CURLM_OK;
}

static void begin(const json_object *ids, size_t batch)
{
    memset(outcomes, 0, sizeof(outcomes));
    next_message = message_count = issued = active = peak = removed = polls = performed = 0;
    expected_ids = ids;
    expected_batch = batch;
    fail_multi = mismatch = 0;
}

int main(void)
{
    char key[] = "key /+";
    init(key, 0);
    CHECK(get_telematics_vendors(NULL) == 0);
    json_object *legacy = json_object_get(getJSONResponse());
    char *raw = getRawResponse();
    CHECK(legacy && raw && !strcmp(raw, "{\"legacy\":51}"));

    json_object *ids = json_object_new_array();
    size_t confirmed = 99;
    begin(ids, 300);
    CHECK(fast_remove_address_book_contacts_v5(ids, 0, 0, &confirmed) == 0 && confirmed == 0 && !issued);
    CHECK(fast_remove_address_book_contacts_v5(NULL, 1, 1, &confirmed) == ERR_PARAM);
    CHECK(fast_remove_address_book_contacts_v5(ids, 1, 33, &confirmed) == ERR_PARAM);
    CHECK(fast_remove_address_book_contacts_v5(ids, 1, 1, NULL) == ERR_PARAM);
    for (int i = 0; i < 1201; ++i)
        json_object_array_add(ids, json_object_new_int64(i == 0 ? INT64_MAX : i % 9 + 1));
    CHECK(fast_remove_address_book_contacts_v5(ids, 0, 0, &confirmed) == 0 && confirmed == 1201);
    CHECK(!mismatch && issued == 5 && removed == 5 && !active && peak == 4 && polls);
    json_object_put(ids);

    ids = json_tokener_parse("[55,55,9223372036854775807,42,18,20,17,16,15,14,13,12,11]");
    begin(ids, 2);
    outcomes[1] = INVALID_JSON; outcomes[2] = REJECTED; outcomes[3] = TRANSPORT_ERROR;
    outcomes[4] = HTTP_ERROR; outcomes[5] = NONBOOLEAN;
    CHECK(fast_remove_address_book_contacts_v5(ids, 2, 3, &confirmed) == ERR_JSON && confirmed == 3);
    CHECK(!mismatch && issued == 7 && removed == 7 && !active && peak == 3);
    const enum outcome failures[] = {REJECTED, HTTP_ERROR, HTTP_CREATED, TRANSPORT_ERROR, MISSING_STATUS, NONBOOLEAN};
    const int codes[] = {ERR_API, ERR_CURL_RESP, ERR_CURL_RESP, ERR_CURL_RESP, ERR_JSON, ERR_JSON};
    for (size_t i = 0; i < sizeof(failures) / sizeof(failures[0]); ++i) {
        begin(ids, 99);
        outcomes[0] = failures[i];
        CHECK(fast_remove_address_book_contacts_v5(ids, 99, 1, &confirmed) == codes[i]);
        CHECK(!mismatch && !confirmed && issued == 1 && removed == 1 && !active);
    }
    begin(ids, 2);
    fail_multi = 1;
    CHECK(fast_remove_address_book_contacts_v5(ids, 2, 2, &confirmed) == ERR_CURL);
    CHECK(!confirmed && !active && removed == issued);
    begin(ids, 2);
    CHECK(fast_remove_address_book_contacts_v5(ids, 2, 2, &confirmed) == 0 && confirmed == 13);
    CHECK(!mismatch && issued == 7 && removed == 7 && !active && peak == 2);
    json_object_array_add(ids, json_object_new_uint64(UINT64_MAX));
    begin(ids, 2);
    CHECK(fast_remove_address_book_contacts_v5(ids, 2, 2, &confirmed) == ERR_PARAM && !confirmed && !issued);
    json_object_put(ids);
    const char *invalid[] = {"{}", "[0]", "[-4]", "[1.5]", "[true]", "[null]", "[1,\"2\"]"};
    for (size_t i = 0; i < sizeof(invalid) / sizeof(invalid[0]); ++i) {
        ids = json_tokener_parse(invalid[i]);
        CHECK(fast_remove_address_book_contacts_v5(ids, 1, 1, &confirmed) == ERR_PARAM && !issued);
        json_object_put(ids);
    }
    CHECK(getJSONResponse() == legacy && getRawResponse() == raw && !strcmp(raw, "{\"legacy\":51}"));
    CHECK(get_telematics_vendors(NULL) == 0);
    json_object_put(legacy);
    cleanUp();
    return 0;
}
