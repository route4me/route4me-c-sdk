
#ifndef croute4me
#define croute4me route4me

#include <json-c/json.h>
#include <stddef.h>
#include <stdint.h>

#if defined(__GNUC__)
#define ROUTE4ME_DEPRECATED(message) __attribute__((deprecated(message)))
#elif defined(_MSC_VER)
#define ROUTE4ME_DEPRECATED(message) __declspec(deprecated(message))
#else
#define ROUTE4ME_DEPRECATED(message)
#endif

void init(char*, int);
void cleanUp(void);

struct response_data
{
    char* m_raw_resp;    
    json_object* m_json_resp;
    char* m_err_msg;
    int m_err_code;
};

struct MapPoint
{
    double lat;
    double lng;
};

struct Limit
{
    int offset;
    int limit;
};

struct Member
{
    char email[40];
    char password1[50];
    char password2[50];
    char session_guid[100];
    char format[10];
    char plan[10];
    char member_type[10];
    char industry[10];
    char first_name[20];
    char last_name[20];
    int check_terms;
    char device_type[20];
};

enum ReqType {
    REQ_GET,
    REQ_POST,
    REQ_PUT,
    REQ_DELETE,
    REQ_PATCH
};

enum
{
    ERR_HTTP = -1,
    ERR_PARAM = -2,
    ERR_SYNTAX = -3,
    ERR_PARAM_TP = -4,
    ERR_CURL = -5,
    ERR_CURL_RESP = -6,
    ERR_CURL_EMPTY = -7,
    ERR_JSON = -8,
    ERR_API = -9,

    OPTIMIZATION_STATE_INITIAL = 1,
    OPTIMIZATION_STATE_MATRIX_PROCESSING = 2,
    OPTIMIZATION_STATE_OPTIMIZING = 3,
    OPTIMIZATION_STATE_OPTIMIZED = 4,
    OPTIMIZATION_STATE_ERROR = 5,
    OPTIMIZATION_STATE_COMPUTING_DIRECTIONS = 6,

    ROUTE4ME_METRIC_EUCLIDEAN = 1,
    ROUTE4ME_METRIC_MANHATTAN = 2,
    ROUTE4ME_METRIC_GEODESIC = 3,
    ROUTE4ME_METRIC_MATRIX = 4,
    ROUTE4ME_METRIC_EXACT_2D = 5,

    TSP = 1,
    VRP = 2,
    CVRP_TW_SD = 3,
    CVRP_TW_MD = 4,
    TSP_TW = 5,
    TSP_TW_CR = 6,
    BBCVRP = 7
};

/* Response pointers are borrowed from the SDK and may be invalidated by the next
 * request or cleanUp(). Do not free them. Use json_object_get() to retain a JSON
 * response beyond that lifetime, and json_object_put() to release the retained
 * reference. getCurrentResponse() copies the structure, not the pointed-to data.
 */
struct response_data getCurrentResponse(void);
int getErrorCode(void);
char* getErrorMessage(void);
char* getRawResponse(void);
json_object* getJSONResponse(void);

/* Routes functionality */

struct ScheduleCalendarQuery {
    const char *date_from_string;
    const char *date_to_string;
    const char *member_id;
    int timezone_offset_minutes;
    int orders;
    int ab;
    int routes_count;
};

/** Read the V4 schedule calendar. Dates use YYYY-MM-DD. Pass NULL for
 * either date or for member_id to omit that filter. Empty date strings
 * return ERR_PARAM. Set orders, ab and routes_count to 0 or 1 to
 * select scheduled orders, address book contacts and route counts.
 */
int get_schedule_calendar(const struct ScheduleCalendarQuery *query);

/** Update a V5 recurring schedule by UID with the caller's nonempty JSON body. */
int update_schedule(const char *uid, const char *json_body);

/** List V5 route schedules. Read the result using the SDK response getters. */
int get_route_schedules(void);

/** List all recurring schedules, or use the paginated endpoint with optional positive page sizes. */
int list_schedules(void);
int list_schedules_page(const uint32_t *page, const uint32_t *per_page);

/** Read one schedule definition by UID or the schedule assigned to one route. */
int get_schedule(const char *uid);
int get_route_schedule(const char *route_id);

/** Preview a route's schedule between two YYYY-MM-DD dates. */
int get_route_schedule_preview(const char *route_id, const char *start, const char *end);

/** Read the service's copy indicator through the response getters. */
int is_scheduled_route_copy(const char *route_id);

/** Look up generated route copies with the configured query key. The JSON
 * body is sent verbatim. The PHP request uses route_id, schedule_uid and
 * route_date. Callers supplying schedule_id retain that spelling. */
int get_scheduled_route_copies(const char *json_query);

/** Look up copies with bearer authentication and a caller-owned JSON object.
 * The .NET request fields route_id, schedule_id and route_date are strings.
 * The reply can contain parent_route_id and a scheduled_routes array. */
int get_scheduled_route_copies_bearer_v5(const char *json_query);

/** Update the schedule assigned to a route using the caller's nonempty JSON body. */
int update_route_schedule(const char *route_id, const char *json_body);

/** Delete the schedule assignment for one route and keep the route. The reply
 * available through the response getters is {"status": true}. */
int delete_route_schedule(const char *route_id);

/** \deprecated Use delete_route_schedule(). Both functions now send the same
 * request, which deletes the schedule assignment and keeps the route. Earlier
 * versions of this function called an address that deleted the route itself.
 * To delete a route, use delete_route(). The return codes are unchanged. The
 * response getters now expose the delete_route_schedule() reply. */
ROUTE4ME_DEPRECATED("use delete_route_schedule()")
int delete_route_schedule_items(const char *route_id);

/** Create a recurring schedule from its JSON definition. */
int create_schedule(const char *json_body);

/** Assign a recurring schedule to a route using a JSON body with route_id and schedule_uid. */
int create_route_schedule(const char *json_body);

/** Create a master route from a JSON body containing the route and schedule configuration. */
int create_master_route(const char *json_body);

/** Delete a schedule by UID. Pass 0 to keep associated routes or 1 to delete them. */
int delete_schedule(const char *uid, int with_routes);

/** Replace a single route's recurring schedule with the supplied JSON configuration. */
int replace_route_schedule(const char *route_id, const char *json_body);

/** Replace a route's schedule with bearer authentication. The route ID is
 * encoded as one path segment. The JSON object is sent verbatim. The response
 * getters retain the full schedule record or its data array envelope. */
int replace_route_schedule_bearer_v5(const char *route_id, const char *json_body);

/** \brief Get single route
 * \param offset
 * \param limit
 * \return \c 0 if the response was successfully received, \c error code if an error occurred.
*/
int get_route_q(int offset, int limit);

/** \brief Gets a status update on all
* optimization problems for a specific API key.
* \return \c 0 if the response was successfully received, \c error code if an error occurred.
*/
int get_multiple_routes(void);

/** \brief Gets a Route by ID.
* \param route_id route ID
* \return \c 0 if the response was successfully received, \c error code if an error occurred.
*/
int get_route_by_id(const char *route_id);

/** Retrieve the full V4 route response, including its device tracking history. */
int get_route_tracking_history(const char *route_id);

/** Export the V5 JSON tracking history for a positive member ID. The response
 * getters expose the complete object and its ordered data array, including
 * any additional fields supplied by the service. */
int export_member_tracking_history_v5(int64_t member_id);

/** Unix timestamps in seconds for a custom device history period. */
struct DeviceHistoryDateRange {
    int64_t start_date;
    int64_t end_date;
};

/** Read route device history from the root tracking endpoint. For a named
 * period such as "today", pass NULL for range. For "custom", pass both dates. */
int get_route_device_history(const char *route_id, const char *time_period,
                             const struct DeviceHistoryDateRange *range);

/** Read JSON device history for one member and route from the tracking API.
 * The time period and range follow the same rules as get_route_device_history. */
int get_member_route_device_history(int64_t member_id, const char *route_id, const char *time_period,
                                    const struct DeviceHistoryDateRange *range);

enum DeviceLocationHistoryResult {
    DEVICE_HISTORY_FULL_RESPONSE,
    DEVICE_HISTORY_NONEMPTY_DATA
};

/** Read JSON tracking history for a route without a member filter. Use NULL bounds for a named
 * period or pass Unix seconds for either or both bounds with "custom". NONEMPTY_DATA requests
 * JSON explicitly and exposes a NULL parsed result for an empty data array. The raw getter
 * retains the complete response in either mode. */
int get_device_location_history_v4(const char *route_id, const char *period, const int64_t *start_date,
                                   const int64_t *end_date, enum DeviceLocationHistoryResult view);

/** Read the current V5 status of a route. */
int get_route_status_v5(const char *route_id);

/** Optional V5 history filters. Use "asc" or "desc" for order_by and Unix
 * seconds for start and end. NULL fields use the service defaults. */
struct RouteStatusHistoryQuery {
    const char *order_by;
    const int64_t *start;
    const int64_t *end;
};
int get_route_status_history_v5(const char *route_id, const struct RouteStatusHistoryQuery *query);

/** Revert the route to its previous V5 status. */
int rollback_route_status_v5(const char *route_id);

/** Submit a V5 status update. The JSON body supplies status, position and optional timestamp. */
int update_route_status_v5(const char *route_id, const char *json_body);

/** Set routes to planned using a JSON object with a route_ids array. */
int set_planned_route_status_v5(const char *json_body);

/** Set the status of one or more route stops. Supply a JSON object containing
 * a numeric destination_ids array and status "Skipped", "Completed", "Failed"
 * or "Empty". Read the complete reply with the standard response accessors. */
int update_route_stop_status_v5(const char *json_body);

/** POST a stop-status update with the configured API key as a bearer token.
 * Supply a nonempty array of positive signed 64-bit destination_ids and a status
 * string in the JSON object. Optional http_status receives the actual HTTP
 * status or zero before a response. A successful call exposes the full JSON
 * acknowledgment, including any false status and service-provided fields. */
int update_route_stop_status_bearer_v5(const char *json_body, long *http_status);

/** Route list query objects are optional and caller-owned. Fields may contain
 * strings, integers or booleans; the SDK supplies api_key. */
int get_route_list_v4(const json_object *query);

/** Read V5 routes using optional scalar query fields and an optional JSON filter body. */
int get_routes_v5(const json_object *query, const char *json_filters);

/** Read one route's custom data as an object of string values. The route ID
 * must contain exactly 32 hexadecimal digits. All three custom data reads
 * use the configured API key as a bearer token. */
int get_route_custom_data_v5(const char *route_id);

/** Update one route's custom data with bearer authentication. Supply a
 * 32-digit hexadecimal route ID and a caller-owned JSON object of string
 * values. The request sends the object verbatim, including an empty object.
 * The response getters expose the full returned custom data map. */
int update_route_custom_data_v5(const char *route_id, const char *json_body);

/** Read custom data for multiple routes. Supply a nonempty, borrowed array
 * of strings. The request preserves their order and duplicates. The full
 * response contains a data object mapping route IDs to custom data objects. */
int get_bulk_route_custom_data_v5(const char *const *route_ids, size_t count);

/** Read the organization's distinct route custom data keys as a JSON string array. */
int list_route_custom_data_keys_v5(void);

/** Read routes through the V5 fallback service using optional query fields. */
int get_fallback_routes_v5(const json_object *query);

/** Read the V5 /routes/list resource. Supply filters.route_id in the JSON body
 * when selecting a route by ID, and access the complete response via the getters. */
int get_route_list_v5(const json_object *query, const char *json_filters);

/** Read the add-on routes collection with optional limit and offset. */
int get_addon_routes_v5(const json_object *query);

/** Read V5.1 routes using JSON filters, ordering, pagination and timezone. */
int filter_routes_v51(const char *json_filters);

/** Select the V5 routes service used for data table reads. */
enum RouteDataTableSource {
    ROUTE_DATA_TABLE_DEFAULT,
    ROUTE_DATA_TABLE_FALLBACK
};

/** Get the data table configuration for the selected service. */
int get_route_data_table_config(enum RouteDataTableSource source);

/** Get a page of routes. Pass NULL for server defaults, or a borrowed JSON
 * object with string, integer or boolean query values. For example, page and
 * per_page select a page, and query filters the results. Boolean values are
 * encoded as 1 or 0. Use names containing lowercase letters, digits or
 * underscores. The SDK sends the configured API key as a bearer token. */
int get_route_data_table_page(enum RouteDataTableSource source, const json_object *query);

/** Query the fallback V5 route table using the configured API key in the URL.
 * Supply a JSON object with optional query, filters, directions, notes, page,
 * per_page, order_by and timezone fields, or [] for an empty PHP filter set.
 * The request sends the original JSON bytes. The response getters expose
 * the complete JSON reply for HTTP 200, 201 or 202. A non-null top-level
 * errors field returns ERR_API and keeps the reply available. An empty
 * HTTP 204 succeeds with an empty raw response and NULL JSON. */
int get_fallback_route_data_table_query_key_v5(const char *filters_json);

/** Read the route data table with a JSON filter document. Fields may include
 * filters, search_query, page, per_page, order_by and timezone. */
int get_route_data_table(enum RouteDataTableSource source, const char *filters_json);

enum RouteLookupAuth { ROUTE_LOOKUP_BEARER, ROUTE_LOOKUP_QUERY_KEY };

