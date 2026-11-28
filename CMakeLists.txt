cmake_minimum_required(VERSION 3.27)
project(cppreference-mcp VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Sanitizer support (from email_backup)
option(ENABLE_SANITIZERS "Enable sanitizers for Debug builds" OFF)

if(ENABLE_SANITIZERS AND CMAKE_BUILD_TYPE STREQUAL "Debug")
    message(STATUS "Enabling sanitizers for Debug build")
    set(SANITIZER_FLAGS "-fsanitize=address,undefined -fno-omit-frame-pointer")
    set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} ${SANITIZER_FLAGS}")
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} ${SANITIZER_FLAGS}")
    set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} ${SANITIZER_FLAGS}")
    set(CMAKE_SHARED_LINKER_FLAGS "${CMAKE_SHARED_LINKER_FLAGS} ${SANITIZER_FLAGS}")
    set(CMAKE_C_FLAGS_DEBUG "${CMAKE_C_FLAGS_DEBUG} -O0 -g")
    set(CMAKE_CXX_FLAGS_DEBUG "${CMAKE_CXX_FLAGS_DEBUG} -O0 -g")
endif()

# Output directory: out/<Debug|Release>/
set(BUILD_TYPE "${CMAKE_BUILD_TYPE}")
if(CMAKE_CONFIGURATION_TYPES)
    if("${CMAKE_CFG_INTDIR}" STREQUAL ".")
        set(BUILD_TYPE "${CMAKE_BUILD_TYPE}")
    else()
        set(BUILD_TYPE "${CMAKE_CFG_INTDIR}")
    endif()
else()
    if("${BUILD_TYPE}" STREQUAL "")
        set(BUILD_TYPE "Debug")
    endif()
endif()
set(OUTPUT_DIR "${CMAKE_BINARY_DIR}/../out/${BUILD_TYPE}")
file(MAKE_DIRECTORY "${OUTPUT_DIR}")

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${OUTPUT_DIR}")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${OUTPUT_DIR}")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")

# Homebrew paths for macOS ARM64
list(PREPEND CMAKE_PREFIX_PATH /opt/homebrew)
set(OPENSSL_ROOT_DIR /opt/homebrew/opt/openssl)

# FetchContent for dependencies
include(FetchContent)

# JSON is a direct dependency of this project, not a transitive one: the
# protocol, server, transport and client sources name nlohmann::json in their
# own declarations. The configuration library fetches it too, but that
# CMakeLists.txt is never processed here (see the SOURCE_SUBDIR no-cmake note
# below), so its target cannot be relied on.
#
# SYSTEM keeps the headers off the user-header search path: without it they
# arrive as -I, so a warning from upstream json.hpp lands in our build output.
# The test and fuzz targets already got -isystem for gtest the same way.
FetchContent_Declare(
        nlohmann_json
        GIT_REPOSITORY https://github.com/nlohmann/json.git
        GIT_TAG v3.11.3
        SYSTEM
)
FetchContent_MakeAvailable(nlohmann_json)

