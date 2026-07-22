# Vendored codex_usage_core — data-fetching layer from the codex-usage-cpp project

find_package(CURL REQUIRED)

add_library(codex_usage_core STATIC
    usage_snapshot.cpp
    snapshot_store.cpp
    refresh_scheduler.cpp
    composite_snapshot_source.cpp
    codex_path_resolver.cpp
    codex_app_server_client.cpp
    app_server_protocol.cpp
    codex_response_parser.cpp
    reset_credits_client.cpp
    auth_context.cpp
    proxy_resolver.cpp
    config_loader.cpp
    codex_options.cpp
    env_builder.cpp
    dashboard_common.cpp
)

set_target_properties(codex_usage_core PROPERTIES
    POSITION_INDEPENDENT_CODE ON
)

target_include_directories(codex_usage_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(codex_usage_core PUBLIC
    nlohmann_json::nlohmann_json
    CURL::libcurl
)
