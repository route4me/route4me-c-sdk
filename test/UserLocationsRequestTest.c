#define _POSIX_C_SOURCE 200809L
#include <curl/curl.h>
#include <route4me.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ENDPOINT "https://api.route4me.com/api/track/view_user_locations.php"
#define ASSET "https://api.route4me.com/api/asset/find_route.php"
#define LEGACY "https://www.route4me.com/api.v4/status.php"
#define KEY "api_key=off%26line"
#define FILTER_URL "https://www.route4me.com/api/track/view_user_locations.php?" KEY "&format=json"
#define MEMBER_EXPORT "https://wh.route4me.com/modules/api/v5.0/tracking-history/export?" KEY "&format=json&member_id="
#define QUERY "query=A%26B%20%23%2F"
#define DEVICE_ARGS "?route_id=r%2F7%20%26%23&" KEY
#define ROUTE_DEVICE "https://api.route4me.com/get_device_location.php" DEVICE_ARGS
#define MEMBER_DEVICE "https://api.route4me.com/api/track/get_device_location.php" DEVICE_ARGS
#define HISTORY "https://api.route4me.com/api.v4/route.php?device_tracking_history=1&route_id=r%2F7%20%26%23&" KEY
#define VEHICLES "https://wh.route4me.com/modules/api/v5.0/vehicles/location?"
#define TRACK "https://wh.route4me.com/modules/api/v5.0/vehicles/v%2F7%20%26/track?" KEY
#define LICENSE "https://wh.route4me.com/modules/api/v5.0/vehicles/license?vehicle_license_plate=A%2BB%20%26%2F&" KEY

static const char *url, *expected_url, *alternate_url, *reply;
static curl_write_callback writer;
static void *writer_data;
static int mismatch, transfers;
static long status_code;

static void expect(const char *first, const char *alternate, const char *response)
{
    expected_url = first;
    alternate_url = alternate;
    reply = response;
    url = NULL;
    writer = NULL;
    writer_data = NULL;
    mismatch = transfers = 0;
    status_code = 200;
}

CURLcode __wrap_curl_easy_setopt(CURL *handle, CURLoption option, ...)
{
    (void)handle;
    va_list args;
    va_start(args, option);
    switch (option) {
        case CURLOPT_URL: url = va_arg(args, const char *); break;
        case CURLOPT_WRITEFUNCTION: writer = va_arg(args, curl_write_callback); break;
        case CURLOPT_WRITEDATA: writer_data = va_arg(args, void *); break;
        case CURLOPT_HTTPHEADER: if (va_arg(args, struct curl_slist *)) mismatch = 1; break;
        case CURLOPT_POST: if (va_arg(args, long)) mismatch = 1; break;
        case CURLOPT_CUSTOMREQUEST: {
            const char *method = va_arg(args, const char *);
            if (method && strcmp(method, "GET")) mismatch = 1;
            break;
        }
        case CURLOPT_MIMEPOST:
        case CURLOPT_POSTFIELDS: mismatch = 1; break;
        default: break;
    }
    va_end(args);
    return CURLE_OK;
}

CURLcode __wrap_curl_easy_perform(CURL *handle)
{
    (void)handle;
    ++transfers;
    if (!expected_url || !url || !writer || !reply ||
        (strcmp(url, expected_url) && (!alternate_url || strcmp(url, alternate_url)))) {
        mismatch = 1;
        return CURLE_OK;
    }
    size_t length = strlen(reply);
    if (writer((char *)reply, 1, length, writer_data) != length)
        mismatch = 1;
    return CURLE_OK;
}

CURLcode __wrap_curl_easy_getinfo(CURL *handle, CURLINFO info, ...)
{
    (void)handle;
    if (info != CURLINFO_RESPONSE_CODE)
        return CURLE_UNKNOWN_OPTION;
    va_list args;
    va_start(args, info);
    *va_arg(args, long *) = status_code;
    va_end(args);
    return CURLE_OK;
}

static int matched(void)
{
    return transfers == 1 && !mismatch && getRawResponse() && !strcmp(getRawResponse(), reply);
}

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr, "User locations check failed at line %d: %s\n", __LINE__, #condition); \
    result = 1; goto done; \
} } while (0)

int __real_main(int argc, char **argv);
int location_lookup_example_main(int argc, char **argv);

