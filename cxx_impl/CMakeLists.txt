cmake_minimum_required(VERSION 3.31)
project(poor_mans_anubis C CXX)

if(DISABLE_SQLITE AND DISABLE_MSQL)
    message(FATAL_ERROR "Both SQLITE and MSQL cannot be disabled!")
elseif(DISABLE_SQLITE)
    message(STATUS "DISABLE_SQLITE set")
elseif(DISABLE_MSQL)
    message(STATUS "DISABLE_MSQL set")
endif()

if(DISABLE_LIBCURL)
    message(STATUS "DISABLE_LIBCURL set")
endif()

if(NOT DISABLE_NOT_BUNDLED_NOTICE)
    message(WARNING "Note that this CMakeLists.txt builds cxx_impl NOT bundled!")
endif()

set(poor_mans_anubis_bundled_SOURCES
    $<$<NOT:$<BOOL:${DISABLE_SQLITE}>>:${CMAKE_CURRENT_SOURCE_DIR}/src/db.cc>
    $<$<NOT:$<BOOL:${DISABLE_MSQL}>>:${CMAKE_CURRENT_SOURCE_DIR}/src/db_msql.cc>
    "${CMAKE_CURRENT_SOURCE_DIR}/src/constants.cc"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/http.cc"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/helpers.cc"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/poor_mans_print.cc"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/args.cc"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/thread_pool.cc"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/thread_limit.cc"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/shutdown_handler.cc"
)

if("${CMAKE_BUILD_TYPE}" STREQUAL "")
    message(STATUS "CMAKE_BUILD_TYPE not specified, defaulting to \"Debug\".")
    set(CMAKE_BUILD_TYPE "Debug" CACHE STRING "Build type" FORCE)
else()
    message(STATUS "CMAKE_BUILD_TYPE is set to \"${CMAKE_BUILD_TYPE}\".")
endif()

# Debian-Trixie-gcc does not support "-fzero-init-padding-bits=all"
# This makes it opt-in to use it.
if(PMA_ENABLE_ADDITIONAL_COMPILE_FLAGS)
    message(STATUS "PMA_ADDITIONAL_COMPILE_FLAGS set")
    set(PMA_ADDITIONAL_COMPILE_FLAGS "-fzero-init-padding-bits=all")
else()
    message(STATUS "PMA_ADDITIONAL_COMPILE_FLAGS unset, set PMA_ENABLE_ADDITIONAL_COMPILE_FLAGS to enable")
    set(PMA_ADDITIONAL_COMPILE_FLAGS "")
endif()

add_compile_options(
$<IF:$<STREQUAL:${CMAKE_BUILD_TYPE},Debug>,-Og,-O2>
$<IF:$<STREQUAL:${CMAKE_BUILD_TYPE},Debug>,-g,-DNDEBUG>
-Wall -Wformat -Wformat=2 -Wconversion -Wimplicit-fallthrough
-Werror=format-security
-U_FORTIFY_SOURCE -D_FORTIFY_SOURCE=3
-D_GLIBCXX_ASSERTIONS
-fstrict-flex-arrays=3
-fstack-clash-protection -fstack-protector-strong
-Wl,-z,nodlopen -Wl,-z,noexecstack
-Wl,-z,relro -Wl,-z,now
-Wl,--as-needed -Wl,--no-copy-dt-needed-entries
-Wtrampolines
$<IF:$<STREQUAL:"","${PMA_ADDITIONAL_COMPILE_FLAGS}">,,${PMA_ADDITIONAL_COMPILE_FLAGS}>
-fPIE -pie
)
add_link_options(
$<IF:$<STREQUAL:${CMAKE_BUILD_TYPE},Debug>,-Og,-O2>
$<IF:$<STREQUAL:${CMAKE_BUILD_TYPE},Debug>,-g,-DNDEBUG>
-Wall -Wformat -Wformat=2 -Wconversion -Wimplicit-fallthrough
-Werror=format-security
-U_FORTIFY_SOURCE -D_FORTIFY_SOURCE=3
-D_GLIBCXX_ASSERTIONS
-fstrict-flex-arrays=3
-fstack-clash-protection -fstack-protector-strong
-Wl,-z,nodlopen -Wl,-z,noexecstack
-Wl,-z,relro -Wl,-z,now
-Wl,--as-needed -Wl,--no-copy-dt-needed-entries
-Wtrampolines
$<IF:$<STREQUAL:"","${PMA_ADDITIONAL_COMPILE_FLAGS}">,,${PMA_ADDITIONAL_COMPILE_FLAGS}>
-fPIE -pie
)

