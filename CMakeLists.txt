#
# cppreference MCP server
#
# Copyright (C) 2026 Eduard Ghergu, PhD <eduard.ghergu@professional-programmer.com>
# Licensed under the Apache License, Version 2.0 (the "License");
# you may not use this file except in compliance with the License.
# You may obtain a copy of the License at
#
#     http://www.apache.org/licenses/LICENSE-2.0
#
# Unless required by applicable law or agreed to in writing, software
# distributed under the License is distributed on an "AS IS" BASIS,
# WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
# See the License for the specific language governing permissions and
# limitations under the License.
#

# 3.30 is the floor the configuration dependency asks for: the CXX_MODULES file
# set that carries its module interface units needs CMake's module support.
cmake_minimum_required(VERSION 3.30)

# Toolchain selection, before project() decides.
# The configuration dependency is built on named modules, and Apple clang has
# none (it rejects both `import` and `export module`). A consumer has to compile
# the module with the same toolchain that produced it, so this project needs
# upstream LLVM too, not just the library. Homebrew's llvm formula is upstream
# LLVM, so on macOS the build prefers it over whatever the IDE picked. This runs
# before project() because that is where the compiler is chosen, and it replaces
# only an Apple path or an unset compiler: any other compiler named on the command
# line or in the cache is left alone. The same block runs upstream, where it is
# useless to a FetchContent consumer because the parent's project() has already
# fixed the compiler.
option(CPPREFERENCE_PREFER_LLVM
        "Use Homebrew LLVM instead of Apple clang on macOS" ON)

if(CPPREFERENCE_PREFER_LLVM AND CMAKE_HOST_APPLE AND NOT CMAKE_CROSSCOMPILING)
    set(_llvm_root "")
    foreach(_prefix IN ITEMS "/opt/homebrew/opt/llvm" "/usr/local/opt/llvm")
        if(EXISTS "${_prefix}/bin/clang++")
            set(_llvm_root "${_prefix}")
            break()
        endif()
    endforeach()

    set(_apple_pattern "^/usr/bin/|Xcode.*usr/bin/|CommandLineTools")

    foreach(_var IN ITEMS CMAKE_C_COMPILER CMAKE_CXX_COMPILER)
        set(_current "${${_var}}")
        if(_llvm_root AND (_current STREQUAL "" OR _current MATCHES "${_apple_pattern}"))
            if(_var STREQUAL "CMAKE_C_COMPILER")
                set(_replacement "${_llvm_root}/bin/clang")
                set(_doc "C compiler")
            else()
                set(_replacement "${_llvm_root}/bin/clang++")
                set(_doc "C++ compiler")
            endif()
            if(NOT _current STREQUAL _replacement)
                set(${_var} "${_replacement}" CACHE FILEPATH "${_doc}" FORCE)
                if(_current STREQUAL "")
                    message(STATUS "${_var}: using upstream LLVM at ${_llvm_root} "
                            "(Apple clang has no named modules)")
                else()
                    message(STATUS "${_var}: ${_current} has no named modules; "
                            "using upstream LLVM at ${_llvm_root}")
                endif()
            endif()
        endif()
    endforeach()
endif()

project(cppreference-mcp VERSION 1.0.0 LANGUAGES C CXX)

# Stop here with the fix spelled out rather than letting the compiler fail later
# on a module syntax error, deep inside the configuration dependency.
if(CMAKE_CXX_COMPILER_ID STREQUAL "AppleClang")
    message(FATAL_ERROR
            "Apple clang does not support named modules, and the configuration "
            "dependency needs them.\n"
            "Install upstream LLVM and configure with it:\n"
            "  brew install llvm\n"
            "  cmake -S . -B cmake-build-debug -DCMAKE_CXX_COMPILER="
            "/opt/homebrew/opt/llvm/bin/clang++\n"
            "A build directory configured with Apple clang has to be deleted and "
            "configured again: CMake will not change the compiler of an existing "
            "cache. Pass -DCPPREFERENCE_PREFER_LLVM=OFF to opt out of the "
            "selection above, but this project cannot build without named modules.")
endif()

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