/** Look up candidate routes for a destination. Supply a caller-owned JSON
 * object with numeric lat and lng and either scheduled_for (YYYY-MM-DD) or
 * a nonempty route_ids array of strings. Both selectors may be supplied.
 * The query-key profile requires "route_info_server":"v5" in the object.
 * Both profiles send the original JSON bytes, including optional filters.
 * The response getters expose the complete array of candidate objects. */
int lookup_route_destination_v5(enum RouteLookupAuth auth, const char *json_body);

/** \brief Gets info about a Route.
* \param props api call parameters
* \return \c 0 if the response was successfully received, \c error code if an error occurred.
*/
int get_route(json_object* props);

/** \brief Gets routes by path points
* \param route id
* \param route_path_outputtest/SetGps.c
* \return \c 0 if the response was successfully received, \c error code if an error occurred.
*/
int get_route_path_points(const char* route_id, const char* route_path_output);

/** \brief Gets routes by directions
* \param route id
* \param directions - 1 or 0
* \return \c 0 if the response was successfully received, \c error code if an error occurred.
*/
int get_route_directions(const char* route_id, int directions);

enum RouteGeometryOperation {
    ROUTE_GEOMETRY_POINTS,
    ROUTE_GEOMETRY_COMPRESSED_POINTS,
    ROUTE_GEOMETRY_DIRECTIONS,
    ROUTE_GEOMETRY_RECOMPUTE
};

/** Send a V4 route geometry request with a caller-supplied JSON object.
 * Points and directions use POST with the route document; recomputation uses
 * PUT with its parameters document. The SDK sends the original JSON bytes.
 * The response getters expose the complete route object, including any path
 * and directions returned by the service. */
int request_route_geometry_v4(enum RouteGeometryOperation operation, const char *route_id, const char *json_body);

/** Rename a route using a nonempty route ID and UTF-8 name. On HTTP 200
 * through 303 the response getters expose the complete status object or JSON
 * null. Check for success equal to true to confirm the rename; error may
 * contain the service's explanation. Unsuccessful HTTP replies retain their
 * raw response for inspection. */
int rename_route_v4(const char *route_id, const char *route_name);

/** \brief Gets routes by query
* \param route id
* \param query - text pattern
* \return \c 0 if the response was successfully received, \c error code if an error occurred.
*/
int get_route_query(const char* route_id, const char* query);

/** Add destinations to a route. Supply a nonempty route ID and a caller-owned
 * object with an ordered addresses array and optional boolean optimal_position.
 * All envelope and address fields are sent. On HTTP 2xx the response getters
 * expose the full returned route object. */
int add_route_destinations(const char *route_id, json_object *envelope);

/** Remove one destination from a route using its route and destination IDs.
 * Both strings must be nonempty. The configured API key authenticates the
 * request. On HTTP 200 the response getters expose the complete reply,
 * including true, false, null or an absent deleted field. A JSON null reply
 * also succeeds. Check for a true deleted field to confirm deletion. */
int remove_address_from_route(const char* route_id, const char* destination_id);

/** \brief Update route with JSON data
* \param route id
* \param destination id
* \param JSON object
* \return \c 0 if the response was successfully received, \c error code if an error occurred.
*/
int update_route(const char* route_id, const char* dest_id, char* data);

/** \brief Clone the route
* \param route id
* \param to - redirect to page or return JSON for "none"
* \return \c 0 if the response was successfully received, \c error code if an error occurred.
*/
int duplicate_route(const char* route_id, const char* to);

/** \brief Delete a Route by ID.
* \param route_id route ID
* \return \c 0 if the response was successfully received, \c error code if an error occurred.
*/
int delete_route(const char *route_id);

/** Delete one or more routes in a single V4 request. Pass a nonempty borrowed
 * array of nonblank, comma-free IDs. Order and duplicates are preserved.
 * Read deleted, async (when supplied), route_id and route_ids from the full
 * reply through the standard raw and JSON response getters. */
int delete_routes_v4(const char *const route_ids[], size_t count);

/** Delete routes through V5 using the same ID array and response conventions.
 * The configured API key is used as a bearer token. */
int delete_routes_v5(const char *const route_ids[], size_t count);

enum RouteBreakAuth { ROUTE_BREAK_BEARER, ROUTE_BREAK_QUERY_KEY };
enum RouteBreakRule {
    ROUTE_BREAK_AFTER_ELAPSED_TIME,
    ROUTE_BREAK_AFTER_LOCATIONS,
    ROUTE_BREAK_AFTER_SERVICE_TIME,
    ROUTE_BREAK_AFTER_TRAVEL_TIME
};

/** Send a caller-owned V5 route-break JSON object verbatim. It contains a
 * route_id array of strings, a breaks array of objects, and a boolean
 * replace_existing_breaks. Each break has a type string, an integer duration
 * and a params array of integers. Both methods use the
 * configured API key via the specified authentication method. Read the full
 * HTTP 200 JSON object, including any service status, through the SDK getters. */
int create_route_breaks_v5(enum RouteBreakAuth auth, const char *json_body);

/** Insert one break rule. The builder repeats amount once per supplied
 * route ID in input order. Pass 0 or 1 for replace_existing_breaks.
 * route_ids is borrowed and may be NULL when route_count is zero. */
int insert_route_break_v5(enum RouteBreakAuth auth, enum RouteBreakRule rule, int duration, int amount,
                          int replace_existing_breaks, const char *const *route_ids, size_t route_count);

/** \brief Merge two or more routes at a depot.
* \param route_ids Comma-separated route IDs in merge order.
* \param depot_address Address of the combined route's depot.
* \param point Latitude and longitude of the depot in degrees.
* \param remove_origin Pass 1 to remove the original routes or 0 to keep them.
* \return \c 0 if the response was successfully received, \c error code if an error occurred.
*/
int merge_routes(const char* route_ids, const char* depot_address, struct MapPoint point, int remove_origin);

/** Merge routes using the action's JSON array form. Supply a caller-owned array
 * of at least two nonempty string IDs in merge order. */
int merge_routes_by_ids(json_object *route_ids);

/** V5 export form options. NULL format selects "csv". NULL all_custom_fields
 * selects 1 (true), or point it to 0 or 1. Column names are borrowed and
 * may repeat. Their order is preserved. */
struct RouteExportOptions {
    const char *format;
    const int *all_custom_fields;
    const char *const *columns;
    size_t column_count;
};

/** Export one route using its ID and the configured key. Pass NULL options
 * for CSV with all custom fields. On success read exactly *length bytes from
 * getRawResponse() before the next request or cleanUp(). An export may be
 * empty or contain zero bytes. length is required and is reset on error. */
int export_route_v5(const char *route_id, const struct RouteExportOptions *options, size_t *length);

/** \brief Share route
* \param route_id route ID
* \param email - send route data there
* \param format
* \return \c 0 if the response was successfully received, \c error code if an error occurred.
*/
int share_routes(const char* route_id, const char* email, const char* format);

/** \brief Returns route destination details.
* \param route_id
* \param destination id
* \return \c 0 if the response was successfully received, \c error code if an error occurred.
*/
int get_address(const char* route_id, const char* destination_id);

/** Read one destination using the V4 address endpoint. Supply a nonempty
 * route ID and a positive numeric destination ID. Use the SDK response getters.
 */
int get_route_destination_address(const char *route_id, int64_t destination_id);

/** Read or update V5 route destination columns using bearer authentication.
 * The GET takes a nonempty configurator key. The PUT sends a caller-owned
 * JSON object. Its order array lists column IDs in the desired order.
 * The response getters retain each full JSON object. */
int get_route_destination_columns_v5(const char *columns_configurator_key);
int update_route_destination_columns_v5(const char *json_body);

/** Read available V5 destination fields, a destination by its string ID, or a
 * destination by label code. The ID is one path segment. The label code is a
 * nonempty query value. */
int get_route_destination_fields_v5(void);
int get_route_destination_v5(const char *id);
int get_route_destination_by_label_v5(const char *label_code);

/** Delete a V5 destination using its ID and the configured query API key.
 * The response getters expose the full destination record returned by the service. */
int delete_route_destination_v5(const char *id);

/** Update a V5 destination with one JSON object. Fields can include route_id,
 * route_destination_id, is_visited, lat and lng. Send the original document
 * using the configured query API key and expose the full returned record. */
int update_route_destination_v5(const char *json_body);

/** Read destinations for an order or list them using a JSON request object.
 * The list sends all supplied filters, ordering, pagination and field choices
 * verbatim. The replies can contain an items array. */
int get_route_destinations_by_order_v5(const char *order_uuid);
int list_route_destinations_v5(const char *json_body);

/** Request a sequence using a JSON object with a nonempty coordinates array.
 * Each coordinate supplies numeric lat and lng. The reply can contain an
 * optimized_sequence array of integer indexes. */
int get_route_destination_sequence_v5(const char *json_body);

/** Update a destination using the V4 address endpoint and a nonempty JSON
 * body containing the address attributes to change. Input remains caller-owned.
 */
int update_route_destination_address(const char *route_id, int64_t destination_id, const char *json_body);

/** Update a V4 address using a caller-owned JSON object and the configured API key.
 * The SDK sends every supplied field, including empty strings, zero and false.
 * A nonempty string route_id and a finite numeric route_destination_id are also
 * sent in the URL when present. Both identifiers are optional. On HTTP 200,
 * inspect the complete address object or JSON null with the response getters. */
int update_route_address_v4(json_object *address);

/** Remove one route destination using a bodyless V4 address DELETE. HTTP
 * 200 through 303 are accepted. The raw reply and any decoded JSON are
 * available through the response getters. An optional deleted output is 1
 * for true, 0 for false or -1 for an absent/null acknowledgement or an error.
 * Requesting the output requires any non-null deleted field to be boolean.
 * Pass NULL to ignore the acknowledgement, including a non-JSON reply. */
int remove_route_destination_v4(const char *route_id, int64_t destination_id, int *deleted);

/** Remove one destination from an optimization using the V4 API host. */
int remove_optimization_destination_v4(const char *optimization_id, int64_t destination_id);

/** Delete one or more destinations by ID using the multipart V4 action.
 * Supply nonblank IDs without commas. Their order and duplicates are preserved.
 * The response getters expose the full JSON reply. An empty HTTP 204 is a
 * successful acknowledgment. A non-null top-level errors field returns ERR_API. */
int delete_route_destinations_v4(const char *const destination_ids[], size_t count);

/** Set route destination sequence numbers from an addresses JSON array inside an object.
 * Pass NULL for destination_id to scope the request only by route. */
int resequence_route_v4(const char *route_id, const int64_t *destination_id, const char *json_body);

/** A destination in the ordered address move. A depot may omit sequence_no.
 * A NULL is_depot omits the flag; otherwise supply 0 or 1. */
struct RouteAddressMove {
    int64_t route_destination_id;
    const int64_t *sequence_no;
    const int *is_depot;
};

/** Move the ordered destinations into route_id at the given nonnegative positions.
 * HTTP 200 through 399 returns the decoded JSON. Other HTTP replies return
 * ERR_CURL_RESP and a JSON object containing a nonempty array of error strings.
 * The response getters expose only that sanitized object on an HTTP error. */
int move_addresses_to_route_v4(const char *route_id, const struct RouteAddressMove *addresses, size_t count);

/** Move a destination to another route. Pass NULL to omit the insertion point,
 * or the positive ID of the destination after which it should be inserted.
 * Read the service's success and error fields with the response getters. */
int move_route_destination(const char *to_route_id, int64_t destination_id, const int64_t *after_destination_id);

/** Reoptimize or resequence a whole route using the V3 action. Pass 0 or 1 for
 * disable_optimization and a service criterion such as "Distance" or "Time". */
int reoptimize_route_v3(const char *route_id, int disable_optimization, const char *criterion);

/** Reoptimize a V4 route. Pass 1 for remaining to optimize only unvisited stops,
 * 0 to include all stops, or NULL for the service default. The JSON body is optional. */
int reoptimize_route_v4(const char *route_id, const int *remaining, const char *json_body);

/** Optimize a V4 route using a JSON object with disable_optimization and optimize fields. */
int optimize_route_by_criteria_v4(const char *route_id, const char *json_settings);

/** Set the visited flag (0 or 1) for a route destination. Pass NULL to omit
 * member_id. The response getters expose the service's count of marked addresses.
 */
int set_route_address_visited(const char *route_id, int64_t address_id, int visited, const int64_t *member_id);

/** Set the departed flag (0 or 1) for a route destination. Pass NULL to omit
 * member_id. The response getters expose the service's full status object.
 */
int set_route_address_departed(const char *route_id, int64_t address_id, int departed, const int64_t *member_id);

/** Update a V4 destination's visited/departed flag, returning the updated address.
 * The flag must be 0 or 1. */
int set_route_destination_visited_v4(const char *route_id, int64_t destination_id, int visited);
int set_route_destination_departed_v4(const char *route_id, int64_t destination_id, int departed);

/** Use the departure action's PUT form for a specific member and read its status object. */
int update_route_address_departure(const char *route_id, int64_t address_id, int departed, int64_t member_id);

/** Set the visited flag (0 or 1) using the visit action's bodyless PUT.
 * Both address_id and member_id must be positive. Read the service's boolean
 * status, including false, from the full JSON response object. */
int update_route_address_visit(const char *route_id, int64_t address_id, int visited, int64_t member_id);

