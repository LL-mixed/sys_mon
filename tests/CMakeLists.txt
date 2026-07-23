include(Catch)

add_executable(sys_mon_tests
    unit/test_json.cpp
    unit/test_codex_usage.cpp
    unit/test_glm_usage.cpp
    unit/test_kimi_usage.cpp
    unit/test_c_api.cpp
    unit/test_cli_args.cpp
    unit/test_dashboard_layout.cpp
    ${PROJECT_SOURCE_DIR}/src/cli/args.cpp
)

if(UNIX AND NOT APPLE)
    target_sources(sys_mon_tests PRIVATE
        platform/test_linux_static.cpp
        platform/test_linux_hw_status.cpp
        platform/test_linux_system.cpp
        integration/test_live.cpp
    )
    target_compile_definitions(sys_mon_tests PRIVATE
        TEST_FIXTURE_PATH="${CMAKE_CURRENT_SOURCE_DIR}/platform/fixtures/"
    )
    # Note: trailing slash is important for path concatenation
elseif(APPLE)
    target_sources(sys_mon_tests PRIVATE
        platform/test_macos.cpp
    )
endif()

target_link_libraries(sys_mon_tests PRIVATE
    sys_mon
    sys_mon_core
    glm_usage_core
    kimi_usage_core
    Catch2::Catch2WithMain
)
catch_discover_tests(sys_mon_tests)
