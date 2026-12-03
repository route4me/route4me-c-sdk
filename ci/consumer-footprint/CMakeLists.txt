cmake_minimum_required(VERSION 4.5.1)
project(StaticSdkConsumer LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
enable_testing()

find_package(CURL 8.23.0 REQUIRED)
add_subdirectory(../.. sdk)
target_compile_options(route4me PRIVATE -ffunction-sections -fdata-sections)

foreach(request IN ITEMS StreetRequestTest OrderReadsTest)
    add_executable(${request} "../../test/${request}.c")
    target_link_libraries(${request} PRIVATE route4me CURL::libcurl)
    target_link_options(${request} PRIVATE "LINKER:--gc-sections"
        "LINKER:--wrap=curl_easy_setopt,--wrap=curl_easy_perform")
    add_test(NAME ${request} COMMAND ${request})
endforeach()
