add_library(sys_mon_core STATIC
    data_types.cpp
    collector.cpp
)

target_include_directories(sys_mon_core PUBLIC
    ${PROJECT_SOURCE_DIR}/include
    ${PROJECT_SOURCE_DIR}/src
)

target_link_libraries(sys_mon_core PUBLIC
    nlohmann_json::nlohmann_json
)
