cmake_minimum_required(VERSION 4.5.1)
project(CROUTE4ME VERSION 1.0 LANGUAGES C)

set(CMAKE_C_STANDARD 23)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

find_package(CURL 8.23.0 REQUIRED)
find_package(json-c CONFIG REQUIRED)

option(BUILD_TESTING "Build the C SDK tests" ${PROJECT_IS_TOP_LEVEL})
option(ROUTE4ME_BUILD_EXAMPLES "Build the API examples" OFF)
option(ROUTE4ME_BUILD_LIVE_TESTS "Build tests that call the Route4Me service" OFF)

add_subdirectory(src)
if(BUILD_TESTING)
    include(CTest)
    add_subdirectory(test)
endif()
if(ROUTE4ME_BUILD_EXAMPLES)
    add_subdirectory(examples)
endif()
