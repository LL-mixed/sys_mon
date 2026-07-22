cmake_minimum_required(VERSION 3.16)
project(sys_mon VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Third-party dependencies (git submodules)
add_subdirectory(third_party/json)
add_subdirectory(third_party/ftxui)

# Project libraries and executables
add_subdirectory(src/core)
add_subdirectory(src/codex)
add_subdirectory(src/glm)
add_subdirectory(src/kimi)
add_subdirectory(src/platform)
add_subdirectory(src/api)
add_subdirectory(src/cli)

# Testing
option(BUILD_TESTING "Build tests" ON)
if(BUILD_TESTING)
    enable_testing()
    include(FetchContent)
    FetchContent_Declare(
        Catch2
        GIT_REPOSITORY https://github.com/catchorg/Catch2.git
        GIT_TAG        v3.5.2
        SOURCE_DIR     ${CMAKE_CURRENT_SOURCE_DIR}/third_party/catch2
    )
    FetchContent_MakeAvailable(Catch2)
    add_subdirectory(tests)
endif()
