# Access Route4Me's logistics-as-a-service API using our C SDK
[![C SDK build](https://github.com/route4me/route4me-c-sdk/actions/workflows/cmake-configure.yml/badge.svg)](https://github.com/route4me/route4me-c-sdk/actions/workflows/cmake-configure.yml)

### What does Route4Me do?
In layman's terms Route4Me solves complex variations of the [traveling salesman problem](https://blog.route4me.com/traveling-salesman-problem/) and the [vehicle routing problem](https://blog.route4me.com/vehicle-routing-problems-real-life-solutions/). In more technical terms, Route4Me solves HP-hard logistics problems that span several mathematical and scientific disciplines such as industrial engineering, operations research, algorithmic graph theory, computational geometry, combinatorial optimization, fleet management, field service management, [telematics](https://telematics.route4me.com/).

### What does the Route4Me SDK permit me to do?
This SDK makes it easier for you use the Route4Me API. The API has many features, including [route optimization](https://route4me.io/),  and the primary features are related to creating orders and then [creating optimally sequenced driving routes](https://route4me.com) for many drivers.

### Who can use the Route4Me SDK (and API)?
The service is typically used by organizations who must route many drivers to many destinations. In addition to route optimization for new (future) routes, the API can also be used to analyze historical routes, and to distribute routes to field personnel.

### Who is prohibited from using the Route4Me SDK (and API)?
The Route4Me SDK and API cannot be resold or used in a product or system that competes directly with Route4Me. This means that developers cannot resell route optimization services to other businesses or developers. However, developers can integrate our route optimization SDK/API into their software applications. Developers and startups are also permitted to use our software for internal purposes (i.e. a same day delivery startup).

### How does the API/SDK Integration Work?
A Route4Me customer, integrator, or partner incorporates the Route4Me SDK or API into their code base.
Route4Me permits any paying subscriber to interact with every part of its system using it’s API.
The API is RESTful, which means that it’s web based and can be accessed by other programs and machines
The API/SDK should be used to automate the route planning process, or to generate many routes with minimal manual intervention

### Do optimized routes automatically appear inside my Route4Me account?
Every Route4Me SDK instance needs a unique API key. The API key can be retrieved inside your Route4Me.com account, inside the Settings tab called API. When a route is planned, it appears inside the corresponding Route4Me account. Because Route4Me web and mobile accounts are synchronized, the routes will appear in both environments at the same time.

### Can I test the SDK with other addresses without a valid API Key?
No. The sample API key only permits you to optimize routes with the sample address coordinates that are part of this SDK.

### Does the SDK have rate limits?
The number of requests you can make per second is limited by your current subscription plan. Typically, there are different rate limits for these core features:
Address Geocoding & Address Reverse Geocoding
Route Optimization & Management
Viewing a Route

### What is the recommended integration architecture for the Route4Me SDK?
There are two typical integration strategies that we recommend.  Using this SDK, you can make optimization requests and then the SDK polls the Route4Me API to detect state changes as the optimization progresses. Alternatively, you can provide a webhook/callback url, and the API will notify that callback URL every time there is a state change.

### I don't need route management or mobile capabilities. Can I just use the route planning and route optimization API?
There are no additional costs to use the web interface or the mobile application to view your [optimized routes](https://support.route4me.com/route-planner-routes-list/), which mean that you can use only the API without paying extra
for our web app or mobile app.

### How fast is the route Route4Me Optimization Web Service?
Most routes having less than 200 destinations are optimized in 1 second or less. Larger routes having thousands of stops are split into their 
most reasonably optimal geographical regions, and then each of those regions is independently optimized in parallel. Whether you use polling or push,
you will be able to retrieve all the routes optimized that were created from a large optimization problem set.

### Can I disable optimization when planning routes?
Yes. You can send routes with optimization disabled if you want to conveniently see them on a map, or distribute them to your drivers in the order you prefer.

### Can the API be used for aerial vehicles such as drones or self-driving cars?
Yes. The API can accept lat/lng and an unlimited amount metadata per destination (e.g. altitude, weight, pieces, cubic dimension). The metadata will be preserved as passthrough data by our API, so that the receiving service or device will have access to critical data when our API invokes a webhook callback to the device.

### Are all my optimized routes stored permanently stored in the Route4Me database?
Yes. Unless your contract specificies otherwise, all routes are permanently stored in the database and are no longer accessible to you after your subscription is terminated. Route4Me auto-prunes route data
based on your subscription plan, with more expensive plans typically permitting a longer archival period.

### Can I incorporate your API into my mobile application that requires routing, navigation, or route planning?
Route4Me's route planning and optimization technology can only be added into applications that do not directly compete with Route4Me. 
This means the application’s primary capabilities must be unrelated to route optimization, route planning, or navigation.

### Can I pay you to develop a custom algorithm?
Yes

### Can I use your API and resell it to my customers?
White-labeling and private-labeling Route4Me is possible but the deal's licensing terms vary considerably based on customer count, route count, and the level of support that Route4Me should provide to your customers.

### Does the API/SDK have TMS or EDI, or EDI translator capabilities?
Yes

### Can the API/SDK send notifications back to our system using callbacks, notifications, pushes, or webhooks?
Because Route4Me processes all routes asynchronously, Route4Me will immediately notify the endpoint you specify as a route optimization job progresses through each state of the optimization. Every stage of the route optimization process has a unique stage id.

### Does the Route4Me API and SDK work in my country?
Route4Me.com, as well as all of Route4Me’s mobile applications use the Route4Me SDK’s and API.
Since Route4Me works globally, this means that all of Route4Me’s capabilities are available using the SDK’s in almost every country that has well digitized maps.

### Will the Route4Me API/SDK work in my program on Linux/*Nix/Kubernetes/Docker, Windows, Mac?
Customers are encouraged to select their preferred operating system environment. The Route4Me API/SDK will function on any operating system that supports the preferred programming language of the customer. At this point in time, almost every supported SDK can run on any operating system.

### Does the Route4Me API/SDK require me to buy my own servers?
Route4Me has its own computing infrastructure that you can access using the API and SDKs. Customers typically have to run the SDK code on their own computers and/or servers to access this infrastructure.

### Does Route4Me have an on-premise solution?
Route4Me does not currently lease or sell servers, and does not have on-premise appliance solution. This would only be possible in exceptionally unique scenarios.

### Does the Route4Me API/SDK require me to have my own programmers?
The time required to integrate the SDK can be as little as 1 hour or may take several weeks, depending on the number of features being incorporated into the customer’s application and how much integration testing will be done by the client. A programmer’s involvement is almost always required to use Route4Me’s technology when accessing it through the API.

## Building the C SDK

The SDK builds a static `route4me` library with a C23 compiler, CMake 4.5.1 or newer, libcurl 8.23.0 or newer, and json-c 0.19 or newer. Its public header includes json-c types. SDK builds use installed dependencies and do not download packages. Supply `CMAKE_PREFIX_PATH` if their CMake packages are outside the standard search path.

When using json-c 0.19 built with `NDEBUG`, choose a package that includes the upstream fix for freeing nonempty objects and arrays. The pinned CI build applies that fix. [json-c cleanup fix](https://github.com/json-c/json-c/commit/f291fa81c6f21d925ea771a8cca597f5886309cc)

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF
cmake --build build
```

The archive is written under `build/lib` with single-configuration generators. Projects using `add_subdirectory` can link to the `route4me` target to inherit its include paths and link dependencies. To build the examples, set `-DROUTE4ME_BUILD_EXAMPLES=ON`.

### Smaller executables on Linux

With GCC and GNU ld on Linux, an application using `add_subdirectory` can ask the linker to discard unused SDK functions and data. Apply the compiler options to the SDK target and enable section garbage collection on each executable that needs it.

```cmake
add_subdirectory(path/to/route4me-c-sdk route4me-build)
target_compile_options(route4me PRIVATE -ffunction-sections -fdata-sections)

add_executable(my_app main.c)
target_link_libraries(my_app PRIVATE route4me)
target_link_options(my_app PRIVATE "LINKER:--gc-sections")
```

In a Linux Release build with shared libcurl and json-c, this reduced the single-route example from 79,088 to 23,584 bytes and grew the SDK archive from 125,234 to 180,586 bytes. Savings depend on the operations linked and the toolchain. [Consumer measurements](https://github.com/route4me/route4me-c-sdk/issues/121)

### Tests and toolchain

The test build requires pkg-config and cmocka 2.0.2 or newer. Offline tests exercise string utilities and, on Linux with a linker supporting `--wrap`, verify street URLs and serialized order bodies without contacting the API.

```sh
cmake -S . -B build-test -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
cmake --build build-test
ctest --test-dir build-test -L offline --no-tests=error --output-on-failure
```

The historical service-facing test programs can be built explicitly with `-DROUTE4ME_BUILD_LIVE_TESTS=ON`. CI compiles these programs and the examples, and executes only the offline tests.

The Linux CI job uses Fedora 45, GCC 16.2 and the pinned CMake, libcurl, json-c and cmocka releases. The source build uses the target platform's libc and does not impose that CI image's glibc version on downstream builds. [Pinned dependencies](ci/install-build-deps.sh)

### Offline request benchmark

On Linux with a linker that supports `--wrap`, the Release test build provides an opt-in `SdkRequestBenchmark` target. Build it with `cmake --build build-test --target SdkRequestBenchmark` and run `build-test/test/SdkRequestBenchmark`. The columns give the workload, warm call count, first call in nanoseconds after initialization, and mean warm wall and CPU nanoseconds per call. The fixture exercises a control, a small GET, a JSON PATCH, a multipart request and a 16 KiB response delivered in 257-byte pieces. It sets up the real libcurl request and supplies response bytes in process.

Hosted CI also links the same C11 caller built with the pinned baseline header against each archive. It checks wire fields, response ownership, error behavior, existing symbols and public struct layouts. A separate instrumented executable counts allocations made directly by the SDK and their peak live requested bytes. The comparison alternates execution order and reports timing spread. Timing is informational. [Comparison driver](ci/compare-sdk-requests.sh)

To compare binary route exports, select **Run workflow** in the C SDK build on GitHub and enable **Compare route export performance against the reference release**. The same comparison runs on pull requests from branches beginning with `perf/route-export-`. The offline caller checks ordered form fields and binary results, then measures request setup, response capture and caller read time for small CSV and fragmented binary exports. [Route export comparison](ci/compare-route-export.sh)

The **Compare bulk route ID and destination processing against the reference release** option measures CPU time by ID count and response size. Pull requests from branches beginning with `perf/route-data-` run this comparison automatically. The instrumented run counts serializer calls and array visits during the public SDK request.

## Making sequential requests

Call `init(api_key, 0)` before the first request in a series that uses the same API key, and call `cleanUp()` after the last response. Keeping the SDK initialized lets successive requests reuse its libcurl handle.

After a successful request that returns a JSON object or array, traverse the parsed result from `getJSONResponse()` with json-c. Use `getRawResponse()` when you need the original response text. `getCurrentResponse()` returns both pointers and the error fields together in a shallow copy.

Read borrowed response data before making another request or calling `cleanUp()`. To keep a JSON response longer, take a reference with `json_object_get(getJSONResponse())` and release it later with `json_object_put()`. A later session can start with a new `init()` call after the previous session has finished.

## Creating a Simple Route

## Receive status of the pending optimization problems

### Remove a V4 route destination

Set `ROUTE4ME_API_KEY` in the environment and pass the route ID and positive destination ID to the example. It reports an explicit deletion acknowledgement, a declined deletion, or an accepted request without a boolean result.

```sh
./build/examples/RemoveRouteDestination "$ROUTE_ID" "$ROUTE_DESTINATION_ID"
```

### Detect vehicle stops

With `ROUTE4ME_API_KEY` set in the environment, pass a JSON trace file to the Optimization Analytics example. The response contains a `stops` array. This example payload uses synthetic GPS samples.

```sh
./build/examples/DetectStops examples/stop-detection.json
```

### Register an OA participant and manage a login session

Run `examples/OaAccountSession register` with `ROUTE4ME_API_KEY` and
`ROUTE4ME_OA_PARTICIPANT_JSON` supplied by your credential manager in the
process environment. Registration accepts the full participant JSON object.

Run `examples/OaAccountSession login-logout` with `ROUTE4ME_OA_EMAIL` and
`ROUTE4ME_OA_PASSWORD` supplied in the environment to log in and log out
within one process. The example prints only the operation outcome. SDK
callers can access sensitive response fields through the response getters
until the next request or cleanup. [Published OA session requests](https://github.com/route4me/route4me-curl/tree/c96af7da7f3fbd11b71b84e172c10e32401d619c/Linux/Route4Me%20OA/Login%20and%20Logout)

### List or create OA API keys

Run `examples/OaApiKeys list token [OFFSET LIMIT]` to read one page, or
`examples/OaApiKeys create token USER_ID` to issue a key. Supply
`ROUTE4ME_OA_SESSION_TOKEN` from your credential manager in the process
environment. Use `key` as the authentication argument to select the
`ROUTE4ME_API_KEY` query profile. The example prints a count or outcome.
The SDK response getters expose the full result, including private key fields.
[Header authentication examples](https://github.com/route4me/route4me-curl/tree/c96af7da7f3fbd11b71b84e172c10e32401d619c/Linux/Route4Me%20OA/API%20Keys) · [Query authentication examples](https://github.com/route4me/route4me-curl/tree/c96af7da7f3fbd11b71b84e172c10e32401d619c/Windows/Route4Me%20OA/API%20Keys)

### Read OA member devices, tracks and stops

With `ROUTE4ME_API_KEY` set, run these commands from the build directory.

```sh
examples/OaMemberDevices list
examples/OaMemberDevices list MEMBER_ID
examples/OaMemberDevices device DEVICE_ID
examples/OaMemberDevices track DEVICE_ID
examples/OaMemberDevices stop DEVICE_ID UNIX_SECONDS
```

The device lists and device lookup return an envelope with a `data` array.
Track points arrive in an ordered array. A stop lookup returns a `data` object
for the supplied timestamp. The SDK response getters expose the full successful
reply. [Published request and response examples](https://github.com/route4me/route4me-curl/tree/c96af7da7f3fbd11b71b84e172c10e32401d619c/Linux/Route4Me%20OA/Devices)

### Upload a team file or update account geofence settings

Set `ROUTE4ME_API_KEY` in the environment. The upload streams a local file and sends its basename, with an optional tags field. The geofence command sends the type, size and time on site exactly as supplied. Both commands print the status and response size. C callers can inspect the original response headers and bytes using `struct AccountHttpResponse`.

```sh
./build/examples/AccountForms upload routes.xlsx "xlsx file"
./build/examples/AccountForms geofence circle 30 21
```

### Read a page of account activities

Set `ROUTE4ME_API_KEY` in the environment and run `./build/examples/ActivityFeedReads account-v5 0 40` to read the first 40 account activities from the V5 feed. Pass the next offset to read another page. The command prints the number returned. The SDK response retains the activity rows, nested member data and total.

### Read device location history

Set `ROUTE4ME_API_KEY` in the environment. The history commands read the tracking endpoint for a route with a named period or Unix timestamp bounds. The nonempty command prints `null` for an empty `data` array and the complete response for a populated one.

```sh
./build/examples/DeviceLocationHistory history "$ROUTE_ID" all_time
./build/examples/DeviceLocationHistory history "$ROUTE_ID" custom "$START" "$END"
./build/examples/DeviceLocationHistory history "$ROUTE_ID" custom "$START"
./build/examples/DeviceLocationHistory nonempty "$ROUTE_ID" custom "$START" "$END"
```

The formatted command calls `get_device_location` on the WWW host. Supply integer timestamps, `0` for history or `1` for the last position, and the response format. This method expects a JSON reply.

```sh
./build/examples/DeviceLocationHistory formatted "$ROUTE_ID" custom "$START" "$END" 1 json
```

### Manage OA participant telematics connections

Set `ROUTE4ME_API_KEY` in the environment. Create and update read a private JSON request file. For an update to a connection name, the file can contain `{"name":"Fleet connection"}`. The example prints operation results and row counts. The two draw commands read a page from the participants or connections table using the start, length and draw form fields.

```sh
./build/examples/OaTelematicsConnections create "$PARTICIPANT_ID" connection.json
./build/examples/OaTelematicsConnections update "$PARTICIPANT_ID" "$CONNECTION_ID" connection-update.json
./build/examples/OaTelematicsConnections get "$PARTICIPANT_ID" "$CONNECTION_ID"
./build/examples/OaTelematicsConnections list 0 100
./build/examples/OaTelematicsConnections draw-participants 0 30 1
./build/examples/OaTelematicsConnections draw-connections 0 30 1
./build/examples/OaTelematicsConnections delete "$PARTICIPANT_ID" "$CONNECTION_ID"
```

### Read orders and manage a custom field with bearer authentication

Set `ROUTE4ME_API_KEY` in the environment. Archive and history reads print the full page, including the next cursor. Pass a JSON file with `cursor`, `per_page`, or `filters.day_added` to select an archive page. Group reads print the returned items when available. The delete command removes one Orders Platform custom field definition by UUID.

```sh
./build/examples/OrderBearerOperations archived
./build/examples/OrderBearerOperations archived archive-query.json
./build/examples/OrderBearerOperations history "$ORDER_ID"
./build/examples/OrderBearerOperations tracking-history "$TRACKING_NUMBER"
./build/examples/OrderBearerOperations groups examples/order_group_filters.json
./build/examples/OrderBearerOperations delete-field "$FIELD_UUID"
```

### Assign a vehicle to an existing route

With `ROUTE4ME_API_KEY` set, run `examples/VehicleOperations assign-route-v4 ROUTE_ID VEHICLE_ID`.
The SDK updates `parameters.vehicle_id` and exposes the returned route object.
[Published request](https://github.com/route4me/route4me-curl/blob/c96af7da7f3fbd11b71b84e172c10e32401d619c/UseCase/AssociateGpsToRoute/assign_vehicle_to_route.bat)

### Read a vehicle job with bearer authentication

Set `ROUTE4ME_API_KEY` in the environment and pass the ID returned by the vehicle bulk operation. These commands report the HTTP status and print the original JSON response.

```sh
./build/examples/VehicleReads status-bearer "$JOB_ID"
./build/examples/VehicleReads result-bearer "$JOB_ID"
```

### Create, update and delete V4 orders

Build the examples with `ROUTE4ME_BUILD_EXAMPLES=ON` and set `ROUTE4ME_API_KEY` in your environment. Each command reads a JSON object from the named file. Create an order with its address fields, then use the printed numeric order ID for later changes. Update accepts an `order_id` plus the fields to change. Delete accepts one or more existing IDs in an `order_ids` array.

```sh
./build/examples/OrderWritesV4 create order.json
./build/examples/OrderWritesV4 update updated-order.json
./build/examples/OrderWritesV4 delete order-ids.json
```

A create file can contain `{"address_1":"10 Example Street","address_alias":"Receiving"}`. An update file can contain `{"order_id":123,"address_alias":"Receiving"}`. A deletion file for that order contains `{"order_ids":[123]}`. Use the ID from your own order.

### Legacy depot territory creation

Build the examples and set `ROUTE4ME_API_KEY`. To create a territory with the
legacy depot service, run `./build/examples/DepotFiles create-territory "$VENDORS" "$STORES" receipt.bin`.
The command sends the supplied values as multipart text and saves the original
response body. Omit the stores argument to send vendors alone. Passing `""`
sends a present, empty stores field. The service validates the field contents.

### V4 avoidance zones

With `ROUTE4ME_BUILD_EXAMPLES=ON` and `ROUTE4ME_API_KEY` set in your environment, run an operation from the repository root. Creation prints the zone object, including its assigned `territory_id`. Use that value for `ZONE_ID` when updating or deleting the zone. Edit the payload file to change the name, color or geometry.

```sh
./build/examples/AvoidanceZonesV4 create examples/avoidance-zone-circle.json
./build/examples/AvoidanceZonesV4 list
./build/examples/AvoidanceZonesV4 update "$ZONE_ID" examples/avoidance-zone-circle.json
./build/examples/AvoidanceZonesV4 delete "$ZONE_ID"
```

**See other interesting video tutorials about Different Types of Routes [here](http://support.route4me.com/route-planning-help.php?id=manual0:tutorial2)**

-------------------
