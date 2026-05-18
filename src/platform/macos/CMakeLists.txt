target_sources(sys_mon_core PRIVATE
    macos_collector.cpp
)

find_library(IOKIT_LIBRARY IOKit)
find_library(COREFOUNDATION_LIBRARY CoreFoundation)
find_library(PROC_LIBRARY proc)

target_link_libraries(sys_mon_core PRIVATE
    ${IOKIT_LIBRARY}
    ${COREFOUNDATION_LIBRARY}
    ${PROC_LIBRARY}
)
