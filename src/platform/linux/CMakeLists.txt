find_package(PkgConfig REQUIRED)

pkg_check_modules(LIBSENSORS IMPORTED_TARGET libsensors)
pkg_check_modules(LIBUDEV IMPORTED_TARGET libudev)
pkg_check_modules(LIBDRM IMPORTED_TARGET libdrm)

target_sources(sys_mon_core PRIVATE
    linux_collector.cpp
)

target_link_libraries(sys_mon_core PRIVATE dl)

if(LIBSENSORS_FOUND)
    target_compile_definitions(sys_mon_core PRIVATE HAS_LIBSENSORS)
    target_link_libraries(sys_mon_core PRIVATE PkgConfig::LIBSENSORS)
endif()

if(LIBUDEV_FOUND)
    target_compile_definitions(sys_mon_core PRIVATE HAS_LIBUDEV)
    target_link_libraries(sys_mon_core PRIVATE PkgConfig::LIBUDEV)
endif()

if(LIBDRM_FOUND)
    target_compile_definitions(sys_mon_core PRIVATE HAS_LIBDRM)
    target_link_libraries(sys_mon_core PRIVATE PkgConfig::LIBDRM)
endif()