static int check_route_locations(void)
{
    const char route[] = "route/? +&";
    const char page[] = "{\"b\":{\"member_data\":{\"member_id\":4294967301},\"tracking\":["
                        "{\"route_id\":\"other\"},{\"route_id\":\"route/? +&\",\"n\":2},"
                        "{\"route_id\":\"Route/? +&\"},{\"route_id\":\"route/? +&\\u0000tail\"},"
                        "{\"route_id\":\"route/? +&\",\"n\":3}]},\"z\":{\"tracking\":null},"
                        "\"c\":{\"tracking\":[]},\"a\":{\"extra\":null,\"tracking\":{\"route_id\":\"route/? +&\",\"n\":1}}}";
    const char want[] = "[{\"extra\":null,\"tracking\":[{\"route_id\":\"route/? +&\",\"n\":1}]},"
                        "{\"member_data\":{\"member_id\":4294967301},\"tracking\":[{\"route_id\":\"route/? +&\","
                        "\"n\":2},{\"route_id\":\"route/? +&\",\"n\":3}]}]";
    int result = 0;
    json_object *matches = NULL, *next = NULL, *expected = json_tokener_parse(want);
    json_object *record = NULL, *position = NULL, *borrowed = NULL;
    expect(FILTER_URL, NULL, page);
    CHECK(expected && get_user_locations_for_route(route, &matches) == 0 && matched() &&
          json_object_equal(matches, expected) && json_object_object_get_ex(getJSONResponse(), "a", &record));
    CHECK(json_object_object_get_ex(record, "tracking", &position) && json_object_object_get_ex(position, "route_id", &borrowed));
    json_object_object_add(position, "n", json_object_new_int(99));
    CHECK(json_object_equal(matches, expected));
    const char ordered[] = "[{\"tracking\":{\"route_id\":\"route/? +&\",\"n\":5}},null,"
                           "{\"tracking\":[null,{\"route_id\":\"route/? +&\",\"n\":4}]}]";
    expect(FILTER_URL, NULL, ordered);
    CHECK(get_user_locations_for_route(json_object_get_string(borrowed), &next) == 0 && matched() &&
          json_object_array_length(next) == 2 && json_object_equal(matches, expected));
    for (int i = 0; i < 2; ++i) {
        json_object *positions = json_object_object_get(json_object_array_get_idx(next, i), "tracking");
        CHECK(json_object_get_int(json_object_object_get(json_object_array_get_idx(positions, 0), "n")) == 5 - i);
    }
    json_object_put(next);
    next = NULL;
    const char *empty[] = {"null", "{}", "[]", "[{}, {\"tracking\":[{\"route_id\":null},{},null]}]"};
    for (size_t i = 0; i < sizeof(empty) / sizeof(empty[0]); ++i) {
        expect(FILTER_URL, NULL, empty[i]);
        CHECK(get_user_locations_for_route(route, &next) == 0 && matched() && next && !json_object_array_length(next));
        json_object_put(next);
        next = NULL;
    }
    const char *invalid[] = {"", "{", "1", "[true]", "{\"a\":1}", "[{\"tracking\":1}]", "[{\"tracking\":[false]}]",
                             "[{\"tracking\":{\"route_id\":\"route/? +&\"}},{\"tracking\":{\"route_id\":42}}]"};
    for (size_t i = 0; i < sizeof(invalid) / sizeof(invalid[0]); ++i) {
        expect(FILTER_URL, NULL, invalid[i]);
        CHECK(get_user_locations_for_route(route, &next) == ERR_JSON && matched() && !next);
    }
    expect(FILTER_URL, NULL, "[]");
    status_code = 503;
    CHECK(get_user_locations_for_route(route, &next) == ERR_CURL_RESP && transfers == 1 && !mismatch && !next);
    expect(FILTER_URL, NULL, "[]");
    CHECK(get_user_locations_for_route(route, &next) == 0 && matched() && !getErrorCode());
    json_object_put(next);
    next = NULL;
    expect(NULL, NULL, NULL);
    CHECK(get_user_locations_for_route("", &next) == ERR_PARAM && get_user_locations_for_route(NULL, &next) == ERR_PARAM &&
          get_user_locations_for_route(route, NULL) == ERR_PARAM && !transfers && !next);
done:
    json_object_put(expected);
    json_object_put(next);
    json_object_put(matches);
    return result;
}