if("${CMAKE_BUILD_TYPE}" STREQUAL "Debug" OR "${CMAKE_BUILD_TYPE}" STREQUAL "DEBUG")
    add_compile_options(
        -Werror
    )
    add_link_options(
        -Werror
    )
else()
    add_compile_options(
        -fno-delete-null-pointer-checks -fno-strict-overflow
        -fno-strict-aliasing -ftrivial-auto-var-init=zero
    )
    add_link_options(
        -fno-delete-null-pointer-checks -fno-strict-overflow
        -fno-strict-aliasing -ftrivial-auto-var-init=zero
    )
endif()

find_package(blake3 REQUIRED)
find_package(openssl REQUIRED NAMES OpenSSL openssl)
find_package(PkgConfig REQUIRED)
if(NOT DISABLE_SQLITE)
    pkg_check_modules(SQLITE3 REQUIRED sqlite3)
endif()
if(NOT DISABLE_LIBCURL)
    pkg_check_modules(LIBCURL REQUIRED libcurl)
endif()

add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../challenge_impl" "${CMAKE_CURRENT_BINARY_DIR}/challenge_impl")

add_library(PMA_LIB STATIC ${poor_mans_anubis_bundled_SOURCES})
target_compile_features(PMA_LIB PUBLIC cxx_std_23)
target_include_directories(PMA_LIB PUBLIC
	"${CMAKE_CURRENT_SOURCE_DIR}/../challenge_impl/src"
	"${CMAKE_CURRENT_SOURCE_DIR}/../challenge_impl/third_party/SimpleArchiver/src"
	$<$<NOT:$<BOOL:${DISABLE_SQLITE}>>:${SQLITE3_INCLUDE_DIRS}>
	$<$<NOT:$<BOOL:${DISABLE_LIBCURL}>>:${LIBCURL_INCLUDE_DIRS}>
)

target_link_directories(PMA_LIB PUBLIC $<$<NOT:$<BOOL:${DISABLE_SQLITE}>>:${SQLITE3_LIBRARY_DIRS}> $<$<NOT:$<BOOL:${DISABLE_LIBCURL}>>:${LIBCURL_LIBRARY_DIRS}>)
target_link_libraries(PMA_LIB PUBLIC BLAKE3::blake3 $<$<NOT:$<BOOL:${DISABLE_SQLITE}>>:${SQLITE3_LIBRARIES}> $<$<NOT:$<BOOL:${DISABLE_LIBCURL}>>:${LIBCURL_LIBRARIES}> OpenSSL::Crypto PMA_Challenge)
target_compile_definitions(PMA_LIB PRIVATE
    $<$<BOOL:${DISABLE_SQLITE}>:COM_SEODISPARATE_DISABLE_SQLITE>
    $<$<BOOL:${DISABLE_MSQL}>:COM_SEODISPARATE_DISABLE_MSQL>
    $<$<BOOL:${DISABLE_LIBCURL}>:COM_SEODISPARATE_DISABLE_LIBCURL>
)

