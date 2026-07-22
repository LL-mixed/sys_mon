find_package(CURL REQUIRED)

add_library(kimi_usage_core STATIC
    kimi_usage.cpp
)

set_target_properties(kimi_usage_core PROPERTIES
    POSITION_INDEPENDENT_CODE ON
)

target_include_directories(kimi_usage_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(kimi_usage_core PUBLIC
    nlohmann_json::nlohmann_json
    CURL::libcurl
)