static int check_member_export(void)
{
    const char endpoint[] = MEMBER_EXPORT "9223372036854775807";
    const char page[] = "{\"data\":[{\"s\":1,\"su\":\"unit\",\"lt\":\"1.25\",\"m\":4294967317,"
                        "\"lg\":\"-2.5\",\"d\":0,\"ts\":4294967400,\"ts_friendly\":\"later\",\"src\":\"gps\"},"
                        "{\"extra\":null,\"ts\":1}],\"metadata\":{\"more\":false}}";
    int result = 0;
    json_object *expected_page = json_tokener_parse(page);
    expect(endpoint, NULL, page);
    CHECK(expected_page && export_member_tracking_history_v5(INT64_MAX) == 0 && matched() &&
          json_object_equal(getJSONResponse(), expected_page));
    const char *invalid[] = {"", "not JSON", "null", "[]", "{}", "{\"data\":null}", "{\"data\":[null]}"};
    for (size_t i = 0; i < sizeof(invalid) / sizeof(invalid[0]); ++i) {
        expect(endpoint, NULL, invalid[i]);
        CHECK(export_member_tracking_history_v5(INT64_MAX) == ERR_JSON && matched() && !getJSONResponse());
    }
    expect(endpoint, NULL, "{\"data\":[]}");
    status_code = 403;
    CHECK(export_member_tracking_history_v5(INT64_MAX) == ERR_CURL_RESP && transfers == 1 &&
          !mismatch && !getJSONResponse());
    expect(endpoint, NULL, "{\"data\":[]}");
    CHECK(export_member_tracking_history_v5(INT64_MAX) == 0 && matched() && !getErrorCode());
    expect(NULL, NULL, NULL);
    CHECK(export_member_tracking_history_v5(0) == ERR_PARAM && export_member_tracking_history_v5(-1) == ERR_PARAM && !transfers);
done:
    json_object_put(expected_page);
    return result;
}