/** PUT a 0 or 1 visit flag to /api/address/update_address_visited.php. Route
 * and address IDs are nonempty strings. The signed member ID is always sent.
 * For any completed HTTP response, read exactly *response_size bytes from
 * getRawResponse(), including on HTTP errors. HTTP 2xx succeeds, including
 * an empty reply. Other HTTP statuses return ERR_CURL_RESP. No JSON is parsed.
 * response_size is required. Optional http_status is zero until available. */
int update_route_address_visited_raw(const char *route_id, const char *address_id, int visited,
                                     int64_t member_id, size_t *response_size, long *http_status);

/** Mark an address using the route mark-visited endpoint. Empty or NULL IDs,
 * a zero member ID and a cleared visit flag are omitted from the query.
 * On HTTP 200, status receives the returned boolean (zero when absent or null).
 * The complete reply is available through the response getters. */
int mark_route_address_visited(const char *route_id, const char *address_id, int visited,
                               int64_t member_id, int *status);

/** Update a V4 destination's detected visit or departure using a JSON boolean
 * body. Supply 0 or 1 and a positive destination ID. The SDK response getters
 * retain the complete updated address. */
int mark_route_destination_detected_visited_v4(const char *route_id, int64_t destination_id, int visited);
int mark_route_destination_detected_departed_v4(const char *route_id, int64_t destination_id, int departed);

/** Update either or both address flags in one V4 request. NULL omits a query
 * identifier or a flag. Supply 0 or 1 for each flag. Both address update
 * operations accept JSON on HTTP 200, 201 or 202 and an empty HTTP 204. */
int set_route_address_flags_v4(const char *route_id, const int64_t *destination_id,
                               const int *visited, const int *departed);

/** Update a destination with a parameters object and an ordered addresses
 * array. Both are caller-owned. NULL values are sent as JSON null. An empty
 * parameters object serializes as an empty PHP property list ([]). Either
 * query identifier and the single optional HTTP header may be NULL. */
int update_route_address_collection_v4(const char *route_id, const int64_t *destination_id,
                                       const json_object *parameters, const json_object *addresses, const char *header);

/** \brief Add a route note using multipart form fields.
* \param route_id route ID
* \param destination_id route destination ID
* \param notes note text for strNoteContents; NULL preserves the value in data.
*              An empty string explicitly replaces that value with empty text.
* \param device_type device type
* \param point required location, including fractional latitude and longitude
* \param data optional JSON object containing additional form fields, such as
*             strUpdateType and custom_note_type[ID]. NULL or an empty string
*             supplies no extra fields. Strings are sent as text; other values
*             are sent as JSON. File names are text, never opened as local files.
* The caller's strings remain unchanged. Invalid JSON or a nonobject value in
* data, or a NULL point, returns ERR_PARAM without sending a request.
* \return \c 0 if the response was successfully received, \c error code if an error occurred.
*/
int add_route_notes(const char *route_id, const char *destination_id, const char *notes, const char* device_type,
                    const struct MapPoint* point, const char *data);

/** \brief Get route notes
* \param route_id
* \param destination id
* \return \c 0 if the response was successfully received, \c error code if an error occurred.
*/
int get_route_notes(const char* route_id, const char* destination_id);

enum RouteAddressNotesFlag { ROUTE_ADDRESS_NOTES_ONE, ROUTE_ADDRESS_NOTES_TRUE };

/** Read the V4 address record with its notes using either the numeric (1) or
 * boolean (True) query flag. Supply the configured key and both nonempty IDs.
 * The response getters expose the entire address object, including its notes
 * array when supplied. A non-null errors field returns ERR_API with the reply
 * available for inspection. */
int get_route_address_notes_v4(const char *route_id, const char *destination_id, enum RouteAddressNotesFlag flag);

/** Read the V5 custom note type catalog. The JSON response contains the list of definitions. */
int list_custom_note_types_v5(void);

/** Create a V5 custom note type. Pass NULL to omit either field. A supplied values
 * array must contain strings and remains caller-owned. An empty array sends "values":[].
 * Read the service reply through getJSONResponse() or getRawResponse(). */
int create_custom_note_type_v5(const char *type, const json_object *values);

/** Read the V4 custom note type definitions as a JSON array. */
int list_custom_note_types_v4(void);

/** Create a V4 custom note type. NULL independently omits type or values.
 * A supplied array of strings remains caller-owned. Inspect the result and
 * affected fields of the service's JSON response for the outcome. */
int create_custom_note_type_v4(const char *type, const json_object *values);

/** Delete a V4 custom note type by positive ID. The JSON response exposes
 * the result and affected count. */
int delete_custom_note_type_v4(int64_t id);

enum RouteNoteAuth { ROUTE_NOTE_BEARER, ROUTE_NOTE_QUERY_KEY };

/** Create a V5 route note using the selected authentication method. The JSON
 * object must contain nonblank route_id and strNoteContents strings. Additional
 * fields are sent as supplied. Read the note from the SDK response getters. */
int create_route_note_v5(enum RouteNoteAuth auth, const char *json_body);

/** Read, update or delete a note by its nonblank ID using bearer authentication.
 * Updates accept caller-supplied JSON. Deletions return an object whose status
 * field gives the service outcome. */
int get_route_note_v5(const char *note_id);
int update_route_note_v5(const char *note_id, const char *json_body);
int delete_route_note_v5(const char *note_id);

/** Read a page of notes for a route or destination using bearer authentication.
 * Zero omits page or per_page independently. Positive values are sent as given. */
int list_route_notes_v5(const char *route_id, int page, int per_page);
int list_destination_notes_v5(const char *destination_id, int page, int per_page);

/** Read or create custom types on the V5 route notes resource. To create one,
 * supply note_custom_type and a nonempty array of strings in note_custom_type_values.
 * The optional numeric note_custom_field_type ranges from 1 through 4. */
int list_route_note_custom_types_v5(void);
int create_route_note_custom_type_v5(const char *json_body);

/** Submit a JSON object with a nonempty notes array. Each note requires the
 * same route_id and strNoteContents fields as a single creation. Inspect the
 * service's status and async fields in the returned JSON object. */
int bulk_create_route_notes_v5(const char *json_body);

enum AddressBarcodeAuthentication { BARCODE_QUERY_KEY, BARCODE_BEARER };

struct AddressBarcodeQuery {
    const char *route_id;
    const int64_t *route_destination_id;
    const uint32_t *limit;
    const char *cursor;
};

/** Read V5 barcode scans. NULL fields are omitted. The query-key variant also
 * omits an empty cursor. Read data and next_page_cursor via getJSONResponse(). */
int get_address_barcodes_v5(enum AddressBarcodeAuthentication auth, const struct AddressBarcodeQuery *query);

/** Save scan records using a JSON object containing route_id, route_destination_id
 * and barcodes. A successful empty acknowledgement has an empty raw response. */
int save_address_barcodes_v5(enum AddressBarcodeAuthentication auth, const char *json_body);

/** \brief Set GPS point.
* \param props api call parameters
* \return \c 0 if the response was successfully received, \c error code if an error occurred.
*/
int set_gps(json_object* props);

/** \brief Create new optimization
* \param optimization data
* \return \c 0 if the response was successfully received, \c error code if an error occurred.
*/
int add_optimization(const char* body);

/** Create an optimization from an addresses array and parameters object.
 * The caller retains ownership of both JSON values.
 */
int run_optimization(const json_object* addresses, const json_object* parameters);

/** \brief Reoptimize the problem.
* \param opt_id optimization problem ID
* \return \c 0 if the response was successfully received, \c error code if an error occurred.
*/
int reoptimize(const char *opt_id);

/** \brief Returns optimization problem.
* \param optimization problem id
* \return \c 0 if the response was successfully received, \c error code if an error occurred.
*/
int get_optimization(const char* optimization_problem_id);

/** Fetches an optimization with wait_for_final_state=1.
 * The complete result is available through getJSONResponse(). To obtain the
 * first route ID, read routes[0].route_id after checking that routes is a
 * nonempty array. The response can contain no routes. Response pointers remain
 * borrowed from the SDK. Existing get_optimization() does not wait.
 * Returns ERR_PARAM for a NULL or empty ID; otherwise returns the request status.
 */
int get_optimization_final_state(const char *id);

/** Fetches a hybrid optimization for target_date_string (yyyy-MM-dd).
 * timezone_offset_minutes is the signed local timezone offset in minutes;
 * zero is sent explicitly. The complete result is available through the
 * response getters. A NULL or empty date returns ERR_PARAM.
 */
int get_hybrid_optimization(const char *target_date_string, int timezone_offset_minutes);

/** Adds depots to a hybrid optimization. The caller retains ownership of
 * new_depots, a nonempty array of address objects. Pass 1 to remove existing
 * depots or 0 to keep them. A missing or empty ID, invalid array or invalid
 * flag returns ERR_PARAM. After a successful HTTP and JSON response, read its
 * boolean status member through getJSONResponse() to check the update.
 */
int change_hybrid_optimization_depot(const char *optimization_problem_id, const json_object *new_depots,
                                     int delete_old_depots);

/** Adds order addresses to an optimization.
 * body is the caller-owned JSON request containing addresses and parameters;
 * it is sent unchanged with Content-Type application/json. redirect must be
 * 0 or 1. NULL or empty id/body, or an invalid redirect, returns ERR_PARAM.
 * The optimization response is available through the response getters.
 */
int add_order_to_optimization(const char *id, const char *body, int redirect);

/** Predicts optimization time from a caller-owned JSON request body, normally
 * containing addresses and parameters. Sends the body unchanged as JSON to
 * predict-optimization-time.php. Read the time-prediction array from the
 * response getters. A NULL or empty body returns ERR_PARAM.
 */
int predict_optimization_time(const char *body);

/** Alias of predict_optimization_time(), using the same endpoint and result. */
int get_optimization_prediction(const char *body);

/** Updates a destination in an optimization.
 * id and destination_id identify the optimization and destination in the URL
 * query. The caller-owned JSON body supplies the address fields to update and
 * is sent unchanged with Content-Type application/json. The full optimization
 * response remains available through the response getters. Any NULL or empty
 * required string returns ERR_PARAM.
 */
int update_optimization_destination(const char *id, const char *destination_id, const char *body);

/** Lists V5 profiles. The full JSON reply contains an items array. */
int list_optimization_profiles_v5(void);

/** Creates a profile from caller-owned JSON such as {"profile_name":"Morning"}. */
int create_optimization_profile_v5(const char *json_body);

/** Fetches one profile by ID. The profile is in the data member of the full reply. */
int get_optimization_profile_v5(const char *profile_id);

/** Updates one profile using the caller's JSON object as the request body. */
int update_optimization_profile_v5(const char *profile_id, const char *json_body);

/** Deletes one profile by ID. The full reply includes the service status. */
int delete_optimization_profile_v5(const char *profile_id);

/** Saves profile entities from caller-owned JSON containing an items array. */
int save_optimization_profile_entities_v5(const char *json_body);

/** Deletes profile entities from caller-owned JSON containing items with IDs. */
int delete_optimization_profile_entities_v5(const char *json_body);

/** Assigns a profile to an orders group using their nonempty string IDs. */
int assign_optimization_profile_to_order_group_v5(const char *group_id, const char *profile_id);

/** \brief Returns optimization problem.
* \param states list of addresses for the optimization problem
* \param offset
* \param limit
* \return \c 0 if the response was successfully received, \c error code if an error occurred.
*/
int get_optimizations(const char* states, int offset, int limit);

/** \brief Deletes the specified optimization problems.
* \param fields JSON request body containing the optimization_problem_ids array.
* \return \c 0 if the response was successfully received, \c error code if an error occurred.
*/
int remove_optimization(const char* fields);

/** \brief Removes address from optimization problem.
* \param address - id of the address
* \param opt_id - id of the problem
* \return \c 0 if the response was successfully received, \c error code if an error occurred.
*/
int remove_address_from_optimization(const char* address, const char* opt_id);

/** \brief Adds address to optimization problem.
 * * \param opt_id - id of the problem
* \param body - address data in JSON format
* \param reoptimize
* \return \c 0 if the response was successfully received, \c error code if an error occurred.
*/
int add_address_to_optimization(const char* opt_id, const char* body, int reoptimize);

/** \brief Get all activities
* \return \c 0 if the response was successfully received, \c error code if an error occurred.
*/
int get_all_activities(const struct Limit*);

/** \brief Get all activities
 * \param route id
 * \param team
* \return \c 0 if the response was successfully received, \c error code if an error occurred.
*/
int get_team_activities(const char* route_id, const char* team);

/** \brief Log custom activity
 * \param route id
 * \param activity type
 * \param message for log
* \return \c 0 if the response was successfully received, \c error code if an error occurred.
*/
int log_custom_activity(const char *route_id, const char *activity_type,
                        const char *activity_message);

/** \brief Get activity type
 * \param activity type
* \return \c 0 if the response was successfully received, \c error code if an error occurred.
*/
int get_activity_by_type(const char* type);

/** Read one V5 account activity page with nonnegative offset and limit. The getters retain
 * the JSON results, total and additional fields. A non-null errors member returns ERR_API. */
int get_account_activities_v5(int64_t offset, int64_t limit);

/** Read a page of the V4 activity feed. Both limit and offset must be
 * nonnegative. Access the result using getJSONResponse() or getRawResponse().
 */
int get_activity_feed(int limit, int offset);

/** Read a page of the V4 activity feed filtered by a nonempty activity type. */
int get_activity_feed_by_type(const char *type, int limit, int offset);

