add_library(sys_mon SHARED
    api.cpp
)

target_link_libraries(sys_mon PRIVATE
    sys_mon_core
)

set_target_properties(sys_mon PROPERTIES
    VERSION ${PROJECT_VERSION}
    SOVERSION 0
)

target_include_directories(sys_mon PUBLIC
    ${PROJECT_SOURCE_DIR}/include
)
