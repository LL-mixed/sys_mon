add_library(sys_mon_core STATIC
    data_types.cpp
    collector.cpp
    dashboard_layout.cpp
    json_serialize.cpp
)

set_target_properties(sys_mon_core PROPERTIES
    POSITION_INDEPENDENT_CODE ON
)

target_include_directories(sys_mon_core PUBLIC
    ${PROJECT_SOURCE_DIR}/include
    ${PROJECT_SOURCE_DIR}/src
)

target_link_libraries(sys_mon_core PUBLIC
    nlohmann_json::nlohmann_json
)
