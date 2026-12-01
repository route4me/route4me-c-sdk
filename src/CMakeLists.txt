add_library(route4me STATIC route4me.c json_deserialize.c string_utils.c)
target_include_directories(route4me PUBLIC "${PROJECT_SOURCE_DIR}/include")
target_link_libraries(route4me PUBLIC json-c::json-c PRIVATE CURL::libcurl)
set_target_properties(route4me PROPERTIES ARCHIVE_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}/lib")