int __wrap_main(void)
{
    char key[] = "off&line";
    const char locations[] = "[{\"member_id\":17}]";
    const char vehicle_locations[] = "{\"data\":[{\"vehicle_id\":\"A/B &\","
                                     "\"activity_timestamp\":1623456789,\"lat\":40.25,\"lng\":-73.75}]}";
    json_object *ids = NULL, *expected = NULL;
    int result = 0;
    char legacy_key[] = "offline";
    char *args[] = {"RouteDeviceHistory", "export-member", "4294967301", NULL};
    CHECK(setenv("ROUTE4ME_API_KEY", key, 1) == 0);
    expect(MEMBER_EXPORT "4294967301", NULL, "{\"data\":[]}");
    CHECK(__real_main(3, args) == EXIT_SUCCESS && transfers == 1 && !mismatch);
    char *route_args[] = {"LocationLookup", "route-users", "north", NULL};
    expect(FILTER_URL, NULL, "[{\"tracking\":[{\"route_id\":\"north\"},{\"route_id\":\"south\"}]}]");
    CHECK(location_lookup_example_main(3, route_args) == EXIT_SUCCESS && transfers == 1 && !mismatch);
    char empty_key[] = "";
    init(empty_key, 0);
    expect(NULL, NULL, NULL);
    CHECK(export_member_tracking_history_v5(1) == ERR_PARAM && !transfers);
    json_object *none = NULL;
    CHECK(get_user_locations_for_route("r", &none) == ERR_PARAM && !none && !transfers);
    cleanUp();
    init(legacy_key, 0);
    expect(LEGACY "?api_key=offline&tracking=sample-id", NULL, "{\"status\":true}");
    CHECK(asset_tracking("sample-id") == 0 && matched());
    cleanUp();

    init(key, 0);
    CHECK(check_member_export() == 0);
    CHECK(check_route_locations() == 0);

    expect(ENDPOINT "?" KEY "&" QUERY, ENDPOINT "?" QUERY "&" KEY, locations);
    CHECK(search_user_locations("A&B #/") == 0 && matched());
    json_object *items = getJSONResponse(), *member_id = NULL;
    CHECK(json_object_is_type(items, json_type_array) && json_object_array_length(items) == 1);
    CHECK(json_object_object_get_ex(json_object_array_get_idx(items, 0), "member_id", &member_id));
    CHECK(json_object_is_type(member_id, json_type_int) && json_object_get_int(member_id) == 17);

    expect(ENDPOINT "?" KEY, NULL, "[]");
    CHECK(get_user_locations() == 0 && matched());
    CHECK(json_object_is_type(getJSONResponse(), json_type_array) && json_object_array_length(getJSONResponse()) == 0);

    expect(ASSET "?" QUERY "&" KEY, ASSET "?" KEY "&" QUERY, "{\"route_id\":\"r7\"}");
    CHECK(find_asset_route("A&B #/") == 0 && matched());
    json_object *route_id = NULL;
    CHECK(json_object_object_get_ex(getJSONResponse(), "route_id", &route_id));
    CHECK(json_object_is_type(route_id, json_type_string) && !strcmp(json_object_get_string(route_id), "r7"));

    ids = json_tokener_parse("[\"A/B &\",\"A/B &\",\"\\u00e9\\u0000X\",\"3\",\"4\",\"5\",\"6\",\"7\",\"8\",\"9\",\"10\"]");
    expected = json_tokener_parse(vehicle_locations);
    CHECK(ids && expected);
    expect(VEHICLES "ids%5B0%5D=A%2FB%20%26&ids%5B1%5D=A%2FB%20%26&ids%5B2%5D=%C3%A9%00X"
           "&ids%5B3%5D=3&ids%5B4%5D=4&ids%5B5%5D=5&ids%5B6%5D=6&ids%5B7%5D=7&ids%5B8%5D=8"
           "&ids%5B9%5D=9&ids%5B10%5D=10&" KEY, NULL, vehicle_locations);
    CHECK(get_vehicle_locations_v5(ids) == 0 && matched() && json_object_equal(getJSONResponse(), expected));
    CHECK(json_object_array_length(ids) == 11 && json_object_get_string_len(json_object_array_get_idx(ids, 2)) == 4);
    json_object_put(ids);
    ids = NULL;

    expect(NULL, NULL, NULL);
    CHECK(get_vehicle_locations_v5(NULL) == ERR_PARAM);
    const char *invalid_ids[] = {"{}", "[]", "[\"ok\",null]", "[42]", "[\"\"]"};
    for (size_t i = 0; i < sizeof(invalid_ids) / sizeof(invalid_ids[0]); ++i) {
        ids = json_tokener_parse(invalid_ids[i]);
        CHECK(ids && get_vehicle_locations_v5(ids) == ERR_PARAM && transfers == 0);
        json_object_put(ids);
        ids = NULL;
    }
    ids = json_tokener_parse("[\"one\"]");
    CHECK(ids);
    expect(VEHICLES "ids%5B0%5D=one&" KEY, NULL, "{} trailing");
    CHECK(get_vehicle_locations_v5(ids) == ERR_JSON && matched() && !getJSONResponse());
    expect(VEHICLES "ids%5B0%5D=one&" KEY, NULL, "{\"data\":[]}");
    CHECK(get_vehicle_locations_v5(ids) == 0 && matched() && getJSONResponse());

    const char track[] = "{\"data\":[{\"route_id\":\"r7\",\"member_id\":7,\"lat\":\"40.25\","
                         "\"lng\":\"-73.75\",\"speed\":0,\"timestamp\":1610000000}]}";
    const char vehicle_id[] = "v/7 &";
    expect(TRACK, NULL, track);
    CHECK(get_vehicle_track_v5(vehicle_id, NULL, NULL) == 0 && matched());
    json_object *points = NULL, *timestamp = NULL;
    CHECK(json_object_object_get_ex(getJSONResponse(), "data", &points) && json_object_is_type(points, json_type_array));
    CHECK(json_object_object_get_ex(json_object_array_get_idx(points, 0), "timestamp", &timestamp) &&
          json_object_get_int64(timestamp) == 1610000000);
    expect(TRACK "&start=2020-01-01&end=2022-12-31", NULL, track);
    CHECK(get_vehicle_track_v5(vehicle_id, "2020-01-01", "2022-12-31") == 0 && matched());
    expect(TRACK "&start=2020-01-01%2B00%3A00", NULL, "{\"data\":[]}");
    CHECK(get_vehicle_track_v5(vehicle_id, "2020-01-01+00:00", NULL) == 0 && matched());
    expect(TRACK "&end=", NULL, "{\"data\":[]}");
    CHECK(get_vehicle_track_v5(vehicle_id, NULL, "") == 0 && matched());
    const char vehicle_profile[] = "{\"vehicle_id\":\"v1\",\"vehicle_license_plate\":\"A+B &/\","
                                   "\"profile\":{\"name\":\"Service van\"}}";
    expect(LICENSE, NULL, vehicle_profile);
    CHECK(get_vehicle_profile_by_license_plate_v5("A+B &/") == 0 && matched());
    json_object *profile = NULL, *name = NULL;
    CHECK(json_object_object_get_ex(getJSONResponse(), "profile", &profile));
    CHECK(json_object_object_get_ex(profile, "name", &name) && !strcmp(json_object_get_string(name), "Service van"));
    expect(LICENSE, NULL, "{} trailing");
    CHECK(get_vehicle_profile_by_license_plate_v5("A+B &/") == ERR_JSON && matched() && !getJSONResponse());

    const char route[] = "{\"route_id\":\"r/7 &#\",\"tracking_history\":["
                         "{\"ts\":\"2020-01-01 00:00:00\"},{\"ts\":\"2020-01-01 00:01:00\"}]}";
    expect(HISTORY, NULL, route);
    CHECK(get_route_tracking_history("r/7 &#") == 0 && matched());
    json_object *history = NULL;
    CHECK(json_object_object_get_ex(getJSONResponse(), "route_id", &route_id));
    CHECK(json_object_is_type(route_id, json_type_string) && !strcmp(json_object_get_string(route_id), "r/7 &#"));
    CHECK(json_object_object_get_ex(getJSONResponse(), "tracking_history", &history));
    CHECK(json_object_is_type(history, json_type_array) && json_object_array_length(history) == 2);
    expect(HISTORY, NULL, "{} trailing");
    CHECK(get_route_tracking_history("r/7 &#") == ERR_JSON && matched() && !getJSONResponse());

    struct DeviceHistoryDateRange range = {0, INT64_C(4294967317)};
    const char sample[] = "[{\"lt\":40.25,\"lg\":-75.5,\"ts\":\"4294967317\"}]";
    const char member_query[] = MEMBER_DEVICE "&time_period=custom&member_id=4294967301&format=json"
                                "&start_date=0&end_date=4294967317";
    expect(ROUTE_DEVICE "&time_period=today", NULL, sample);
    CHECK(get_route_device_history("r/7 &#", "today", NULL) == 0 && matched());
    CHECK(json_object_is_type(getJSONResponse(), json_type_array) && json_object_array_length(getJSONResponse()) == 1);
    expect(ROUTE_DEVICE "&time_period=custom&start_date=0&end_date=4294967317", NULL, "[]");
    CHECK(get_route_device_history("r/7 &#", "custom", &range) == 0 && matched());
    expect(MEMBER_DEVICE "&time_period=last%20%26%207&member_id=4294967301&format=json", NULL, sample);
    CHECK(get_member_route_device_history(INT64_C(4294967301), "r/7 &#", "last & 7", NULL) == 0 && matched());
    expect(member_query, NULL, "[] trailing");
    CHECK(get_member_route_device_history(INT64_C(4294967301), "r/7 &#", "custom", &range) == ERR_JSON &&
          matched() && !getJSONResponse());
    expect(member_query, NULL, sample);
    CHECK(get_member_route_device_history(INT64_C(4294967301), "r/7 &#", "custom", &range) == 0 && matched());
    expect(NULL, NULL, NULL);
    CHECK(get_route_device_history(NULL, "today", NULL) == ERR_PARAM);
    CHECK(get_route_device_history("r", "", NULL) == ERR_PARAM);
    CHECK(get_route_device_history("r", "custom", NULL) == ERR_PARAM);
    CHECK(get_route_device_history("r", "today", &range) == ERR_PARAM);
    CHECK(get_member_route_device_history(0, "r", "today", NULL) == ERR_PARAM);
    range.start_date = range.end_date + 1;
    CHECK(get_route_device_history("r", "custom", &range) == ERR_PARAM && transfers == 0);

    expect(ENDPOINT "?" KEY, NULL, "[] trailing");
    CHECK(get_user_locations() == ERR_JSON && matched() && !getJSONResponse());

    expect(NULL, NULL, NULL);
    CHECK(search_user_locations(NULL) == ERR_PARAM && search_user_locations("") == ERR_PARAM);
    CHECK(find_asset_route(NULL) == ERR_PARAM && find_asset_route("") == ERR_PARAM);
    CHECK(get_route_tracking_history(NULL) == ERR_PARAM && get_route_tracking_history("") == ERR_PARAM);
    CHECK(get_vehicle_track_v5(NULL, NULL, NULL) == ERR_PARAM && get_vehicle_track_v5("", NULL, NULL) == ERR_PARAM);
    CHECK(get_vehicle_track_v5(".", NULL, NULL) == ERR_PARAM && get_vehicle_track_v5("..", NULL, NULL) == ERR_PARAM);
    CHECK(get_vehicle_profile_by_license_plate_v5(NULL) == ERR_PARAM && get_vehicle_profile_by_license_plate_v5("") == ERR_PARAM);
    CHECK(transfers == 0);
done:
    json_object_put(expected);
    json_object_put(ids);
    cleanUp();
    return result;
}