/** Read a page of activities for a nonempty route ID and activity type. */
int get_activity_feed_by_route(const char *route_id, const char *type, int limit, int offset);

/** Read the OA activity feed for the given Unix timestamps in seconds.
 * Requires 0 <= from_ts <= trim_ts.
 */
int get_oa_activity_feed(int64_t from_ts, int64_t trim_ts);

/** Read an OA activity event by ID. A missing, empty, "." or ".." ID
 * returns ERR_PARAM. The ID is encoded as a single path segment.
 */
int get_oa_activity_feed_event(const char *event_id);

/** Set one OA event's visibility with a single request. Pass 1 to hide the
 * event or 0 to unhide it. The raw response can be empty or opaque text.
 * A JSON acknowledgment is also available through getJSONResponse(). */
int set_oa_activity_feed_event_hidden(const char *event_id, int hidden);

/** Read one OA feed response with hidden=false (0) or hidden=true (1).
 * Pass NULL to omit either Unix timestamp in seconds. A JSON object exposes
 * the feed and its metadata. An empty or JSON null reply has no result. */
int get_oa_activity_feed_by_visibility(int hidden, const int64_t *from_ts, const int64_t *trim_ts);

/** \brief Get all users
* \return \c 0 if the response was successfully received, \c error code if an error occurred.
*/
int get_all_users(void);

/** Read V4 account users. The response object contains results and total. */
int list_users_v4(void);

/** Read the configured account's driver directory. The response getters
 * expose a JSON array with driver_id, driver_alias and driver_email fields. */
int list_drivers(void);

/** Read one V4 user by positive member ID. The response getters expose the member object. */
int get_user_v4(int64_t member_id);

/** Create a V4 account user from caller-supplied JSON. The response is the new member object. */
int create_user_v4(const char *json_body);

/** Update a V4 account user. Include member_id in the JSON body. The response is the updated member. */
int update_user_v4(const char *json_body);

/** Remove a V4 account user by positive member ID. The response object contains status. */
int remove_user_v4(int64_t member_id);

/** Initialize this output to {0} before first use. The SDK replaces its contents on reuse.
 * Headers and body retain all received bytes, including partial and non-200 replies.
 * Release both buffers with free_account_http_response() after the final call. */
struct AccountHttpResponse {
    long status;
    char *headers;
    size_t headers_size;
    char *body;
    size_t body_size;
};
void free_account_http_response(struct AccountHttpResponse *response);
/** Stream a local file as upload_file with its basename. NULL tags omit the multipart field.
 * Empty tags send an empty field. HTTP 200 returns the original acknowledgment bytes. */
int upload_team_file_v5(const char *path, const char *tags, struct AccountHttpResponse *response);
/** Send the three supplied strings as multipart fields, including empty values. An HTTP 200
 * returns the original response bytes. */
int update_account_geofence_settings(const char *type, const char *size, const char *time_on_site,
                                     struct AccountHttpResponse *response);

/** Read the V5 account profile using the configured API key as a bearer token.
 * The returned object can include root_member_id and preferred_units.
 */
int get_account_profile(void);

/** Read the configured member's capabilities as a JSON object using the SDK response getters. */
int get_member_capabilities(void);

/** Read the V5 auth-history configuration using the configured API key.
 * The JSON object contains api_capabilities and api_preferences. */
int get_auth_history_config_v5(void);

/** Read the configured member's V5 settings. The response getters expose
 * the complete JSON reply, including the result and data fields. */
int get_member_configuration_settings_v5(void);

enum DriverReviewAuth { DRIVER_REVIEW_QUERY_KEY, DRIVER_REVIEW_BEARER };

/** Optional V5 driver review filters. NULL strings, zero counts and zero page
 * or per_page omit those filters. comments can be "absence" or "presence".
 * Ratings and member IDs are sent as repeated query fields in array order. */
struct DriverReviewQuery {
    const char *comments;
    const char *start;
    const char *end;
    const char *text;
    const char *tracking_number;
    const int *ratings;
    size_t rating_count;
    const int64_t *member_ids;
    size_t member_id_count;
    int page;
    int per_page;
};

/** List driver reviews with the configured key in the query or bearer header.
 * Pass NULL for the unfiltered list. The result contains data and pagination. */
int list_driver_reviews_v5(enum DriverReviewAuth auth, const struct DriverReviewQuery *query);

/** Read one driver review by its nonempty rating ID. */
int get_driver_review_v5(enum DriverReviewAuth auth, const char *rating_id);

/** Create a driver review with caller-supplied JSON, sent as provided. */
int create_driver_review_v5(enum DriverReviewAuth auth, const char *json_body);

/** Update a driver review with REQ_PUT or REQ_PATCH and the caller's JSON.
 * The rating ID is encoded as a single path segment. */
int update_driver_review_v5(enum DriverReviewAuth auth, const char *rating_id,
                            enum ReqType method, const char *json_body);

/** Read review settings by tracking number or for the configured member.
 * Both requests use the configured API key in the query. */
int get_driver_review_settings_v5(const char *tracking_number);
int get_member_driver_review_settings_v5(void);

/** POST JSON driver-review settings with the configured query key. The object
 * may contain question and logo_background_color strings. A 2xx reply with
 * status false returns ERR_API and keeps the full parsed acknowledgment,
 * including code, exit_code and messages. HTTP failures return ERR_CURL_RESP
 * with the raw response. http_status is optional and zero before a response.
 */
int upload_driver_review_settings_v5(const char *json_body, long *http_status);

/** Read the V5 team user collection, available through the response getters. */
int list_team_users(void);

/** Read one V5 team user. The member ID must be positive. */
int get_team_user(int64_t member_id);

/** Create a V5 team user using the caller's nonempty JSON object text. */
int create_team_user(const char *json_body);

/** Update a V5 team user using a positive member ID and nonempty JSON object text. */
int update_team_user(int64_t member_id, const char *json_body);

/** Set a driver's custom_data.driver_skills through a V5 team update. Pass a positive
 * member ID and at least one skill. Names are joined with commas in the supplied order;
 * NULL and empty entries contribute empty fields. The response contains the updated member.
 */
int add_driver_skills(int64_t member_id, const char *const *skills, size_t count);

/** Remove one V5 team user by positive member ID. */
int remove_team_user(int64_t member_id);

/** Create team users from JSON object text containing the users array. Pass NULL
 * for the service's default conflict handling, or "fail", "overwrite", or "skip".
 */
int bulk_create_team_users(const char *json_body, const char *conflicts);

/** \brief Authenticate users
 * \param member data
* \return \c 0 if the response was successfully received, \c error code if an error occurred.
*/
int authenticate_user(const struct Member*);

enum AccountRegistrationEncoding {
    REGISTRATION_MULTIPART,
    REGISTRATION_URLENCODED
};

/** Register an account with a plan and a caller-owned object of string form fields.
 * Supply wire names such as strFirstName, strLastName, strEmail, strIndustry,
 * device_type, format, strPassword_1 and strPassword_2. Pass accept_terms as
 * 0 or 1. The SDK supplies chkTerms from that choice.
 * The multipart request sends only plan in the query. The URL-encoded variant
 * accepts an optional member_type and includes the configured API key when present.
 * Read the registration result with getRawResponse() and, for JSON, getJSONResponse().
 */
int register_account(enum AccountRegistrationEncoding encoding, const char *plan,
                     const int *member_type, int accept_terms, const json_object *fields);

enum WebinarRegistrationEncoding {
    WEBINAR_REGISTRATION_FORM,
    WEBINAR_REGISTRATION_JSON
};

/** Webinar registration fields are borrowed strings. All pointers must be
 * present. The date is sent with the service's wire name webiinar_date. */
struct WebinarRegistration {
    const char *email_address;
    const char *first_name;
    const char *last_name;
    const char *phone_number;
    const char *company_name;
    const char *member_id;
    const char *webinar_date;
};

/** Register via the API-host URL-encoded form or the www-host JSON request.
 * Both send the configured API key in the query. The JSON request expects HTTP
 * 200 and a JSON reply. The form accepts HTTP 200 through 399 and also preserves text. */
int register_for_webinar(enum WebinarRegistrationEncoding encoding, const struct WebinarRegistration *registration);

/** \brief Modify user
 * \param member data
 * \param type of http request
* \return \c 0 if the response was successfully received, \c error code if an error occurred.
*/
int modify_user(const char* data, enum ReqType);

/** \brief Validate session
 * \param session id
 * \param member id
 * \param format
* \return \c 0 if the response was successfully received, \c error code if an error occurred.
*/
int validate_session(const char *session_id, const char *member_id, const char *format);

enum SessionValidationProfile {
    SESSION_VALIDATION_MEMBER_RESPONSE,
    SESSION_VALIDATION_AUTHENTICATED_MEMBER
};

/** Validate a nonempty session ID for a positive member ID using the configured API key.
 * MEMBER_RESPONSE exposes the flat member reply, including its optional status and
 * member_id fields. A JSON null or status false is a successful retrieval in this
 * profile. Inspect the fields to determine the service result.
 * AUTHENTICATED_MEMBER expects a boolean authenticated field and a numeric member_id.
 * A false flag returns ERR_API. The raw and parsed response getters expose the full
 * valid reply, including the member ID returned by the service. */
int validate_session_json(enum SessionValidationProfile profile, const char *session_id, int64_t member_id);

/** Request expiry of one explicit legacy member session. Supply a nonblank
 * session GUID, a positive user ID and a response length pointer. On HTTP 200,
 * read exactly *response_size bytes from getRawResponse() before the next
 * SDK request or cleanUp(). The acknowledgment can be empty or binary.
 * The return value reports request success. The caller interprets the reply. */
int expire_member_session(const char *session_guid, int64_t user_id, size_t *response_size);

/** \brief Get subusers
* \return \c 0 if the response was successfully received, \c error code if an error occurred.
*/
int get_subusers(void);

/** \brief Asset Tracking
 * \param id of asset
* \return \c 0 if the response was successfully received, \c error code if an error occurred.
*/
int asset_tracking(const char* id);

/** Find the route associated with a nonempty asset query.
 * Read the result with the SDK's response getters.
 */
int find_asset_route(const char *query);

/** List user locations. Read the result with the SDK's response getters. */
int get_user_locations(void);

/** Read account locations once and select positions with an exact route ID.
 * On success, *matches owns an array of member records with matching tracking
 * arrays. Array order is retained; keyed member records use lexical key order.
 * Release the independent result with json_object_put(). A JSON null or no
 * matches produces an empty array. On error *matches is NULL. The ordinary
 * response getters expose the unfiltered service reply. */
int get_user_locations_for_route(const char *route_id, json_object **matches);

/** Submit device_id, device_type and format to the mobile device license service.
 * The service may create a device record. All three arguments must be nonempty.
 * A successful request exposes the service reply through getRawResponse() and,
 * for valid JSON, getJSONResponse(). Use the reply to determine license status.
 */
int verify_device_license(const char *device_id, const char *device_type, const char *format);

/** Submit an application purchase for a user license. The caller owns the JSON
 * object, which must contain member_id, session_guid, device_id, device_type,
 * subscription_name, token, payload and format. Read the service's purchase
 * outcome from getJSONResponse() or getRawResponse() for a text reply. */
int purchase_user_license(json_object *purchase);

/** Search user locations by a nonempty query, such as a name or member ID. */
int search_user_locations(const char *query);

/** \brief Get device location
 * \param route id
 * \param start date
 * \param end date
 * \param period
 * \param last position\
 * \param format
* \return \c 0 if the response was successfully received, \c error code if an error occurred.
*/
int get_device_location(const char *route_id, int start_date, int end_date,
                        const char *period, int last_position, const char *format);

/** \brief Batch geocoding
 * \param addresses
 * \param format
* \return \c 0 if the response was successfully received, \c error code if an error occurred.
*/
int batch_geocoding(const char *addresses, const char *format);

/** \brief Reverse geocoding
 * \param addresses
 * \param format
* \return \c 0 if the response was successfully received, \c error code if an error occurred.
*/
int reverse_geocoding(const char *addresses, const char *format);

/** Geocode one nonempty address in JSON format. Pass NULL to omit detailed,
 * 0 for a simple coordinates object, or 1 for an array of detailed matches.
 */
int geocode_address(const char *address, const int *detailed);

/** Calculate distance between two nonempty addresses. On an HTTP response,
 * read exactly *response_size bytes from getRawResponse(). The service can
 * return a number or explanatory text. Any HTTP 2xx succeeds; an HTTP error
 * returns ERR_CURL_RESP and retains its body. response_size is required. */
int calculate_address_distance(const char *start, const char *end, size_t *response_size);

/** Return autocomplete suggestions for a nonempty address query. Use 0 or 1
 * for each flag to include address-book contacts and orders respectively.
 */
int autocomplete_address(const char *address, int include_address_book, int include_orders);

/** \brief Get street address
 * \param seqno
* \return \c 0 if the response was successfully received, \c error code if an error occurred.
*/
int get_street_address(int seqno);

/** \brief Get all streets
 * \param limit
* \return \c 0 if the response was successfully received, \c error code if an error occurred.
*/
int get_all_streets(const struct Limit* pLimit);

/** Search Rapid street addresses by ZIP code. Pass NULL for house_number to
 * search the entire ZIP code and NULL for page to omit the offset and limit.
 * ZIP codes and house numbers are strings so leading zeroes are preserved.
 */
int search_rapid_street_addresses(const char *zip_code, const char *house_number,
                                  const struct Limit *page);