add_executable(poor_mans_anubis
    "${CMAKE_CURRENT_SOURCE_DIR}/src/main.cc"
)
target_compile_features(poor_mans_anubis PUBLIC cxx_std_23)
target_include_directories(poor_mans_anubis PUBLIC
	"${CMAKE_CURRENT_SOURCE_DIR}/../challenge_impl/src"
	"${CMAKE_CURRENT_SOURCE_DIR}/../challenge_impl/third_party/SimpleArchiver/src"
    $<$<NOT:$<BOOL:${DISABLE_SQLITE}>>:${SQLITE3_INCLUDE_DIRS}>
	$<$<NOT:$<BOOL:${DISABLE_LIBCURL}>>:${LIBCURL_INCLUDE_DIRS}>
)
target_link_directories(poor_mans_anubis PUBLIC $<$<NOT:$<BOOL:${DISABLE_SQLITE}>>:${SQLITE3_LIBRARY_DIRS}> $<$<NOT:$<BOOL:${DISABLE_LIBCURL}>>:${LIBCURL_LIBRARY_DIRS}>)
target_link_libraries(poor_mans_anubis PMA_LIB BLAKE3::blake3 $<$<NOT:$<BOOL:${DISABLE_SQLITE}>>:${SQLITE3_LIBRARIES}> $<$<NOT:$<BOOL:${DISABLE_LIBCURL}>>:${LIBCURL_LIBRARIES}> OpenSSL::Crypto)
target_compile_definitions(poor_mans_anubis PRIVATE
    $<$<BOOL:${DISABLE_SQLITE}>:COM_SEODISPARATE_DISABLE_SQLITE>
    $<$<BOOL:${DISABLE_MSQL}>:COM_SEODISPARATE_DISABLE_MSQL>
    $<$<BOOL:${DISABLE_LIBCURL}>:COM_SEODISPARATE_DISABLE_LIBCURL>
)

add_executable(unittest
    "${CMAKE_CURRENT_SOURCE_DIR}/src/test.cc"
)
target_compile_features(unittest PUBLIC cxx_std_23)
target_include_directories(unittest PUBLIC
	"${CMAKE_CURRENT_SOURCE_DIR}/../challenge_impl/src"
	"${CMAKE_CURRENT_SOURCE_DIR}/../challenge_impl/third_party/SimpleArchiver/src"
	$<$<NOT:$<BOOL:${DISABLE_SQLITE}>>:${SQLITE3_INCLUDE_DIRS}>
	$<$<NOT:$<BOOL:${DISABLE_LIBCURL}>>:${LIBCURL_INCLUDE_DIRS}>
)
target_link_directories(unittest PUBLIC $<$<NOT:$<BOOL:${DISABLE_SQLITE}>>:${SQLITE3_LIBRARY_DIRS}>)
target_link_libraries(unittest PMA_LIB BLAKE3::blake3 $<$<NOT:$<BOOL:${DISABLE_SQLITE}>>:${SQLITE3_LIBRARIES}> OpenSSL::Crypto)
target_compile_definitions(unittest PRIVATE
    $<$<BOOL:${DISABLE_SQLITE}>:COM_SEODISPARATE_DISABLE_SQLITE>
    $<$<BOOL:${DISABLE_MSQL}>:COM_SEODISPARATE_DISABLE_MSQL>
    $<$<BOOL:${DISABLE_LIBCURL}>:COM_SEODISPARATE_DISABLE_LIBCURL>
)

add_executable(debug_serve
    "${CMAKE_CURRENT_SOURCE_DIR}/debug/test_serve.cc"
)
target_compile_features(debug_serve PUBLIC cxx_std_23)
target_include_directories(debug_serve PUBLIC
	"${CMAKE_CURRENT_SOURCE_DIR}/../challenge_impl/src"
	"${CMAKE_CURRENT_SOURCE_DIR}/../challenge_impl/third_party/SimpleArchiver/src"
	$<$<NOT:$<BOOL:${DISABLE_SQLITE}>>:${SQLITE3_INCLUDE_DIRS}>
)
target_link_directories(debug_serve PUBLIC $<$<NOT:$<BOOL:${DISABLE_SQLITE}>>:${SQLITE3_LIBRARY_DIRS}>)
target_link_libraries(debug_serve PMA_LIB BLAKE3::blake3 $<$<NOT:$<BOOL:${DISABLE_SQLITE}>>:${SQLITE3_LIBRARIES}> OpenSSL::Crypto)
target_compile_definitions(debug_serve PRIVATE
    $<$<BOOL:${DISABLE_SQLITE}>:COM_SEODISPARATE_DISABLE_SQLITE>
    $<$<BOOL:${DISABLE_MSQL}>:COM_SEODISPARATE_DISABLE_MSQL>
    $<$<BOOL:${DISABLE_LIBCURL}>:COM_SEODISPARATE_DISABLE_LIBCURL>
)

