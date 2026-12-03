#include <curl/curl.h>
#include <route4me.h>
#include <stdarg.h>
#include <string.h>

static const char *url;
static const char *body;
static const char *fixture;
static struct curl_slist *headers;
static curl_mime *form;
static curl_write_callback write_response;
static void *response_data;
static int is_post, named_file, sent_file, transfers, matched;
static const char *scenario;
static const char message[] = "Delivered \"in person\" & signed.";

CURLcode __real_curl_mime_name(curl_mimepart *, const char *);
CURLcode __real_curl_mime_filedata(curl_mimepart *, const char *);

CURLcode __wrap_curl_mime_name(curl_mimepart *part, const char *name)
{
    named_file = name && strcmp(name, "strFilename") == 0;
    return __real_curl_mime_name(part, name);
}

CURLcode __wrap_curl_mime_filedata(curl_mimepart *part, const char *path)
{
    sent_file = path && strcmp(path, fixture) == 0;
    return __real_curl_mime_filedata(part, path);
}

CURLcode __wrap_curl_easy_setopt(CURL *curl, CURLoption option, ...)
{
    (void)curl;
    va_list args;
    va_start(args, option);
    switch (option) {
        case CURLOPT_URL: url = va_arg(args, char *); break;
        case CURLOPT_POST: is_post = va_arg(args, long) == 1; break;
        case CURLOPT_POSTFIELDS: body = va_arg(args, const char *); break;
        case CURLOPT_HTTPHEADER: headers = va_arg(args, struct curl_slist *); break;
        case CURLOPT_MIMEPOST: form = va_arg(args, curl_mime *); break;
        case CURLOPT_WRITEFUNCTION: write_response = va_arg(args, curl_write_callback); break;
        case CURLOPT_WRITEDATA: response_data = va_arg(args, void *); break;
        default: break;
    }
    va_end(args);
    return CURLE_OK;
}

static int field_matches(json_object *object, const char *name, const char *expected)
{
    json_object *value;
    return json_object_object_get_ex(object, name, &value) &&
           json_object_is_type(value, json_type_string) &&
           strcmp(json_object_get_string(value), expected) == 0;
}

static int activity_matches(void)
{
    if (!url || strcmp(url, "https://api.route4me.com/api.v4/activity_feed.php?api_key=offline") ||
        !is_post || !headers || strcmp(headers->data, "Content-Type: application/json") || !body || form)
        return 0;
    json_object *object = json_tokener_parse(body);
    int ok = object && json_object_is_type(object, json_type_object) &&
             json_object_object_length(object) == 3 &&
             field_matches(object, "route_id", "demo-route") &&
             field_matches(object, "activity_type", "user_message") &&
             field_matches(object, "activity_message", message);
    json_object_put(object);
    return ok;
}

CURLcode __wrap_curl_easy_perform(CURL *curl)
{
    (void)curl;
    ++transfers;
    if (!strcmp(scenario, "activity"))
        matched = activity_matches();
    else if (!strcmp(scenario, "upload"))
        matched = url && !strcmp(url, "https://api.route4me.com/actions/upload/upload.php?api_key=offline&format=json") &&
                  is_post && !body && form && named_file && sent_file;
    else
        matched = url && !strcmp(url, "https://www.route4me.com/api/get_activities.php?api_key=offline&type=user_message") &&
                  !is_post && !body && !form;

    char response[] = "{\"ok\":true}\n";
    if (!write_response || write_response(response, 1, sizeof(response) - 1, response_data) != sizeof(response) - 1)
        return CURLE_WRITE_ERROR;
    return CURLE_OK;
}

int main(int argc, char **argv)
{
    if (argc != 3)
        return 1;
    scenario = argv[1];
    fixture = argv[2];
    char key[] = "offline";
    init(key, 0);
    int result;
    if (!strcmp(scenario, "activity"))
        result = log_custom_activity("demo-route", "user_message", message);
    else if (!strcmp(scenario, "upload"))
        result = upload_file(fixture, "json");
    else
        result = get_activity_by_type("user_message");
    cleanUp();
    return result != 0 || transfers != 1 || !matched;
}