/** \brief Add a V4 avoidance zone.
 * \param id Territory ID, or NULL to let the service assign the ID.
 * \param body Caller-owned zone object with territory_name and territory.
* \return \c 0 if the response was successfully received, \c error code if an error occurred.
*/
int add_avoidance_zone(const char* id, json_object* body);

/** \brief Get avoidance zone
 * \param id
* \return \c 0 if the response was successfully received, \c error code if an error occurred.
*/
int get_avoidance_zone(const char* id);

/** \brief Get avoidance zones
* \return \c 0 if the response was successfully received, \c error code if an error occurred.
*/
int get_avoidance_zones(void);

/** Read the V5 avoidance zones using the configured API key. The response
 * getters expose a JSON object with a results array. */
int list_avoidance_zones_v5(void);

/** \brief Update avoidance zone
 * \param id
 * \param body
* \return \c 0 if the response was successfully received, \c error code if an error occurred.
*/
int update_avoidance_zone(const char* id, json_object* body);

/** \brief Remove avoidance zone

 * \param id
* \return \c 0 if the response was successfully received, \c error code if an error occurred.
*/
int remove_avoidance_zone(const char* id);

/** \brief Add order
 * \param JSON data
* \return \c 0 if the response was successfully received, \c error code if an error occurred.
*/
int add_order(json_object*);

/** Add orders to an existing route. Pass the route ID and a borrowed JSON body
 * with an addresses array containing the order IDs. The redirect argument is
 * sent in the query. Read the returned route with getJSONResponse(). */
int add_order_to_route(const char *id, json_object *data, int redirect);

/** \brief Get order
 * \param id
* \return \c 0 if the response was successfully received, \c error code if an error occurred.
*/
int get_order(const char*);

/** \brief Get all orders
 * \param id
* \return \c 0 if the response was successfully received, \c error code if an error occurred.
*/
int get_all_orders(void);

/** \brief Remove order
 * \param JSON data
 * \param redirect
* \return \c 0 if the response was successfully received, \c error code if an error occurred.
*/
int remove_order(json_object* data, int redirect);

/** \brief Get all orders
 * \param JSON data
 * \param redirect
* \return \c 0 if the response was successfully received, \c error code if an error occurred.
*/
int update_order(json_object* data, int redirect);

/** \brief Get all orders by date range
 * \param date
 * \param int redirect
* \return \c 0 if the response was successfully received, \c error code if an error occurred.
*/
int get_orders_by_date(const char* date, int redirect);

/** \brief Get orders by scheduled date
 * \param date
 * \param redirect
* \return \c 0 if the response was successfully received, \c error code if an error occurred.
*/
int get_orders_by_scheduled(const char* date, int redirect);

/** \brief Get orders by custom field
 * \param field
 * \param limit
* \return \c 0 if the response was successfully received, \c error code if an error occurred.
*/
int get_custom_orders(const char *fields, const struct Limit* pLimit);

/** \brief Get orders by query
 * \param query
 * \param limit
* \return \c 0 if the response was successfully received, \c error code if an error occurred.
*/
int get_orders_query(const char *query, const struct Limit* pLimit);

/** POST a complete JSON order filter such as {"filter":{"display":"unrouted"}}.
 * Pass NULL to omit either pagination field. A supplied limit of zero requests all records.
 * The SDK borrows the input during the call. Use its response getters to read the result.
 */
int filter_orders(const char *json_filter, const uint32_t *limit, const uint32_t *offset);

/** Read order changes since the supplied Unix timestamp in seconds. NULL omits last_known_ts. */
int get_orders_updates(const int64_t *last_known_ts);

/** List previously archived V5 orders. An optional JSON query supplies filters and pagination. */
int list_archived_orders_v5(const char *json_query);

/** Search V5 orders using the supplied JSON criteria. */
int search_orders_v5(const char *json_query);

/** Batch-create V5 orders from a JSON object with a data array. NULL omits the organization key. */
int batch_create_orders_v5(const char *json_body, const char *organization_api_key);

/** Delete the V5 orders named by the order_ids array in the JSON body. */
int batch_delete_orders_v5(const char *json_body);

/** Update the V5 orders named by order_ids with the data object in the JSON body. */
int batch_update_orders_v5(const char *json_body);

/** Update V5 orders by search or filters using a JSON body. NULL omits the organization key. */
int batch_update_orders_by_filter_v5(const char *json_body, const char *organization_api_key);

/** Retrieve grouped V5 orders using a JSON filters object with a scheduled date range and statuses. */
int get_grouped_orders_v5(const char *json_filters);

/** Read V5 order history. Pass NULL to omit either the positive order ID or the tracking number. */
int get_order_history_v5(const int64_t *order_id, const char *tracking_number);

/* Bearer-authenticated reads retain the full page, including next_page_cursor.
 * Pass NULL for an unfiltered archive query or either optional history filter. */
int list_archived_orders_bearer_v5(const char *json_query);
int get_order_history_bearer_v5(const int64_t *order_id, const char *tracking_number);
/* Removes one Orders Platform custom field definition by UUID and retains its response object. */
int remove_orders_platform_custom_field_bearer_v5(const char *field_uuid);
/* Takes {"filters":{"scheduled_for_range":[...],"statuses":[...]}}. getJSONResponse() returns
 * data.items (an empty array if absent), or a non-object top-level JSON value. getRawResponse()
 * retains the original successful HTTP reply, including non-JSON bytes. raw_size optionally
 * receives the byte count of that reply. */
int get_grouped_order_items_bearer_v5(const char *json_filters, size_t *raw_size);

/** List V4 order custom user field definitions. */
int list_order_custom_user_fields(void);

/** Create a V4 order custom user field from a JSON definition. */
int create_order_custom_user_field(const char *json_body);

/** Update a V4 order custom user field. Include order_custom_field_id in the JSON definition. */
int update_order_custom_user_field(const char *json_body);

/** Remove a V4 order custom user field by its positive numeric ID. */
int remove_order_custom_user_field(int64_t field_id);

/** List V5 orders-platform custom field definitions. */
int list_orders_platform_custom_fields(void);

/** Create one V5 orders-platform custom field definition. Supply the field
 * name, type, label and any type-specific information in the JSON object. */
int create_orders_platform_custom_field(const char *json_body);

/** Update a V5 orders-platform definition by field UUID. The JSON object
 * can include order_custom_field_label, order_custom_field_type and
 * order_custom_field_type_info. */
int update_orders_platform_custom_field(const char *field_uuid, const char *json_body);

/** Delete a V5 orders-platform custom field definition by field UUID. */
int remove_orders_platform_custom_field(const char *field_uuid);

/** Read the V5 order-custom-user-fields catalog. */
int list_order_custom_fields_catalog(void);

/** \brief Get configuration
 * \param key
* \return \c 0 if the response was successfully received, \c error code if an error occurred.
*/
int get_config(const char *key);

/** \brief Modify configuration
 * \param value
 * \param method
 * \return \c 0 if the response was successfully received, \c error code if an error occurred.
*/
int modify_config(const char* value, enum ReqType method);

/** \brief Delete one configuration setting.
 * \param key required nonempty configuration key, sent in the JSON request body
 * \return \c 0 on success, ERR_PARAM for a missing key, or another SDK error.
 */
int remove_config(const char *key);

/** \brief Get vehicles
 * \param limit
* \return \c 0 if the response was successfully received, \c error code if an error occurred.
*/
int get_vehicles(const struct Limit* pLimit);

/** Create a vehicle in the legacy /modules/api/vehicles collection using a JSON object.
 * The vehicle returned by each legacy operation is available via the response getters.
 */
int create_legacy_vehicle(const char *json_body);

/** Create a vehicle through the V4 vehicle.php service using the caller's
 * JSON object. Its response includes status, vehicle_guid and new.
 */
int create_vehicle_v4(const char *json_body);

/** Read one legacy vehicle. The ID is encoded as a single path segment. */
int get_legacy_vehicle(const char *vehicle_id);

/** PUT the caller's JSON vehicle fields to the legacy item URL. The path
 * argument identifies the vehicle. The caller's JSON bytes are preserved.
 */
int update_legacy_vehicle(const char *vehicle_id, const char *json_body);

/** Delete one legacy vehicle by ID. The service returns a vehicle object. */
int delete_legacy_vehicle(const char *vehicle_id);

/** Create a V5 vehicle from a JSON object. Read results with the SDK response getters. */
int create_vehicle_v5(const char *json_body);

/** Sync a pending telematics vehicle using caller-supplied JSON and the configured API key.
 * The response getters expose the returned vehicle.
 */
int sync_pending_vehicle_v5(const char *json_body);

/** Read a V5 vehicle by its ID, encoded as a single URL path segment. */
int get_vehicle_v5(const char *vehicle_id);

/** PATCH a V5 vehicle by ID. Pass a JSON object containing the fields to update. */
int update_vehicle_v5(const char *vehicle_id, const char *json_body);

/** Delete one V5 vehicle by ID. */
int delete_vehicle_v5(const char *vehicle_id);

/** Search V5 vehicles using a JSON object with vehicle_ids, lat and lng. */
int search_vehicles_v5(const char *json_body);

/** Submit asynchronous vehicle updates. The JSON body contains a vehicles
 * array of objects with vehicle_id and the fields to update. Read the
 * acceptance reply using the response getters. An empty HTTP 202 succeeds
 * with an empty raw response and NULL JSON.
 */
int bulk_update_vehicles_v5(const char *json_body);

/** Execute a vehicle order using a JSON body with coordinates and a vehicle
 * selector. Published clients send vehicle_id or a vehicle_ids array. The
 * SDK sends the supplied bytes and exposes the returned vehicle_id and order_id.
 */
int execute_vehicle_order_v5(const char *json_body);

enum VehicleOrderAuthentication { VEHICLE_ORDER_QUERY_KEY, VEHICLE_ORDER_BEARER };

/** Execute an order by GET with a 32-hex vehicle ID and coordinates. A 200 reply
 * exposes vehicle_id and order_id through the response getters. HTTP errors
 * return ERR_CURL_RESP and preserve the service's raw response body. */
int execute_vehicle_order_at_v5(enum VehicleOrderAuthentication auth, const char *vehicle_id,
                                double latitude, double longitude);

/** Temporarily assign a V5 vehicle to a member. The JSON body identifies the
 * vehicle and includes assigned_member_id and expires_at (Unix seconds).
 */
int assign_vehicle_to_member_v5(const char *json_body);

/** Assign a vehicle to an existing V4 route. Both IDs must be nonempty.
 * The response getters expose the full returned route object, including its
 * parameters and addresses, following a successful HTTP 2xx response. */
int assign_vehicle_to_route_v4(const char *route_id, const char *vehicle_id);

/** Read the current status or the result of a V5 vehicle job by its nonempty ID.
 * The SDK encodes the ID as one path segment. Read results using the response getters.
 */
int get_vehicle_job_status(const char *job_id);
int get_vehicle_job_result(const char *job_id);

/** Read a V5 vehicle job with the configured API key as a bearer token.
 * The optional http_status receives the actual HTTP code or zero before a
 * response. HTTP 2xx accepts a complete status response object or JSON null.
 * The response getters retain the service's fields, including false status.
 * Use the HTTP code to distinguish successful transport from the job's data. */
int get_vehicle_job_status_bearer_v5(const char *job_id, long *http_status);
int get_vehicle_job_result_bearer_v5(const char *job_id, long *http_status);

/** Get the latest V5 locations for a borrowed, nonempty array of nonempty string
 * vehicle IDs. The indexed query preserves order and duplicates. The response
 * getters expose the service's object with its data array of vehicle locations.
 */
int get_vehicle_locations_v5(const json_object *vehicle_ids);

/** Get a V5 vehicle's track. The ID is one path segment. Pass NULL to omit
 * either date filter. The response object contains a data array of track points.
 */
int get_vehicle_track_v5(const char *vehicle_id, const char *start, const char *end);

/** Request GPS history for a nonempty vehicle ID in JSON format.
 * Read the service's response through getJSONResponse() or getRawResponse(). */
int get_vehicle_gps_history_v5(const char *vehicle_id);

/** Look up a V5 vehicle and its profile by nonempty license plate. */
int get_vehicle_profile_by_license_plate_v5(const char *license_plate);

/** Submit a V5 bulk vehicle action. A supplied array must contain one or more
 * nonempty string IDs. The request borrows the array and preserves its order.
 * Activate, deactivate and restore accept NULL to submit an unfiltered action.
 * Delete requires explicit IDs. An empty HTTP 202 acknowledges submission.
 * A non-2xx response returns ERR_CURL_RESP and leaves the raw reply available.
 * Completion of the action is asynchronous.
 */
int bulk_activate_vehicles_v5(const json_object *vehicle_ids);
int bulk_deactivate_vehicles_v5(const json_object *vehicle_ids);
int bulk_delete_vehicles_v5(const json_object *vehicle_ids);
int bulk_restore_vehicles_v5(const json_object *vehicle_ids);

/** Activate selected vehicles using bearer authentication, repeated vehicle_ids[] query
 * fields and an empty JSON object. Supply a nonempty array of nonempty string IDs.
 */
int activate_vehicles_query_v5(const json_object *vehicle_ids);

/** Activate selected vehicles with a vehicle_ids JSON body and the configured API key
 * in the query. Supply a nonempty array of 32-digit hexadecimal IDs. Both selected
 * activation forms accept an empty HTTP 202 reply (empty raw text and NULL JSON).
 */
