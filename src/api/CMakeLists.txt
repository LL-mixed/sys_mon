# Object library to avoid recompiling sources for both shared and static targets
add_library(sys_mon_obj OBJECT
    api.cpp
)
set_target_properties(sys_mon_obj PROPERTIES
    POSITION_INDEPENDENT_CODE ON
)
target_link_libraries(sys_mon_obj PUBLIC
    sys_mon_core
    codex_usage_core
    glm_usage_core
    kimi_usage_core
)
target_include_directories(sys_mon_obj PUBLIC
    ${PROJECT_SOURCE_DIR}/include
)

# Shared library (for CLI and external FFI consumers)
add_library(sys_mon SHARED $<TARGET_OBJECTS:sys_mon_obj>)
target_link_libraries(sys_mon PUBLIC sys_mon_core codex_usage_core glm_usage_core kimi_usage_core)
set_target_properties(sys_mon PROPERTIES
    VERSION ${PROJECT_VERSION}
    SOVERSION 0
)
target_include_directories(sys_mon PUBLIC ${PROJECT_SOURCE_DIR}/include)

# Static library (for bundling into the Tauri .app without dylib dependency)
add_library(sys_mon_static STATIC $<TARGET_OBJECTS:sys_mon_obj>)
target_link_libraries(sys_mon_static PUBLIC sys_mon_core codex_usage_core glm_usage_core kimi_usage_core)
target_include_directories(sys_mon_static PUBLIC ${PROJECT_SOURCE_DIR}/include)