FetchContent_Declare(
        cpp-httplib
        GIT_REPOSITORY https://github.com/yhirose/cpp-httplib.git
        GIT_TAG v0.16.0
)
# This project does not need Brotli. Keeping it off also avoids build failures
# when a Homebrew upgrade leaves a stale Brotli path in the CMake cache.
set(HTTPLIB_USE_BROTLI_IF_AVAILABLE OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(cpp-httplib)

# Fetch thread_pool from GitHub
FetchContent_Declare(
    thread_pool
    GIT_REPOSITORY https://github.com/AbstractSoft/thread_pool.git
    GIT_TAG main
)
set(BUILD_TESTS OFF)
FetchContent_MakeAvailable(thread_pool)
unset(BUILD_TESTS)

# Fetch configuration from GitHub (header-only, fetch sources only).
# The upstream project is deliberately not added to the build: its
# CMakeLists.txt would define a second create_output_dir target and pull in
# GoogleTest. Pointing SOURCE_SUBDIR at a directory that has no
# CMakeLists.txt makes FetchContent_MakeAvailable() stop after downloading,
# which is the supported replacement for FetchContent_Populate().
FetchContent_Declare(
    configuration
    GIT_REPOSITORY https://github.com/AbstractSoft/configuration.git
    GIT_TAG main
    SOURCE_SUBDIR no-cmake
)
FetchContent_MakeAvailable(configuration)

add_library(configuration_lib INTERFACE)
target_include_directories(configuration_lib INTERFACE
    ${configuration_SOURCE_DIR}/include
)
target_link_libraries(configuration_lib INTERFACE nlohmann_json::nlohmann_json)
add_library(configuration::configuration ALIAS configuration_lib)

# SQLite3
find_package(SQLite3 REQUIRED)

# html_md library (HTML-to-markdown converter, depends on gumbo-parser).
# Neither upstream project is added to the build: html_md's CMakeLists would
# also build its example and copy headers into out/, and gumbo's sources are
# compiled into our own `gumbo` target below. Pointing SOURCE_SUBDIR at a
# directory without a CMakeLists.txt makes FetchContent_MakeAvailable() stop
# after populating — the supported replacement for the deprecated
# FetchContent_Populate().
FetchContent_Declare(
        gumbo
        GIT_REPOSITORY https://codeberg.org/gumbo-parser/gumbo-parser.git
        GIT_TAG 0.13.2
        GIT_SHALLOW TRUE
        SOURCE_SUBDIR no-cmake
)
FetchContent_MakeAvailable(gumbo)

file(GLOB _gumbo_c_files "${gumbo_SOURCE_DIR}/src/*.c")
add_library(gumbo STATIC ${_gumbo_c_files})
target_include_directories(gumbo PUBLIC "${gumbo_SOURCE_DIR}/src")
set_target_properties(gumbo PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED ON)
# gumbo 0.13.2 keeps enums in a void*-typed vector and casts them back out
# (error.c:82, parser.c:750), which LLVM reports as
# -Wvoid-pointer-to-enum-cast. The sources are upstream, so the diagnostic is
# disabled for this target only; it does not leak into project targets.
if(CMAKE_C_COMPILER_ID MATCHES "Clang")
    target_compile_options(gumbo PRIVATE -Wno-void-pointer-to-enum-cast)
endif()

FetchContent_Declare(
        html_md
        GIT_REPOSITORY https://github.com/AbstractSoft/html_md.git
        GIT_TAG main
        GIT_SHALLOW TRUE
        SOURCE_SUBDIR no-cmake
)
FetchContent_MakeAvailable(html_md)

add_library(html_md STATIC "${html_md_SOURCE_DIR}/src/converter.cpp")
target_include_directories(html_md PUBLIC "${html_md_SOURCE_DIR}/include")
target_link_libraries(html_md PRIVATE gumbo)

add_executable(cppreference-mcp
        src/main.cpp
        src/client/client.cpp
        src/client/client.hpp
        src/client/retry_budget.hpp
        src/server/server.cpp
        src/server/server.hpp
        src/server/protocol.cpp
        src/server/protocol.hpp
        src/server/era.hpp
        src/server/request_context.hpp
        src/server/protocol_response.hpp
        src/server/http_policy.hpp
        src/server/http_request_headers.hpp
        src/server/http_verdict.hpp
        src/server/http_transport.cpp
        src/server/http_transport.hpp
        src/config/config.cpp
        src/config/config.hpp
        src/config/cache_config.hpp
        src/config/client_config.hpp
        src/config/content_config.hpp
        src/config/server_config.hpp
        src/config/application_config.hpp
        src/config/defaults_only.hpp
        src/config/numeric_setting.hpp
        src/db/sqlite_error.hpp
        src/db/statement_guard.hpp
        src/db/sqlite_db.hpp
        src/db/sqlite_db.cpp
        src/cache/cache.cpp
        src/cache/cache.hpp
        src/parser/section.hpp
        src/parser/html_to_md.cpp
        src/parser/html_to_md.hpp
)

target_compile_definitions(cppreference-mcp PRIVATE CPPHTTPLIB_OPENSSL_SUPPORT)
target_link_libraries(cppreference-mcp PRIVATE
        nlohmann_json::nlohmann_json
        httplib::httplib
        ${SQLITE3_LIBRARIES}
        thread_pool::thread_pool
        configuration::configuration
        html_md
)

target_include_directories(cppreference-mcp PRIVATE
        ${CMAKE_SOURCE_DIR}/src
        ${cpp-httplib_SOURCE_DIR}
        ${configuration_SOURCE_DIR}/include
        ${thread_pool_SOURCE_DIR}/include
        ${html_md_SOURCE_DIR}/include
)
if(NOT SQLITE3_LIBRARIES)
    target_link_libraries(cppreference-mcp PRIVATE sqlite3)
endif()

# Copy config.json to output directory alongside the binary
add_custom_command(TARGET cppreference-mcp POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_SOURCE_DIR}/config.json"
        "$<TARGET_FILE_DIR:cppreference-mcp>/config.json"
)