# Fuzzing support: an opt-in Debug configuration that builds
# tests/fuzz_html_to_markdown.cpp into an executable libFuzzer drives directly.
#
# Three flag sets, three jobs:
#
#   - `fuzzer-no-link` on the compile side gives every basic block a coverage
#     counter, which is what lets the fuzzer keep the inputs that reach new code.
#     It has to reach the libraries and not just the target: instrumented only at
#     the call site, the search over the converter's own passes is blind.
#   - the same flag on the link side resolves those counters against the coverage
#     runtime without pulling in libFuzzer's `main`. That is what keeps
#     cppreference-mcp, the test binary and the firewall linkable in this
#     configuration, so one switch does not cost the other targets.
#   - the fuzz target itself links plain `fuzzer`, which adds the driver.
#
# The sanitizers ride along for the same reason they do in ENABLE_SANITIZERS: a
# guided-but-unchecked parser only reports the bugs that already crash.
option(ENABLE_FUZZING "Build the libFuzzer target for the parser" OFF)

if(ENABLE_FUZZING)
    if(NOT CMAKE_BUILD_TYPE STREQUAL "Debug")
        message(FATAL_ERROR
            "ENABLE_FUZZING is a Debug configuration: it needs the debug "
            "instrumentation and unoptimised libraries, and a Release build "
            "hides the very paths a sanitizer would report. Configure the Debug "
            "directory with -DCMAKE_BUILD_TYPE=Debug -DENABLE_FUZZING=ON.")
    endif()

    if(NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        message(FATAL_ERROR
            "ENABLE_FUZZING needs Clang: libFuzzer ships with it, and GCC has no "
            "-fsanitize=fuzzer. The compiler this directory chose is "
            "${CMAKE_CXX_COMPILER_ID}.")
    endif()

    message(STATUS "Enabling the fuzzing configuration: coverage counters + ASan + UBSan")

    set(FUZZING_COMPILE_FLAGS
        "-fsanitize=fuzzer-no-link,address,undefined -fno-omit-frame-pointer")
    set(FUZZING_LINK_FLAGS "-fsanitize=fuzzer-no-link,address,undefined")

    set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} ${FUZZING_COMPILE_FLAGS}")
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} ${FUZZING_COMPILE_FLAGS}")
    set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} ${FUZZING_LINK_FLAGS}")
    set(CMAKE_SHARED_LINKER_FLAGS "${CMAKE_SHARED_LINKER_FLAGS} ${FUZZING_LINK_FLAGS}")
    set(CMAKE_C_FLAGS_DEBUG "${CMAKE_C_FLAGS_DEBUG} -O1 -g")
    set(CMAKE_CXX_FLAGS_DEBUG "${CMAKE_CXX_FLAGS_DEBUG} -O1 -g")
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
#
# Shallow clones where they help: FetchContent re-runs its git step on every
# reconfigure — that is not something UPDATE_DISCONNECTED stops, it was tried and
# the clones still ran — and cloning the full history of seven repositories is most
# of what a reconfigure costs. A shallow checkout shrinks the window in which a
# reconfigure holds a dependency tree part-written while a build is reading it,
# which is how a header gets reported missing and then found again. It narrows that
# race, it does not close it: a reconfigure and a build must still not overlap, and
# no setting here makes them not overlap.
include(FetchContent)

# JSON is a direct dependency of this project, not a transitive one: the
# protocol, server, transport and client sources name nlohmann::json in their
# own declarations. The configuration library uses it too, but keeps it a private
# dependency since v2.0.0 — it is compiled into that library and never offered to
# a consumer — so its target cannot be relied on here.
#
# SYSTEM keeps the headers off the user-header search path: without it they
# arrive as -I, so a warning from upstream json.hpp lands in our build output.
# The test target already got -isystem for gtest the same way.
FetchContent_Declare(
        nlohmann_json
        GIT_REPOSITORY https://github.com/nlohmann/json.git
        GIT_TAG v3.11.3
        GIT_SHALLOW TRUE
        SYSTEM
)
FetchContent_MakeAvailable(nlohmann_json)