int activate_vehicles_json_v5(json_object *vehicle_ids);

/** Submit selected V5 vehicle actions with bearer authentication, repeated
 * vehicle_ids[] query fields and a {} JSON body. Supply a borrowed, nonempty
 * array of nonempty string IDs. Deactivation can return a JSON vehicle array.
 * An empty HTTP 202 indicates acceptance; getJSONResponse() then returns NULL. */
int deactivate_vehicles_query_v5(const json_object *vehicle_ids);
int delete_vehicles_query_v5(const json_object *vehicle_ids);
int restore_vehicles_query_v5(const json_object *vehicle_ids);

/** Submit selected V5 vehicle actions with a vehicle_ids JSON body and query
 * API key. IDs are 32 hexadecimal digits, the nonempty array is borrowed, and
 * an empty HTTP 202 is accepted. A nonempty JSON reply is available as usual. */
int deactivate_vehicles_json_v5(json_object *vehicle_ids);
int delete_vehicles_json_v5(json_object *vehicle_ids);
int restore_vehicles_json_v5(json_object *vehicle_ids);

/** List V5 vehicles in the given state, for example "active", "pending", "deleted" or "all". */
int get_vehicles_by_state(const char *state);

struct VehicleSort {
    const char *field;
    const char *direction;  /* "asc" or "desc" */
};

struct VehiclePageQuery {
    int page;               /* Zero omits this option. Supplied values start at one. */
    int per_page;           /* Zero omits this option. Supplied values start at one. */
    const char *show;
    const char *search_query;
    const struct VehicleSort *sort;
    size_t sort_count;
};

/** Read a V5 vehicle page. Pass NULL for service defaults, or zero-initialize
 * the query and fill in the desired fields. All option storage remains caller-owned.
 */
int get_paginated_vehicles(const struct VehiclePageQuery *query);

/** Optional V5 capacity profile list settings. Zero omits page, per_page or id.
 * A non-NULL merge_pages points to 0 or 1. filters_json is the JSON filter
 * object as text, for example {"search_query":"van"}. All fields are borrowed.
 */
struct VehicleCapacityProfileQuery {
    int page;
    int per_page;
    int64_t id;
    const int *merge_pages;
    const char *filters_json;
    const struct VehicleSort *sort;
    size_t sort_count;
};

/** List capacity profiles. Pass NULL for service defaults. The response
 * object contains the data array and may include links and meta.
 */
int list_vehicle_capacity_profiles_v5(const struct VehicleCapacityProfileQuery *query);

/** PATCH the nonempty JSON body to the indicated capacity profile. The ID
 * is encoded as one path segment. The updated profile is available in data.
 */
int update_vehicle_capacity_profile_v5(const char *id, const char *json_body);

/** Create, read or delete a V5 capacity profile with the configured query key.
 * The ID is an opaque path segment. Creation takes one complete JSON object.
 * Successful replies retain the full envelope, including its data object.
 */
int create_vehicle_capacity_profile_v5(const char *json_body);
int get_vehicle_capacity_profile_v5(const char *id);
int delete_vehicle_capacity_profile_v5(const char *id);

/** The bearer variants use the configured key as a bearer token. Item IDs
 * are nonzero signed integers. Deletion sends an empty JSON object.
 */
int create_vehicle_capacity_profile_bearer_v5(const char *json_body);
int get_vehicle_capacity_profile_bearer_v5(int64_t id);
int delete_vehicle_capacity_profile_bearer_v5(int64_t id);

/** Zero-initialize before use. merge_page is 0 or 1. A NULL pointer omits the
 * corresponding filter, and a pointer to zero sends zero. All fields are borrowed.
 */
struct VehicleCapacityProfileBearerQuery {
    int merge_page;
    const uint32_t *page;
    const uint32_t *per_page;
    const int64_t *id;
};

/** GET with bearer authentication, merge_page (default 0) and any supplied
 * page, perPage and id. The full response includes data and optional pagination.
 */
int list_vehicle_capacity_profiles_bearer_v5(const struct VehicleCapacityProfileBearerQuery *query);

/** Optional telematics vendor query fields. Zero-initialize this structure
 * before assigning filters. NULL strings are omitted. vendor_ids contains
 * comma-separated vendor IDs. A non-NULL is_integrated points to 0 or 1.
 * Zero omits a pagination field; supplied page and per_page must be positive.
 */
struct VendorQuery {
    const char *vendor_id;
    const char *search;
    const char *feature;
    const char *size;
    const char *country;
    const char *vendor_ids;
    const int *is_integrated;
    int page;
    int per_page;
};

/** Read the telematics vendor directory. Pass NULL for the unfiltered list. */
int get_telematics_vendors(const struct VendorQuery *query);

/** Read the OA vendor list. The response is available through the SDK getters. */
int get_oa_vendors(void);

/** Resources in the Optimization Analytics account directory. */
enum OaDirectoryGroup {
    OA_DIRECTORY_ADMINS, OA_DIRECTORY_AFFILIATES, OA_DIRECTORY_PARTICIPANTS, OA_DIRECTORY_VENDORS
};
enum OaDirectoryView {
    OA_DIRECTORY_ALL, OA_DIRECTORY_ACTIVE, OA_DIRECTORY_PLAIN, OA_DIRECTORY_INACTIVE
};

/** Read a directory collection. Admins, affiliates, and vendors support all and
 * active views. Participants support plain and inactive views. Only the all
 * affiliates view accepts an optional limit. The full JSON envelope, including
 * the data array and any metadata, is available through the response getters. */
int list_oa_directory_users(enum OaDirectoryGroup group, enum OaDirectoryView view, const uint32_t *limit);

/** Read one directory user. Pass the account's user ID within the selected
 * group. The response getters expose the full envelope and its data object. */
int get_oa_directory_user(enum OaDirectoryGroup group, const char *user_id);

/** Register a participant using the configured query key and the supplied JSON
 * object. On success the data envelope can contain issued private keys. */
int register_oa_participant(const char *json_body);

/** Log in by email and password. The successful JSON response contains user
 * and token. Session cookies stay in memory until logout, init or cleanUp.
 * A failed login leaves an earlier session available for logout. */
int login_oa_user(const char *email, const char *password);

/** Submit the bodyless OA logout GET. Uses cookies from the last successful
 * login if available. The service acknowledges logout with a status string. */
int logout_oa_user(void);

/** Linux examples authenticate with a session token in x-auth-token. Windows
 * examples use the configured API key in the query. Select one profile. */
enum OaApiKeyAuth { OA_API_KEY_SESSION_TOKEN, OA_API_KEY_QUERY };

/** List a page of OA API keys. Supply session_token for the header profile,
 * or NULL for the configured query key. NULL pagination fields are omitted.
 * The full response includes a data array containing private key material. */
int list_oa_api_keys(enum OaApiKeyAuth auth, const char *session_token, const int64_t *offset, const int64_t *limit);

/** Create an OA API key from the supplied JSON object, which may include a
 * string user_id. The full data object contains the generated key material. */
int create_oa_api_key(enum OaApiKeyAuth auth, const char *session_token, const char *json_body);

/** List all OA member devices, or pass a member ID for a single member's
 * devices. The full JSON reply contains a data array and can include metadata. */
int list_oa_member_devices(const char *member_id);

/** Look up a device by its opaque ID. The service returns a data array. */
int get_oa_member_device(const char *device_id);

/** Read the track as an ordered array of position records, including custom_data. */
int get_oa_member_device_track(const char *device_id);

/** Read a device stop by Unix timestamp in seconds. The full response contains
 * a data object with stop information. A service error returns ERR_CURL_RESP. */
int get_oa_member_device_stop(const char *device_id, uint64_t timestamp);

/** Create an OA admin, participant, or vendor from the supplied JSON object. */
int create_oa_directory_user(enum OaDirectoryGroup group, const char *json_body);

/** Update a directory user by ID, sending the supplied JSON object verbatim.
 * Both create and update return the service's full envelope through the response getters. */
int update_oa_directory_user(enum OaDirectoryGroup group, const char *user_id, const char *json_body);

/** Request an active (1) or inactive (0) account. The response getters expose
 * the returned user object inside data; the service may omit the activity flag. */
int set_oa_directory_user_active(enum OaDirectoryGroup group, const char *user_id, int active);

enum OaDirectoryDrawResource {
    OA_DRAW_PLAIN_PARTICIPANTS,
    OA_DRAW_TELEMATICS_CONNECTIONS
};

/* The JSON getters expose the complete service envelope. Non-success HTTP replies retain
 * their raw body and, for a JSON object, the parsed validation details. */
int create_oa_participant_connection(const char *participant_id, const char *json_body);
int get_oa_participant_connection(const char *participant_id, const char *connection_id);
int update_oa_participant_connection(const char *participant_id, const char *connection_id, const char *json_body);
int delete_oa_participant_connection(const char *participant_id, const char *connection_id);
int list_oa_telematics_connections(const uint32_t *offset, const uint32_t *limit);
/* Read a table page using multipart start, length and draw fields. */
int draw_oa_user_directory(enum OaDirectoryDrawResource resource, int64_t start, int64_t length, int64_t draw);

/** Read the OA system algorithm catalog. The JSON response contains a data array. */
int get_oa_algorithms(void);

/** Retrieve one user's OA report settings. The nonblank user ID is encoded
 * as a query value. The JSON response contains a settings object. */
int get_oa_report_settings(const char *user_id);

/** Delete the report settings for a nonblank user ID. The JSON response
 * contains the service's message string. */
int delete_oa_report_settings(const char *user_id);

/** Create OA report settings from a caller-owned JSON object containing a
 * nonblank user_id string and a settings object. The body is sent verbatim,
 * including any description or additional fields. The full record is
 * available through the SDK response getters. */
int create_oa_report_settings(const char *json_body);

/** List detected OA depots for a nonempty algorithm ID and a positive member
 * ID. The JSON response contains a data array. */
int list_oa_depots(const char *algo_id, int64_t member_id);

/** List up to limit telematics vehicle records from Optimization Analytics.
 * Use a positive limit. The response getters retain the complete JSON page,
 * including metadata and the ordered data array. */
int list_oa_vehicle_info(int64_t limit);

/** Read one detected OA depot. Its ID is encoded as a single path segment
 * and must be nonempty and different from "." and "..". The JSON response
 * contains data and metadata objects. */
int get_oa_depot(const char *depot_id);

enum OaRouteDataView { OA_ROUTE_DATA_PLANNED, OA_ROUTE_DATA_ACTUAL, OA_ROUTE_DATA_COMBINED };

/** Retrieve the full OA route data object with the configured API key. Supply
 * a route ID for the planned view and an analyzed route ID for the actual or
 * combined view. The ID is encoded as a single path segment and must be
 * nonempty and different from "." and "..". */
int get_oa_route_data_proxy(enum OaRouteDataView view, const char *id);

/** List job summaries from the depot service using the configured API key.
 * The JSON response is an array of job objects, which may be empty. */
int list_depot_jobs(void);

/** Read the depot service's job summary array for an ID. Pass NULL to omit
 * page or a nonempty page string. The ID is encoded as a single path segment
 * and must be nonempty and different from "." and "..". */
int get_depot_job(const char *id, const char *page);

/** Delete a depot job by ID using the configured API key. The ID follows
 * the same rules as get_depot_job. A successful empty HTTP 204 reply leaves
 * an empty raw response and NULL JSON. */
int delete_depot_job(const char *id);

/** Read routes for a depot ID using the configured API key. The JSON object
 * contains a routes array. The ID follows the same rules as get_depot_job. */
int get_depot_routes(const char *id);

/** Read the depot service's public Swagger JSON document without a credential. */
int get_depot_docs(void);

/** Raw HTTP response from the depot applications service. Initialize to {0}.
 * Each call releases the previous contents. Body and headers contain the exact
 * bytes received, including partial replies on transfer failure. On HTTP errors
 * the status and reply remain available. Release both buffers with
 * free_depot_http_response(), including after a failed call. */
struct DepotHttpResponse {
    long status;
    char *headers;
    size_t headers_size;
    char *body;
    size_t body_size;
};
void free_depot_http_response(struct DepotHttpResponse *response);

/** Read a job view, download or channel on the apps host. These GETs send
 * only the path and do not follow redirects. A job ID is one path segment. */
int view_depot_job(const char *id, struct DepotHttpResponse *response);
int download_depot_job(const char *id, struct DepotHttpResponse *response);
int get_depot_channel(struct DepotHttpResponse *response);

/** Read one page of the depot territory collection with the configured API key.
 * Pass the service page number, including zero for an explicit page=0. */
int list_depot_territories(uint64_t page, struct DepotHttpResponse *response);

/** Create a territory through the legacy depot service. Supply nonblank vendors
 * text and optional stores text. NULL omits stores and "" sends an empty field.
 * The service validates their contents. The receipt holds the HTTP status,
 * original headers and body, including an empty success or HTTP error body. */
int create_legacy_depot_territory(const char *vendors, const char *stores, struct DepotHttpResponse *response);

/** Multipart update fields are borrowed strings. NULL omits an optional
 * field and an empty string sends an explicit empty value. */
