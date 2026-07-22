find_package(CURL REQUIRED)

add_library(glm_usage_core STATIC
    glm_usage.cpp
)

set_target_properties(glm_usage_core PROPERTIES
    POSITION_INDEPENDENT_CODE ON
)

target_include_directories(glm_usage_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(glm_usage_core PUBLIC
    nlohmann_json::nlohmann_json
    CURL::libcurl
)