FetchContent_Declare(
        cpp-httplib
        GIT_REPOSITORY https://github.com/yhirose/cpp-httplib.git
        GIT_TAG v0.16.0
        GIT_SHALLOW TRUE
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

# thread_pool's own CMakeLists redirects its archive to
# ${CMAKE_BINARY_DIR}/../out/<config> — the repo's out/ directory, next to our
# executables — and copies its header there as well. Pull the archive back into
# <build>/lib, where every other archive this project produces already lands.
#
# The file is a link input, not litter: cppreference-mcp and
# cppreference-mcp-tests both take thread_pool::thread_pool, and the delete step
# further down removed it between the two links. A clean rebuild then failed on the
# second one with "no such file or directory: out/Debug/libthread_pool.a", which is
# what surfaced this on 2026-11-30 — the tests target started linking thread_pool
# when the integration suite came in, so a cleanup that had only ever deleted a
# file nobody else needed turned into a broken build.
if(TARGET thread_pool)
    set_target_properties(thread_pool PROPERTIES
            ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")
endif()

# Fetch configuration from GitHub.
#
# Since v2.0.0 this is a module-based, compiled library rather than a header-only
# one: a consumer writes `import configuration;` and links
# configuration::configuration. The JSON implementation sits inside it behind
# opaque handles, so nothing that imports the module names nlohmann::json or
# instantiates a JSON template.
#
# Upstream's CMakeLists.txt is still deliberately not processed. It would define a
# second create_output_dir target (thread_pool defines one), fetch a second copy
# of GoogleTest, and drop the dylib in its own out/ tree. The sources are compiled
# into a target of our own below, which is the same download-only pattern used for
# gumbo and html_md. Pointing SOURCE_SUBDIR at a directory that has no
# CMakeLists.txt makes FetchContent_MakeAvailable() stop after downloading, which
# is the supported replacement for FetchContent_Populate().
#
# The tag is the pin, and bumping it is a deliberate act here rather than
# whatever main happens to hold at configure time: 2.0.1 through 2.0.3 each landed
# a semantics change (the integer-fit check, the readable/storable split, key
# validation), and an unpinned branch let any of them break this build without a
# commit in it — 2.0.2 did, in seven config tests. Tags are what nlohmann,
# cpp-httplib, GoogleTest and gumbo are pinned to for the same reason. Shallow
# because the tag is immutable, so there is no history to keep for a re-checkout.
# thread_pool and html_md stay on main, which is a real exposure rather than a
# safe default: an upstream html_md change can break the parser suite just the
# same way. They are left tracking because neither is in the middle of a
# migration the way this one was.
FetchContent_Declare(
    configuration
    GIT_REPOSITORY https://github.com/AbstractSoft/configuration.git
    GIT_TAG v2.0.4
    GIT_SHALLOW TRUE
    SOURCE_SUBDIR no-cmake
)
FetchContent_MakeAvailable(configuration)

# The library's version, read out of the fetched project() line rather than written
# down here. It sets the dylib's install name and soname, so a copy in this file is
# one more thing that can disagree with the dependency: with the read in place,
# bumping the reference upstream moves the artifact name here without a second
# edit. Pass -DCONFIGURATION_LIBRARY_VERSION to override the read, which is also
# the escape hatch if upstream ever changes the shape of that line.
if(NOT CONFIGURATION_LIBRARY_VERSION)
    file(STRINGS "${configuration_SOURCE_DIR}/CMakeLists.txt" _configuration_version
            REGEX "^project\\(configuration VERSION [0-9.]+")
    if(NOT _configuration_version MATCHES "VERSION ([0-9.]+)")
        message(FATAL_ERROR
                "Could not read the configuration library version from "
                "${configuration_SOURCE_DIR}/CMakeLists.txt. The project() line it "
                "is read from has changed shape. Configure with "
                "-DCONFIGURATION_LIBRARY_VERSION=<version> and fix this read.")
    endif()
    set(CONFIGURATION_LIBRARY_VERSION "${CMAKE_MATCH_1}")
endif()
# The soname carries the major only, which is what an ABI break has to look like
# to a consumer that links the dylib without rebuilding it.
string(REGEX MATCH "^[0-9]+" CONFIGURATION_LIBRARY_SOVERSION "${CONFIGURATION_LIBRARY_VERSION}")

# The interface is split into one partition per type, with a primary unit that only
# re-exports them. The glob keeps this recipe working when upstream adds a
# partition. Module units go through the CXX_MODULES file set and not through
# add_library(): naming one in both places makes CMake warn that the source already
# belongs to the file set. configuration_impl.cpp is the only ordinary translation
# unit — the one place upstream includes json.hpp.
file(GLOB _configuration_modules "${configuration_SOURCE_DIR}/src/*.cppm")
add_library(configuration_lib SHARED "${configuration_SOURCE_DIR}/src/configuration_impl.cpp")
# BASE_DIRS is not decoration. A CXX_MODULES file set defaults to the project's
# source directory as its base, and the fetched sources are only under that base
# when the build directory sits inside the tree. Configure with a build directory
# elsewhere — a CI runner, a sibling build/, an IDE that keeps its own — and CMake
# rejects every .cppm with "must be one of the file set's base directories". Naming
# the dependency's own source directory makes the target correct either way.
target_sources(configuration_lib PUBLIC FILE_SET CXX_MODULES BASE_DIRS ${configuration_SOURCE_DIR}
    FILES ${_configuration_modules})
target_link_libraries(configuration_lib PRIVATE nlohmann_json::nlohmann_json)
# Shared on purpose: the JSON code is compiled once here instead of into every
# binary that reads a config file. The version properties mirror upstream's own
# target so the artifact has the same install name (libconfiguration.<major>.dylib).
set_target_properties(configuration_lib PROPERTIES
    POSITION_INDEPENDENT_CODE ON
    # The CMake target is configuration_lib so it cannot be confused with the C++ module
    # named configuration; the artifact keeps upstream's name.
    OUTPUT_NAME configuration
    CXX_STANDARD 23
    CXX_STANDARD_REQUIRED ON
    VERSION ${CONFIGURATION_LIBRARY_VERSION}
    SOVERSION ${CONFIGURATION_LIBRARY_SOVERSION}
)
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

# ── Project modules ──────────────────────────────────────────────────────────
#
# One module per layer, one interface partition per type — the header-per-type
# rule this repo keeps, expressed as partitions instead of files. A module's
# partitions must live in a single target, and one target cannot host two modules
# where one imports the other, so each layer is its own static library that the
# executable, the tests and the firewall target link.
#
# The storage layer. Its interface names neither sqlite3* nor sqlite3_stmt*: the
# handle and the prepared statements sit in SqliteDb::impl, inside the
# implementation unit, which is the only file in the layer that includes
# sqlite3.h. StatementGuard lives in an interface partition that the primary
# imports without re-exporting, so consumers can reach it but not name it.
add_library(cppreference_db STATIC
        src/db/db_impl.cpp
)
target_sources(cppreference_db PUBLIC FILE_SET CXX_MODULES FILES
        src/db/db.cppm
        src/db/sqlite_error.cppm
        src/db/sqlite_db.cppm
        src/db/statement_guard.cppm
)
# PRIVATE, and it matters twice over: the C library is the implementation unit's
# business, and a static archive cannot carry its own dependency, so consumers
# inherit the link while gaining no include directory to sqlite3.h with. That
# absence is what the firewall target tests.
target_link_libraries(cppreference_db PRIVATE ${SQLITE3_LIBRARIES})
if(NOT SQLITE3_LIBRARIES)
    target_link_libraries(cppreference_db PRIVATE sqlite3)
endif()

# The HTML-to-markdown layer. The converter and gumbo behind it stay inside the
# implementation unit, so the interface is std::string in, std::string out.
add_library(cppreference_parser STATIC
        src/parser/parser_impl.cpp
)
target_sources(cppreference_parser PUBLIC FILE_SET CXX_MODULES FILES
        src/parser/parser.cppm
        src/parser/section.cppm
        src/parser/html_to_md.cppm
)
target_link_libraries(cppreference_parser PRIVATE html_md)
# PRIVATE for the same reason as the C library above: converter.hpp is the
# implementation unit's business, and importing the parser should not put html_md
# or gumbo on a consumer's search path.
target_include_directories(cppreference_parser PRIVATE ${html_md_SOURCE_DIR}/include)

# The JSON-free vocabulary of the protocol: the era a request is served under, the
# mirrored streamable-HTTP headers a modern request must carry, and the facts the
# transport admission rules read. The partitions carry the definitions, so the
# implementation unit below has nothing in it but its own declaration — see the
# comment there for why the file is still required.
add_library(cppreference_protocol STATIC
        src/server/protocol_impl.cpp
)
target_sources(cppreference_protocol PUBLIC FILE_SET CXX_MODULES FILES
        src/server/protocol.cppm
        src/server/era.cppm
        src/server/request_context.cppm
        src/server/request_headers.cppm
)

# The configuration layer: the loader and the section types it produces. Each
# section carries its defaults as member initialisers; the bounds a written value
# must satisfy stay in the implementation unit, so a consumer reads validated
# values and never sees a range descriptor or a JSON document.
add_library(cppreference_config STATIC
        src/config/config_impl.cpp
)
target_sources(cppreference_config PUBLIC FILE_SET CXX_MODULES FILES
        src/config/config.cppm
        src/config/config_config.cppm
        src/config/config_error.cppm
        src/config/application_config.cppm
        src/config/cache_config.cppm
        src/config/client_config.cppm
        src/config/content_config.cppm
        src/config/server_config.cppm
)
# PUBLIC, and unlike the two above: the section partitions name the library's field
# descriptor in their bodies, so an importer of cppreference.config must be able to
# load configuration's module interface too. The dylib arrives with it.
target_link_libraries(cppreference_config PUBLIC configuration::configuration)

# The cache layer. One type, so one interface unit and no partitions; the storage
# module it is built on stays behind it, and the destructor that needs SqliteDb
# complete is compiled here rather than at every site that owns a Cache.
add_library(cppreference_cache STATIC
        src/cache/cache_impl.cpp
)
target_sources(cppreference_cache PUBLIC FILE_SET CXX_MODULES FILES
        src/cache/cache.cppm
)
# PUBLIC on purpose, unlike the other two: Cache's interface names db::SqliteDb in a
# member, so an importer of cppreference.cache must be able to load the storage
# module's interface as well.
target_link_libraries(cppreference_cache PUBLIC cppreference_db)

# The HTTP client layer: the client and the retry budget that bounds it. The
# cpp-httplib client sits in Client::impl, so importing this module puts neither
# httplib.h nor a json type on a consumer's path.
add_library(cppreference_client STATIC
        src/client/client_impl.cpp
)
target_sources(cppreference_client PUBLIC FILE_SET CXX_MODULES FILES
        src/client/client.cppm
        src/client/retry_budget.cppm
        src/client/client_client.cppm
)
# PRIVATE: httplib.h and json.hpp belong to the implementation unit. The archive
# still cannot carry its own dependency, so the link propagates to the executable
# either way; only the headers stay where they are.
target_link_libraries(cppreference_client PRIVATE
        httplib::httplib
        nlohmann_json::nlohmann_json
)

add_executable(cppreference-mcp
        src/main.cpp
        src/server/server.cpp
        src/server/server.hpp
        src/server/protocol.cpp
        src/server/protocol.hpp
        src/server/protocol_response.hpp
        src/server/http_policy.hpp
        src/server/http_verdict.hpp
        src/server/http_transport.cpp
        src/server/http_transport.hpp
)

target_compile_definitions(cppreference-mcp PRIVATE CPPHTTPLIB_OPENSSL_SUPPORT)
target_link_libraries(cppreference-mcp PRIVATE
        nlohmann_json::nlohmann_json
        httplib::httplib
        cppreference_db
        cppreference_parser
        cppreference_protocol
        cppreference_config
        cppreference_cache
        cppreference_client
        thread_pool::thread_pool
)

target_include_directories(cppreference-mcp PRIVATE
        ${CMAKE_SOURCE_DIR}/src
        ${cpp-httplib_SOURCE_DIR}
        ${thread_pool_SOURCE_DIR}/include
)

# Copy config.json to output directory alongside the binary
add_custom_command(TARGET cppreference-mcp POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_SOURCE_DIR}/config.json"
        "$<TARGET_FILE_DIR:cppreference-mcp>/config.json"
)

# The one artifact worth removing from out/<config>: thread_pool's POST_BUILD step
# copies its public header next to our binary, and a stray thread_pool.hpp sitting
# beside the executable is noise that a reader could mistake for a shipped file.
#
# There is no longer a libthread_pool.a line here, and one must never come back:
# the archive's output directory is redirected to <build>/lib above, and it is the
# file both cppreference-mcp and cppreference-mcp-tests link. Deleting it after the
# first of the two links made the second fail on a missing input.
add_custom_command(TARGET cppreference-mcp POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E rm -f "$<TARGET_FILE_DIR:cppreference-mcp>/thread_pool.hpp"
)

# C++23 features
target_compile_features(cppreference-mcp PRIVATE cxx_std_23)

# Tests
option(BUILD_TESTS "Build unit tests" OFF)
option(ENABLE_COVERAGE "Instrument tests for code coverage" OFF)

if(ENABLE_COVERAGE AND NOT BUILD_TESTS)
    message(WARNING
        "ENABLE_COVERAGE has no effect without BUILD_TESTS: the profile is "
        "collected by running cppreference-mcp-tests, which only exists in that "
        "configuration. Reconfigure with -DBUILD_TESTS=ON.")
endif()

# Coverage instrumentation, in two halves that both have to reach an executable.
#
# Clang emits an undefined reference to __llvm_profile_runtime into every object
# it instruments, and the driver only pulls the runtime in when the flag also
# appears on the link line. A target compiled with the flag and linked without it
# fails with "Undefined symbols: ___llvm_profile_runtime" -- measured on this
# toolchain, not assumed. The two halves are separate entry points because
# target_link_options is illegal on a STATIC library: the six module archives take
# the compile side only, and every executable that links them takes both.
function(cppreference_cover_compile target)
    if(NOT ENABLE_COVERAGE)
        return()
    endif()
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        target_compile_options(${target} PRIVATE -fprofile-instr-generate -fcoverage-mapping)
    else()
        target_compile_options(${target} PRIVATE --coverage -O0 -g)
    endif()
endfunction()

function(cppreference_cover_link target)
    if(NOT ENABLE_COVERAGE)
        return()
    endif()
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        target_link_options(${target} PRIVATE -fprofile-instr-generate -fcoverage-mapping)
    else()
        target_link_options(${target} PRIVATE --coverage)
    endif()
endfunction()

if(BUILD_TESTS)
    enable_testing()

    FetchContent_Declare(
        googletest
        GIT_REPOSITORY https://github.com/google/googletest.git
        GIT_TAG v1.14.0
        GIT_SHALLOW TRUE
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
        tests/file_dump_tests.cpp
        tests/http_transport_tests.cpp
        tests/cache_tests.cpp
        tests/client_budget_tests.cpp
        tests/integration_tests.cpp
        src/server/protocol.cpp
        src/server/http_transport.cpp
        # The integration suite drives the composition root over a socket, so it
        # compiles the listener and its wiring in, exactly as the executable does.
        src/server/server.cpp
    )

    target_link_libraries(cppreference-mcp-tests PRIVATE
        GTest::gtest_main
        nlohmann_json::nlohmann_json
        httplib::httplib
        cppreference_db
        cppreference_parser
        cppreference_protocol
        cppreference_config
        cppreference_cache
        cppreference_client
        # server.hpp names ThreadPool, and server.cpp is compiled in below.
        thread_pool::thread_pool
    )

    # No include directory for the configuration library, or for
    # sqlite3, or for html_md on this target: each is reached through a module or through a
    # link that keeps its headers to itself. The tests get ${CMAKE_SOURCE_DIR}/src only,
    # for the seam headers that are still headers, plus the thread_pool header the
    # composition root includes.
    target_include_directories(cppreference-mcp-tests PRIVATE
        ${CMAKE_SOURCE_DIR}/src
        ${thread_pool_SOURCE_DIR}/include
    )

    if(ENABLE_COVERAGE)
        # Every project target, not just the test binary. The layer libraries hold
        # the code the suite exercises, so instrumenting only the two seam sources
        # the test target still compiles would report the modules as never executed
        # and the coverage number would be a quiet lie.
        foreach(_target IN ITEMS
            cppreference-mcp
            cppreference-mcp-tests
            cppreference_db
            cppreference_parser
            cppreference_protocol
            cppreference_config
            cppreference_cache
            cppreference_client)
            cppreference_cover_compile(${_target})
        endforeach()
    endif()

    # Every executable that links an instrumented archive needs the runtime, not
    # just the test binary: a plain `cmake --build` under -DENABLE_COVERAGE=ON must
    # link, and the firewall target is part of the ctest run.
    cppreference_cover_link(cppreference-mcp)
    cppreference_cover_link(cppreference-mcp-tests)

    include(GoogleTest)
    gtest_discover_tests(cppreference-mcp-tests)

    # The firewall check. This target gets module links and no include directories
    # at all, so it sees the interfaces and nothing behind them: it cannot reach
    # sqlite3.h, converter.hpp, cpp-httplib, nlohmann/json.hpp or a project header,
    # and it still compiles and runs. That is the guarantee — the interfaces are
    # self-sufficient and need no third-party type completed at an import site. A
    # bare pointer to a forward-declarable C type is NOT caught: planting sqlite3*
    # in the exported SqliteDb interface left this target building, because clang
    # carries the forward declaration in the module file. See AGENTS.md, *Modules*.
    add_executable(cppreference-mcp-firewall
        tests/module_firewall.cpp
    )
    target_link_libraries(cppreference-mcp-firewall PRIVATE
        cppreference_db
        cppreference_parser
        cppreference_protocol
        cppreference_config
        cppreference_cache
        cppreference_client
    )
    # It links all six instrumented archives, so it needs the profile runtime too,
    # or `cmake --build` under coverage fails before ctest can run it.
    cppreference_cover_link(cppreference-mcp-firewall)
    add_test(NAME module_firewall COMMAND cppreference-mcp-firewall)
endif()

# The fuzz target. Its own opt-in rather than part of BUILD_TESTS: it imports
# cppreference.parser, needs no test framework, and the hunt is a separate activity
# from the suite. It is a module consumer, so it links the layer libraries the same
# way the firewall target does and gets no include directory to converter.hpp or
# gumbo with -- the bug it reports has to be reachable through the shipped interface.
if(ENABLE_FUZZING)
    enable_testing()

    # Where libFuzzer writes the input that broke something. Under the build
    # directory, so it is ignored by git with the rest of the tree rather than
    # left in the source.
    file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/fuzz-artifacts")

    # libFuzzer writes every new unit into the FIRST corpus directory it is given
    # (measured 2026-12-01: with two directories, the first grew from 6 files to 442
    # and the second did not change). So the working corpus is a scratch directory in
    # the build tree, and fuzz/seeds follows it as a read-only seed source. Pointing
    # the first argument at the source tree instead commits 68 MB of mutated HTML to
    # git status -- which is exactly what the first version of this did, and why the
    # order is written down rather than left to the reader.
    #
    # The working corpus accumulates between runs, which is the point: coverage units
    # found last week are still there today. Delete the directory to start fresh.
    set(FUZZ_WORK_CORPUS "${CMAKE_BINARY_DIR}/fuzz-corpus")
    file(MAKE_DIRECTORY "${FUZZ_WORK_CORPUS}")

    add_executable(cppreference-mcp-fuzz
        tests/fuzz_html_to_markdown.cpp
    )
    target_link_libraries(cppreference-mcp-fuzz PRIVATE
        cppreference_parser
    )
    # The driver, on top of the coverage and sanitizer flags the whole
    # configuration already carries.
    target_link_options(cppreference-mcp-fuzz PRIVATE -fsanitize=fuzzer)

    # A 30-second sweep as a test case: enough to prove the target builds, the
    # corpus loads, the instrumentation is live and nothing trivial breaks, and
    # small enough that the suite does not start getting skipped. It is a smoke
    # check, not a hunt -- a hunt is the same binary by hand with a budget in
    # minutes. See AGENTS.md, *Fuzzing the parser*.
    add_test(NAME fuzz_html_to_markdown
             COMMAND cppreference-mcp-fuzz
                     "${FUZZ_WORK_CORPUS}"
                     "${CMAKE_SOURCE_DIR}/fuzz/seeds"
                     -dict=${CMAKE_SOURCE_DIR}/fuzz/dictionary.txt
                     -artifact_prefix=${CMAKE_BINARY_DIR}/fuzz-artifacts/
                     -timeout=15
                     -max_total_time=30
                     -error_exitcode=1
             WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")

    # Leak detection on, with the driver's own watchdog thread suppressed: without
    # that, every run reports 56 bytes of libFuzzer as a leak before the code under
    # test has done anything wrong. Measured 2026-12-01: without the suppression the
    # target exits 1 on a clean corpus; with it, 45 seconds of fuzzing exit 0 and the
    # suppression is printed as used, which is how the run shows the check is live
    # rather than switched off.
    #
    # Relative paths, because the test's working directory is the source root and
    # ctest splits ENVIRONMENT on whitespace: an absolute path here breaks on the
    # space in this volume's name, and ASan then refuses the value ("expected '=' in
    # LSAN_OPTIONS") before the target runs at all. Command arguments do not need
    # this -- CTest quotes them.
    set_tests_properties(fuzz_html_to_markdown PROPERTIES
        ENVIRONMENT "ASAN_OPTIONS=detect_leaks=1;LSAN_OPTIONS=suppressions=fuzz/leak-suppressions.txt"
        TIMEOUT 180)
endif()