add_executable(debug_client
    "${CMAKE_CURRENT_SOURCE_DIR}/debug/test_client.cc"
)
target_compile_features(debug_client PUBLIC cxx_std_23)
target_include_directories(debug_client PUBLIC
	"${CMAKE_CURRENT_SOURCE_DIR}/../challenge_impl/src"
	"${CMAKE_CURRENT_SOURCE_DIR}/../challenge_impl/third_party/SimpleArchiver/src"
	$<$<NOT:$<BOOL:${DISABLE_SQLITE}>>:${SQLITE3_INCLUDE_DIRS}>
)
target_link_directories(debug_client PUBLIC $<$<NOT:$<BOOL:${DISABLE_SQLITE}>>:${SQLITE3_LIBRARY_DIRS}>)
target_link_libraries(debug_client PMA_LIB BLAKE3::blake3 $<$<NOT:$<BOOL:${DISABLE_SQLITE}>>:${SQLITE3_LIBRARIES}> OpenSSL::Crypto)
target_compile_definitions(debug_client PRIVATE
    $<$<BOOL:${DISABLE_SQLITE}>:COM_SEODISPARATE_DISABLE_SQLITE>
    $<$<BOOL:${DISABLE_MSQL}>:COM_SEODISPARATE_DISABLE_MSQL>
    $<$<BOOL:${DISABLE_LIBCURL}>:COM_SEODISPARATE_DISABLE_LIBCURL>
)

if(INCLUDE_BUNDLED_DB_MSQL_CAPI)
    set(DISABLE_BUNDLED_NOTICE ON)
    set(DISABLE_BUILD_VAR_SET_MSG ON)
    add_subdirectory(bundled EXCLUDE_FROM_ALL)
else()
    message(STATUS "To enable building libdb_msql_capi.a from this CMakeLists.txt, set \"INCLUDE_BUNDLED_DB_MSQL_CAPI\"")
endif()

find_program(GIT_BINARY NAMES git)
find_program(SH_BINARY NAMES sh)
find_program(ECHO_BINARY NAMES echo)
find_program(ENV_BINARY NAMES env)
find_program(SED_BINARY NAMES sed)

if(GIT_BINARY AND SH_BINARY AND ECHO_BINARY AND ENV_BINARY AND SED_BINARY)
    message(STATUS "git_version.h enabled")
    add_custom_target(GitVersion
        COMMAND sh -c "echo -n \"#define COM_SEODISPARATE_POOR_MANS_ANUBIS_GIT_VERSION_STRING \\\"\" > ${CMAKE_CURRENT_BINARY_DIR}/git_version.h"
        COMMAND sh -c "env GIT_DIR=\"${CMAKE_CURRENT_SOURCE_DIR}/../.git\" git describe --tags --long 2>/dev/null >> ${CMAKE_CURRENT_BINARY_DIR}/git_version.h || echo \"(no version)\" >> ${CMAKE_CURRENT_BINARY_DIR}/git_version.h"
        COMMAND sed -i -e "1s/$/\\\"/" "${CMAKE_CURRENT_BINARY_DIR}/git_version.h"
        BYPRODUCTS "${CMAKE_CURRENT_BINARY_DIR}/git_version.h"
        VERBATIM
    )
    set_source_files_properties("${CMAKE_CURRENT_SOURCE_DIR}/src/args.cc"
        PROPERTIES
            COMPILE_OPTIONS "--include=${CMAKE_CURRENT_BINARY_DIR}/git_version.h"
            OBJECT_DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/git_version.h"
    )
else()
    message(STATUS "git_version.h disabled")
endif()