struct DepotJobUpdate {
    const char *fuel_cost_per_gallon;
    const char *annual_inflation;
    const char *miles_per_gallon;
};
struct DepotUpdate {
    const char *name;
    const char *cost_per_driver_per_hour;
    const char *cost_per_vehicle_per_hour;
    const char *onetime_fee;
    const char *recurring_fee;
};
/** Submit a multipart PUT to the singular job or depot resource. The key
 * is a form field. Job settings may be NULL. A depot requires a name. */
int update_depot_job(const char *id, const struct DepotJobUpdate *update, struct DepotHttpResponse *response);
int update_depot(const char *id, const struct DepotUpdate *update, struct DepotHttpResponse *response);

/** Submit one depot simulation with two CSV files and optional named string
 * settings. Only each file's basename is sent. Both files are read before
 * transmission; the caller retains ownership of fields. The response holds
 * the original submission reply. */
int create_depot_simulation(const char *depots_csv, const char *locations_csv, json_object *fields,
                            struct DepotHttpResponse *response);

/** Optional sections of OA analysis reports and summaries. NULL omits a flag.
 * Point a field to 0 or 1 to explicitly exclude or include that section. */
struct OaAnalysisSections {
    const int *show_savings;
    const int *show_business_summary;
    const int *show_location_analysis_summary;
    const int *show_location_analysis;
    const int *show_detailed_routes_analysis;
};

enum OaStatistic {
    OA_STATS_GPS_TRACKS, OA_STATS_ANALYSIS_SESSIONS, OA_STATS_DEPOTS, OA_STATS_ROUTES,
    OA_STATS_ROUTE_DESTINATIONS, OA_STATS_STOPS, OA_STATS_TELEMATICS_CONNECTIONS
};

/** Read grouped counts for an OA resource between ordered, nonnegative Unix timestamps.
 * The full JSON reply is available through the standard getters. Its data
 * array contains time strings and integer counters in service order. */
int get_oa_grouped_statistics(enum OaStatistic statistic, int64_t from_ts, int64_t trim_ts);

/** Read OA analysis data as JSON. A NULL sections pointer uses the service defaults.
 * IDs must be nonempty path segments other than "." or "..". Timestamps are
 * ordered, nonnegative Unix seconds. member_id must be positive. */
int get_oa_analysis_report(const char *report_id, const struct OaAnalysisSections *sections);
int get_oa_analysis_member_summary(int64_t member_id, int64_t from_ts, int64_t trim_ts,
                                   const struct OaAnalysisSections *sections);
int get_oa_analysis_original_route_summary(const char *route_id, const struct OaAnalysisSections *sections);
int get_oa_analysis_route_summary(const char *route_id, const struct OaAnalysisSections *sections);

/** Read the OA monitoring dashboard for an offset, page length and time range.
 * start is nonnegative, length is positive, and ts_from <= ts_to. */
int get_oa_analysis_monitoring(int start, int length, int64_t ts_from, int64_t ts_to);

/** Download an OA spreadsheet using the service's xls format. On success read
 * exactly *size bytes from getRawResponse(), including any embedded zeros,
 * before the next request or cleanUp(). size is required and is zero on error. */
int download_oa_analysis_report(int64_t member_id, int64_t from_ts, int64_t trim_ts, size_t *size);
int download_oa_routes_comparison_report(const char *analyzed_route_id, size_t *size);

/** Detect vehicle stops through Optimization Analytics. Supply a complete JSON
 * object; the SDK sends the original bytes, including the ordered trace.
 * On a successful HTTP response, the getters expose the full object with its
 * stops array, which may be empty. The input remains caller-owned. */
int detect_oa_stops(const char *json_body);

/** Read the detected routes for a member, or the entries for one internal route
 * ID. The OA response is a JSON object with a data array. member_id must be
 * positive and the timestamp range must be ordered, nonnegative Unix seconds.
 * The single-route request encodes its nonempty ID as one path segment. */
int get_oa_detected_routes(int64_t member_id, int64_t timestamp_from, int64_t timestamp_to);
int get_oa_detected_route(int64_t member_id, const char *internal_route_id,
                          int64_t timestamp_from, int64_t timestamp_to);

/** List V5 connections as a JSON array, optionally filtered by a nonempty connection token.
 * Zero omits page or per_page independently. Supplied page must be positive and per_page 1 to 100.
 */
int list_telematics_connections_v5(int page, int per_page, const char *connection_token);

/** Register a V4 telematics member by positive ID with the configured API key. */
int register_telematics_member(int64_t member_id);

/** Register a vendor account on the telematics gateway using the configured
 * SDK key. member_id must be positive; is_virtual is explicitly 0 or 1.
 * The complete response carries the new gateway credential. */
int register_telematics_vendor_account(int64_t member_id, int is_virtual);

/** Create a V4 gateway connection with its API token and caller-supplied JSON body. */
int create_telematics_connection(const char *api_token, const char *json_body);

/** Update a V4 gateway connection with both tokens and caller-supplied JSON body. */
int update_telematics_connection(const char *api_token, const char *connection_token, const char *json_body);

/** Delete a V4 gateway connection identified by its API and connection tokens. */
int delete_telematics_connection(const char *api_token, const char *connection_token);

/** Read telematics connections using a nonempty connection API token. */
int get_telematics_connections(const char *api_token);

/** Read one gateway connection. Both tokens must be nonempty. */
int get_telematics_connection(const char *api_token, const char *connection_token);

/** List vendors available for gateway connection setup using a nonempty API token. */
int get_telematics_gateway_vendors(const char *api_token);

/** Read connection accounts directly from the telematics gateway as a JSON array.
 * These gateway calls take an explicit nonempty API token. The per-connection
 * operations take a second token which is encoded as a single path segment. */
int list_gateway_connections(const char *api_token);

/** Read one production gateway connection as a JSON object or null. The
 * connection token is encoded as one path segment. Successful response data
 * can contain credentials and should be accessed deliberately through the getters.
 */
int get_gateway_connection(const char *api_token, const char *connection_token);

/** Read the connection, then its vendor on the same gateway using only the
 * explicit API token. Success returns the vendor object with a matching ID
 * through the getters. A null connection returns ERR_API. Invalid or missing
 * vendor IDs and mismatched vendor replies return ERR_JSON.
 */
int get_gateway_connection_vendor(const char *api_token, const char *connection_token);

/** Read a connection's vehicle records as a JSON array. */
int list_gateway_vehicles(const char *api_token, const char *connection_token);

/** Read a connection's latest reported vehicle locations as a JSON array. */
int get_gateway_vehicle_locations(const char *api_token, const char *connection_token);

/** Request a vehicle resync and read the JSON status object via the response getters. */
int resync_gateway_vehicles(const char *api_token, const char *connection_token);

/** List gateway vehicle information as a JSON array using the explicit API token. */
int list_gateway_vehicle_info(const char *api_token);

/** Read one gateway vehicle as a JSON object. The nonempty vehicle ID is
 * encoded as a single path segment. */
int get_gateway_vehicle_info(const char *api_token, const char *vehicle_id);

/** Read one gateway vehicle's track as an array of timestamped locations. */
int get_gateway_vehicle_track(const char *api_token, const char *vehicle_id);

/** Read gateway connection errors with an explicit nonempty API token.
 * Positive limit and page select the result size and page number. Zero omits
 * either parameter independently. The JSON object contains a data array and
 * pagination fields including current_page and total. */
int list_gateway_errors(const char *api_token, int limit, int page);

/** List V5 vehicle profiles. Set with_pagination to 0 or 1 and pass positive
 * page and per_page values. The result is available through the response getters.
 */
int list_vehicle_profiles(int with_pagination, int page, int per_page);

/** Optional query for the V5 vehicle profile collection. Set page and per_page
 * to zero to omit them. A supplied with_pagination points to 0 or 1. A
 * non-NULL id supplies the 64-bit profile ID filter. All fields are borrowed.
 */
struct VehicleProfileQuery {
    int page;
    int per_page;
    const int *with_pagination;
    const int64_t *id;
};

/** List ordinary vehicle profiles. Pass NULL for service defaults. The raw
 * and parsed response getters expose the service's collection or page.
 */
int list_vehicle_profiles_v5(const struct VehicleProfileQuery *query);

/** Create a V5 vehicle profile from the caller's nonempty JSON body. */
int create_vehicle_profile(const char *json_body);

/** Read a V5 vehicle profile by ID. The ID is encoded as one URL path segment.
 * Missing, empty, "." and ".." IDs return ERR_PARAM for all profile operations.
 */
int get_vehicle_profile(const char *id);

/** Update supplied profile fields using PATCH and the caller's nonempty JSON body. */
int update_vehicle_profile(const char *id, const char *json_body);

/** Delete a V5 vehicle profile by ID. */
int delete_vehicle_profile(const char *id);

/** \brief Preview file
 * \param id
 * \param format
* \return \c 0 if the response was successfully received, \c error code if an error occurred.
*/
int preview_file(const char* id, const char* format);

/** \brief Upload a local file
 * \param file_name path to the file whose contents will be uploaded
 * \param format
* \return \c 0 if the response was successfully received, \c error code if an error occurred.
*/
int upload_file(const char* file_name, const char* format);

/** Submit address rows to the JSON geocoding endpoint. The caller supplies a
 * nonempty JSON object containing rows, whose bytes are sent unchanged.
 * Missing or empty input returns ERR_PARAM. Read the result via the response getters.
 */
int upload_addresses_for_geocoding(const char *json_body);

/** Geocode a CSV/XLS upload identified by upload_id. Pass NULL for filename
 * to use only the upload ID, or provide a local file path to send its contents
 * as the strFilename multipart part. An empty filename or missing/empty upload
 * ID returns ERR_PARAM before transport.
 */
int geocode_uploaded_file(const char *upload_id, const char *filename);

/** \brief Add territory
 * \param territory id
 * \param JSON data
* \return \c 0 if the response was successfully received, \c error code if an error occurred.
*/
int add_territory(const char* json_body);

/** \brief Get territory
 * \param territory id
* \return \c 0 if the response was successfully received, \c error code if an error occurred.
*/
int get_territory(const char* id);

/** \brief Get all territories
* \return \c 0 if the response was successfully received, \c error code if an error occurred.
*/
int get_all_territories(void);

/** \brief Remove territory
 * \param territory id
* \return \c 0 if the response was successfully received, \c error code if an error occurred.
*/
int remove_territory(const char* id);

/** Update a V4 territory by ID. Sends the caller's JSON body unchanged.
 * Both arguments must be nonempty. Returns 0 on success or an SDK error.
 */
int update_territory(const char *id, const char *json_body);

/** Create an automatic territories job. The nonempty JSON body specifies
 * addresses, mode, and params. Read job_id from the returned JSON object.
 */
int create_automatic_territories_job(const char *json_body);

/** Fetch an automatic territories job's status or result. Pass the job_id
 * returned by create_automatic_territories_job(). The ID is encoded as one
 * URL path segment. A missing, empty, "." or ".." ID returns ERR_PARAM.
 */
int get_automatic_territories_job_status(const char *job_id);
int get_automatic_territories_job_result(const char *job_id);

/** List V5 territories including address details. Returns 0 on success.
 * Read the result with getJSONResponse() or getRawResponse().
 */
int get_territories_with_addresses(void);

/** Create a V5 facility from a JSON object with its alias, address, coordinates
 * and facility types. The response accessors expose the created facility. */
int create_facility_v5(const char *json_body);

struct FacilityListQuery {
    const int *page;
    const int *per_page;
    const int *status;
    const int *facility_type_id;
    const char *search_query;
};

/** List V5 facilities with bearer authentication. NULL filters are omitted.
 * The response object contains a data array and pagination fields. */
int list_facilities_v5(const struct FacilityListQuery *query);

/** Read one V5 facility by its opaque facility ID. */
int get_facility_v5(const char *facility_id);

/** Update a V5 facility from a JSON object and read the updated facility through getJSONResponse(). */
int update_facility_v5(const char *facility_id, const char *json_body);

/** Delete a V5 facility and read the returned array of remaining facilities through getJSONResponse(). */
int delete_facility_v5(const char *facility_id);

/** List V5 facility types. The response object contains a data array. */
int list_facility_types_v5(void);

/** Read one V5 facility type by its positive numeric ID. */
int get_facility_type_v5(int type_id);

enum PodWorkflowAuth { POD_WORKFLOW_BEARER, POD_WORKFLOW_QUERY_KEY };

/** One indexed order_by pair. direction is "asc" or "desc". */
struct PodWorkflowSort {
    const char *field;
    const char *direction;
};

/** For V5 proof-of-delivery workflows, 0 omits per_page and NULL omits a
 * string filter. Sorts are sent in their supplied order. */
struct PodWorkflowListQuery {
    int per_page;
    const char *cursor;
    const char *search_query;
    const struct PodWorkflowSort *order_by;
    size_t order_by_count;
};

/** Read a collection with a data array and any pagination metadata.
 * A NULL query selects the default list. All five methods use the configured
 * API key via the specified authentication method. */
int list_pod_workflows_v5(enum PodWorkflowAuth auth, const struct PodWorkflowListQuery *query);

/** Read a workflow by its nonempty GUID, encoded as one path segment. */
int get_pod_workflow_v5(enum PodWorkflowAuth auth, const char *workflow_guid);

/** Send a caller-owned JSON object verbatim. Both operations return a
 * response containing a data object. */
int create_pod_workflow_v5(enum PodWorkflowAuth auth, const char *json_body);
int update_pod_workflow_v5(enum PodWorkflowAuth auth, const char *workflow_guid, const char *json_body);