# Clean up FetchContent artifacts leaked into out/
add_custom_command(TARGET cppreference-mcp POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E rm -f "$<TARGET_FILE_DIR:cppreference-mcp>/thread_pool.hpp"
        COMMAND ${CMAKE_COMMAND} -E rm -f "$<TARGET_FILE_DIR:cppreference-mcp>/libthread_pool.a"
        COMMAND ${CMAKE_COMMAND} -E rm -f "$<TARGET_FILE_DIR:cppreference-mcp>/libgumbo.a"
        COMMAND ${CMAKE_COMMAND} -E rm -f "$<TARGET_FILE_DIR:cppreference-mcp>/libhtml_md.a"
        COMMAND ${CMAKE_COMMAND} -E rm -f "$<TARGET_FILE_DIR:cppreference-mcp>/converter.hpp"
)

# C++23 features
target_compile_features(cppreference-mcp PRIVATE cxx_std_23)

# Tests
option(BUILD_TESTS "Build unit tests" OFF)
option(ENABLE_COVERAGE "Instrument tests for code coverage" OFF)

if(BUILD_TESTS)
    enable_testing()

    FetchContent_Declare(
        googletest
        GIT_REPOSITORY https://github.com/google/googletest.git
        GIT_TAG v1.14.0
    )
    set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
    FetchContent_MakeAvailable(googletest)

    # gtest-all.cc trips -Wcharacter-conversion (char8_t to char32_t in
    # gtest-printers.h) on LLVM 20+. Scoped to the dependency target so the
    # dependency's warnings do not mix with the project's own output.
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        target_compile_options(gtest PRIVATE -Wno-character-conversion)
    endif()

    add_executable(cppreference-mcp-tests
        tests/parser_tests.cpp
        tests/protocol_tests.cpp
        tests/config_tests.cpp
        tests/http_policy_tests.cpp
        tests/http_transport_tests.cpp
        tests/cache_tests.cpp
        tests/client_budget_tests.cpp
        src/parser/html_to_md.cpp
        src/server/protocol.cpp
        src/server/http_transport.cpp
        src/client/client.cpp
        src/config/config.cpp
        src/cache/cache.cpp
        src/db/sqlite_db.cpp
    )

    target_link_libraries(cppreference-mcp-tests PRIVATE
        GTest::gtest_main
        nlohmann_json::nlohmann_json
        httplib::httplib
        html_md
        ${SQLITE3_LIBRARIES}
    )
    if(NOT SQLITE3_LIBRARIES)
        target_link_libraries(cppreference-mcp-tests PRIVATE sqlite3)
    endif()

    target_include_directories(cppreference-mcp-tests PRIVATE
        ${CMAKE_SOURCE_DIR}/src
        ${html_md_SOURCE_DIR}/include
        ${configuration_SOURCE_DIR}/include
    )

    if(ENABLE_COVERAGE)
        if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
            target_compile_options(cppreference-mcp-tests PRIVATE
                -fprofile-instr-generate -fcoverage-mapping)
            target_link_options(cppreference-mcp-tests PRIVATE
                -fprofile-instr-generate -fcoverage-mapping)
        else()
            target_compile_options(cppreference-mcp-tests PRIVATE
                --coverage -O0 -g)
            target_link_options(cppreference-mcp-tests PRIVATE --coverage)
        endif()
    endif()

    include(GoogleTest)
    gtest_discover_tests(cppreference-mcp-tests)
endif()

# Fuzz targets (need a toolchain with libFuzzer: -fsanitize=fuzzer)
option(BUILD_FUZZ_TARGETS "Build libFuzzer harnesses" OFF)

if(BUILD_FUZZ_TARGETS)
    add_executable(cppreference-mcp-fuzz-protocol
        tests/fuzz_protocol.cpp
        src/server/protocol.cpp
    )

    target_link_libraries(cppreference-mcp-fuzz-protocol PRIVATE
        nlohmann_json::nlohmann_json
    )

    target_include_directories(cppreference-mcp-fuzz-protocol PRIVATE
        ${CMAKE_SOURCE_DIR}/src
    )

    target_compile_options(cppreference-mcp-fuzz-protocol PRIVATE
        -fsanitize=fuzzer,address,undefined -fno-omit-frame-pointer -g)
    target_link_options(cppreference-mcp-fuzz-protocol PRIVATE
        -fsanitize=fuzzer,address,undefined)
endif()