/** Delete a workflow and retain its JSON acknowledgement when supplied.
 * An empty successful response yields an empty raw string and NULL JSON. */
int delete_pod_workflow_v5(enum PodWorkflowAuth auth, const char *workflow_guid);

/** Create a V5 address book location type from a JSON object containing name,
 * and optionally description and parent/child flags. */
int create_location_type_v5(const char *json_body);

/** List the configured account's V5 location types with bearer authentication.
 * The JSON collection contains a data array and can include meta and links. */
int list_location_types_v5(void);

/** Read one V5 location type. Its nonblank ID is encoded as one path segment. */
int get_location_type_v5(const char *id);

/** Update a V5 location type. Supply a JSON object with a nonblank string name.
 * Additional fields are sent as provided. The reply is the updated type. */
int update_location_type_v5(const char *id, const char *json_body);

/** Delete a V5 location type. Read the service's boolean status field from
 * getJSONResponse() after a successful request. */
int delete_location_type_v5(const char *id);

/** \brief Add contact to address book
 * \param JSON body
* \return \c 0 if the response was successfully received, \c error code if an error occurred.
*/
int add_address_book_contact(const char* json_body);

/** Query V5 address-book locations using bearer authentication. Each operation
 * takes a caller-owned JSON object, including any filters, paging, selection
 * or operation-specific fields, and exposes the reply via the response getters. */
int get_locations_combined_v5(const char *json_body);
int list_locations_v5(const char *json_body);
int get_locations_clustering_v5(const char *json_body);
int get_locations_heatmap_v5(const char *json_body);
int get_locations_territories_v5(const char *json_body);

/** Read the array of available location export column descriptors. */
int get_locations_export_columns_v5(const char *json_body);

/** Submit a location export. A boolean status in the JSON acknowledgment gives
 * the service's outcome. An empty successful response, or a missing or null
 * status, acknowledges submission without specifying an outcome. */
int export_locations_v5(const char *json_body);

/** Create a V4 address book contact for a member using its positive member ID
 * and an address book contact JSON object. */
int add_address_book_contact_for_member_v4(int64_t member_id, const char *json_body);

/** \brief Get contact from address book by id
 * \param id
* \return \c 0 if the response was successfully received, \c error code if an error occurred.
*/
int get_address_book_contacts(const char* id);

/** \brief Search the address book by text.
* \param text search term. Spaces may be literal, '+' or "%20". Use "%2B" for a literal plus.
* \param pLimit optional limit and offset, or NULL for the service defaults
* \return \c 0 if the response was successfully received, \c error code if an error occurred.
*/
int get_address_book_by_text(const char* text, const struct Limit* pLimit);

/** List address book contacts. Pass NULL to omit limit and offset. */
int get_all_address_book_contacts(const struct Limit *pLimit);

/** V4 address-book list filters. Set a member to NULL to omit it. address_ids
 * and fields are comma-separated lists. display accepts values such as
 * "routed" and "unrouted". Offset and limit are nonnegative; a pointer to
 * zero sends zero. All values are borrowed for the duration of the call. */
struct AddressBookLocationQuery {
    const char *address_ids;
    const int *offset;
    const int *limit;
    const char *fields;
    const char *display;
    const char *query;
    const int *start;
    const int *end;
};

/** Read one V4 list response, optionally combining address IDs, pagination,
 * fields, text and range filters. Pass NULL for the unfiltered list. */
int get_address_book_locations_v4(const struct AddressBookLocationQuery *query);

/** List V5 customers with bearer authentication. Pass a JSON object ({} for the
 * default list) containing any filters, order_by, page, per_page and fields.
 * The full reply, including the items array, is available through the response getters. */
int list_customers_v5(const char *json_body);

/** Create a V5 customer with a JSON object of customer fields, such as name,
 * external_id or contacts. Read the created resource through getJSONResponse(). */
int create_customer_v5(const char *json_body);

/** Read an individual V5 customer by its opaque customer_id. */
int get_customer_v5(const char *customer_id);

/** Update a V5 customer. Supply its ID separately from the JSON object of
 * customer fields. Read the updated resource through getJSONResponse(). */
int update_customer_v5(const char *customer_id, const char *json_body);

/** Delete a V5 customer. A successful 204 reply has an empty raw response
 * and a NULL JSON response. Any returned JSON is available through the response getters. */
int delete_customer_v5(const char *customer_id);

/** V4 address-book listing filters. Zero numbers and NULL or empty strings are omitted.
 * address_ids and fields are comma-separated. The caller retains ownership. */
struct CustomerContactQueryV4 {
    const char *address_ids;
    uint64_t limit;
    uint64_t offset;
    uint64_t start;
    const char *query;
    const char *fields;
    const char *display;
};

/** List customer contacts from the V4 address book with format=json. A NULL query
 * selects the default page. The reply contains a results array and total count. */
int list_customer_contacts_v4(const struct CustomerContactQueryV4 *query);

/** Create one V5 address book contact. Supply the contact fields as a JSON
 * object and read the created contact with the standard response accessors. */
int add_address_book_contact_v5(const char *json_body);

/** Create V5 address book contacts. Supply a JSON object with a data array
 * containing one object per contact. */
int batch_create_address_book_contacts_v5(const char *json_body);

/** Update V5 address book contacts by ID. Supply a JSON object containing
 * address_ids and the fields to set on every selected contact. */
int batch_update_address_book_contacts_v5(const char *json_body);

/** Update one V5 address book contact using its positive address ID and a JSON
 * object of contact fields. The complete contact reply is available to the caller. */
int update_address_book_contact_v5(int64_t address_id, const char *json_body);

/** Delete V5 address book contacts in parallel batches of positive int64 IDs.
 * The caller owns the JSON array. Batch size zero selects 300 IDs per request.
 * max_in_flight is 1 through 32 (zero selects 4). An empty array succeeds.
 * confirmed receives the number of input IDs in batches acknowledged with HTTP
 * 200 and boolean status true, including on partial failure. Duplicate IDs count
 * as supplied. Individual failures do not stop other batches and are never
 * retried. Returns the first failed batch's SDK error in input order, or ERR_CURL
 * if dispatch cannot continue. The previous SDK response remains available. */
int fast_remove_address_book_contacts_v5(const json_object *address_ids, size_t batch_size,
                                         size_t max_in_flight, size_t *confirmed);

/** Remove V5 contacts using a JSON object containing a filter with selected_areas.
 * The operation status is available through the standard response accessors. */
int remove_address_book_contacts_by_areas_v5(const char *json_body);

/** Request an address book export for territory_ids and filename in the supplied
 * JSON object. Read the JSON operation status with getJSONResponse(). */
int export_address_book_by_area_ids_v5(const char *json_body);

/** Request an address book export with a JSON filter containing selected_areas
 * and filename. Read the JSON operation status with getJSONResponse(). */
int export_address_book_by_areas_v5(const char *json_body);

/** Get V5 address book addresses marked as depots. */
int get_address_book_depots_v5(void);

/** Optional filters for one V5 address index request. NULL members are omitted.
 * offset and limit are nonnegative. A pointer to zero sends an explicit zero.
 * display may be "all", "routed" or "unrouted". fields is a comma-separated list.
 * query is a search phrase. The caller owns all supplied values. */
struct AddressBookIndexQuery {
    const int *offset;
    const int *limit;
    const char *display;
    const char *fields;
    const char *query;
};

/** Read a page of V5 address book contacts from /address-book/addresses/index/all.
 * Pass NULL to omit all filters. Access the reply with getRawResponse or getJSONResponse. */
int get_address_book_index_v5(const struct AddressBookIndexQuery *query);

/** Request one V5 address book page. NULL controls use the service defaults.
 * Supply fields as a comma-separated string, display as "all", "routed" or
 * "unrouted", and query as a search phrase. All supplied values are borrowed. */
struct AddressBookPageQuery {
    const uint32_t *page;
    const uint32_t *per_page;
    const char *display;
    const char *fields;
    const char *query;
};
int get_address_book_page_v5(const struct AddressBookPageQuery *query);

/** Search the full index with a JSON body containing optional fields, filter,
 * order_by, offset and limit. */
int search_address_book_index_v5(const char *json_body);

/** Search one page with a JSON body containing optional fields, filter,
 * order_by, page and per_page. */
int search_address_book_page_v5(const char *json_body);

/** Look up contacts using a JSON object with a numeric address_ids array. */
int get_address_book_contacts_by_ids_v5(const char *json_body);

/** Find one contact by positive numeric ID using the V5 GET endpoint.
 * On HTTP 200, the response getters expose the full contact object. */
int get_address_book_contact_v5(int64_t address_id);

/** Look up contacts by their numeric address_ids using bearer authentication.
 * The caller supplies a JSON object and can read the full fields/results/total response. */
int get_address_book_contacts_by_ids_bearer_v5(const char *json_body);

/** Get the V5 address book's custom field definitions. */
int get_address_custom_fields_v5(void);

/** Save temporarily geocoded addresses to the address book using their
 * optimization problem ID. Inspect the service's status in getJSONResponse(). */
int save_geocoded_addresses(const char *optimization_problem_id);

/** Read the result of an asynchronous V5 address-book job identified by job_id. */
int get_address_job_result_v5(const char *job_id);

enum AddressJobAuth {
    ADDRESS_JOB_QUERY_KEY,
    ADDRESS_JOB_BEARER
};

enum AddressBookJobOperation {
    ADDRESS_BOOK_EXPORT_IDS,      /**< POST an object with ids and filename. */
    ADDRESS_BOOK_EXPORT_AREA_IDS, /**< POST an object with territory_ids and filename. */
    ADDRESS_BOOK_EXPORT_AREAS,    /**< POST an object with a filter containing selected_areas. */
    ADDRESS_BOOK_UPDATE_AREAS     /**< PUT an object with filter and data. */
};

struct AddressBookJobResult {
    long http_status;      /**< Zero until an HTTP response is available. */
    const char *location;  /**< Optional final Location on HTTP 2xx, borrowed from the SDK. */
};

/** Submit one V5 address-book job with a nonempty caller-owned JSON body.
 * The required job output is reset on each call. Copy location before another
 * SDK request or cleanUp(). The SDK does not request this URL automatically.
 * JSON bodies are available through the standard response getters. A bodyless
 * HTTP 202 also succeeds with an empty raw reply and a NULL JSON response. */
int submit_address_book_job_v5(enum AddressBookJobOperation operation, enum AddressJobAuth auth,
                               const char *json_body, struct AddressBookJobResult *job);

/** Read a V5 address-book job's progress or its result. Pass NULL to omit
 * http_status. When supplied it receives the HTTP status, or zero before a
 * response is available. JSON replies remain available through the SDK getters.
 * A bodyless 202 or 204 is a successful response. */
int get_address_job_status_v5(enum AddressJobAuth auth, const char *job_id, long *http_status);
int get_address_job_result_with_status_v5(enum AddressJobAuth auth, const char *job_id, long *http_status);

/** Get V5 address clusters. Pass NULL to omit the display or query filter.
 * Documented display values are "all", "routed" and "unrouted". */
int get_address_clusters_v5(const char *display, const char *query);

/** Query V5 address clusters with a JSON document containing clustering and filter options. */
int query_address_clusters_v5(const char *json_body);

/** \brief Update address book contact
 * \param id contact ID for the query, or NULL if the body supplies address_id
 * \param json_body contact fields to update
 * \return \c 0 on success, or an SDK error code.
 */
int update_address_book_contact(const char* id, const char* json_body);

/** \brief Remove address book contact
 * \param id
* \return \c 0 if the response was successfully received, \c error code if an error occurred.
*/
int remove_address_book_contact(const char* id);

/** Remove V4 contacts in a single request using a nonempty JSON array of
 * nonempty string address IDs. The caller retains ownership of the array. */
int remove_address_book_contacts_v4(json_object *address_ids);

/** List address book groups. Pass NULL to omit pagination, or supply a
 * nonnegative offset and a positive limit. */
int list_address_book_groups(const struct Limit *page);

/** Read V5 group definitions, including each group's ID, name, color and filter
 * in the results array. Read the full reply with the raw or JSON getters. */
int list_address_book_groups_v5(void);

/** Return address records matching the supplied V5 group rules. The caller's
 * JSON body (rules, fields, order_by) is sent unchanged. The full reply contains
 * results, total and fields. NULL and empty bodies are rejected. */
int filter_addresses_by_group_rules_v5(const char *json_body);

/** Get an address book group by ID. */
int get_address_book_group(const char *group_id);

/** Search address book contacts with a group_id and optional fields in a JSON body. */
int search_address_book_group_contacts(const char *json_body);

/** Search the V4 address book using fields, offset, limit and filter in a JSON body.
 * NULL omits app_version and uses libcurl's default POST content type. A
 * nonempty version (for example "835") sends an explicit JSON content type.
 * Read results, total and fields from the response getters. A service errors
 * member returns ERR_API and leaves the response available for inspection. */
int search_address_book_groups_v4(const char *json_body, const char *app_version);

/** Create an address book group from a JSON document containing its properties. */
int create_address_book_group(const char *json_body);

/** Update an address book group. Include group_id in the JSON document. */
int update_address_book_group(const char *json_body);

/** Remove the specified address book group. */
int remove_address_book_group(const char *group_id);

/** \brief Deserialize JSON file to string
 * \param input - file
 * \param output - data
* \return \c 0 if the response was successfully received, \c error code if an error occurred.
*/
int deserialize(const char* file, char** data);

#endif


