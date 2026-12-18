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

if(NOT DISABLE_BUNDLED_NOTICE)
    message(WARNING "Note that this CMakeLists.txt builds cxx_impl BUNDLED!")
endif()

set(SQLITE_VERSION "3.55.0")
set(SQLITE_VERSION_NUMBER "3550000")
set(SQLITE_DOWNLOAD_URL "https://sqlite.org/2026/sqlite-autoconf-${SQLITE_VERSION_NUMBER}.tar.gz")

set(BLAKE3_VERSION "1.8.9")
set(BLAKE3_DOWNLOAD_URL "https://github.com/BLAKE3-team/BLAKE3/archive/refs/tags/${BLAKE3_VERSION}.tar.gz")

set(NGHTTP2_VERSION "1.71.0")
set(NGHTTP2_DOWNLOAD_URL "https://github.com/nghttp2/nghttp2/releases/download/v${NGHTTP2_VERSION}/nghttp2-${NGHTTP2_VERSION}.tar.xz")

set(LIBUNISTRING_VERSION "1.5")
set(LIBUNISTRING_DOWNLOAD_URL "https://mirrors.ocf.berkeley.edu/gnu/libunistring/libunistring-${LIBUNISTRING_VERSION}.tar.xz")

set(LIBIDN2_VERSION "2.3.8")
set(LIBIDN2_DOWNLOAD_URL "https://mirrors.ocf.berkeley.edu/gnu/libidn/libidn2-${LIBIDN2_VERSION}.tar.gz")

set(ZLIB_VERSION "1.4")
set(ZLIB_DOWNLOAD_URL "https://github.com/madler/zlib/releases/download/v${ZLIB_VERSION}/zlib-${ZLIB_VERSION}.tar.xz")

set(XZ_VERSION "5.8.5")
set(XZ_DOWNLOAD_URL "https://github.com/tukaani-project/xz/archive/refs/tags/v${XZ_VERSION}.tar.gz")

set(LZ4_VERSION "1.11.1")
set(LZ4_DOWNLOAD_URL "https://github.com/lz4/lz4/archive/refs/tags/v${LZ4_VERSION}.tar.gz")

set(ZSTD_VERSION "1.6.0")
set(ZSTD_DOWNLOAD_URL "https://github.com/facebook/zstd/releases/download/v${ZSTD_VERSION}/zstd-${ZSTD_VERSION}.tar.zst")

set(BROTLI_VERSION "1.2.1")
set(BROTLI_DOWNLOAD_URL "https://github.com/google/brotli/archive/refs/tags/v${BROTLI_VERSION}.tar.gz")

set(OPENSSL_VERSION "4.1.1")
set(OPENSSL_DOWNLOAD_URL "https://github.com/openssl/openssl/archive/refs/tags/openssl-${OPENSSL_VERSION}.tar.gz")

set(CURL_VERSION "8.24.0")
set(CURL_TAG "curl-8_24_0")
set(CURL_DOWNLOAD_URL "https://github.com/curl/curl/releases/download/${CURL_TAG}/curl-${CURL_VERSION}.tar.xz")

if(NOT DEFINED BUILD_CC)
    if("$ENV{CC}" STREQUAL "")
        set(BUILD_CC "/usr/bin/gcc")
        if(NOT DISABLE_BUILD_VAR_SET_MSG)
            message(WARNING "Defaulting BUILD_CC to /usr/bin/gcc")
        endif()
    else()
        set(BUILD_CC "$ENV{CC}")
        if(NOT DISABLE_BUILD_VAR_SET_MSG)
            message(STATUS "Set BUILD_CC to ${BUILD_CC}")
        endif()
    endif()
endif()

if(NOT DEFINED BUILD_CXX)
    if("$ENV{CXX}" STREQUAL "")
        set(BUILD_CXX "/usr/bin/g++")
        if(NOT DISABLE_BUILD_VAR_SET_MSG)
            message(WARNING "Defaulting BUILD_CXX to /usr/bin/g++")
        endif()
    else()
        set(BUILD_CXX "$ENV{CXX}")
        if(NOT DISABLE_BUILD_VAR_SET_MSG)
            message(STATUS "Set BUILD_CXX to ${BUILD_CXX}")
        endif()
    endif()
endif()

if(NOT DEFINED BUILD_AR)
    if("$ENV{AR}" STREQUAL "")
        set(BUILD_AR "/usr/bin/ar")
        if(NOT DISABLE_BUILD_VAR_SET_MSG)
            message(WARNING "Defaulting BUILD_AR to /usr/bin/ar")
        endif()
    else()
        set(BUILD_AR "$ENV{AR}")
        if(NOT DISABLE_BUILD_VAR_SET_MSG)
            message(STATUS "Set BUILD_AR to ${BUILD_AR}")
        endif()
    endif()
endif()

if(NOT DEFINED BUILD_RANLIB)
    if("$ENV{RANLIB}" STREQUAL "")
        set(BUILD_RANLIB "/usr/bin/ranlib")
        if(NOT DISABLE_BUILD_VAR_SET_MSG)
            message(WARNING "Defaulting BUILD_RANLIB to /usr/bin/ranlib")
        endif()
    else()
        set(BUILD_RANLIB "$ENV{RANLIB}")
        if(NOT DISABLE_BUILD_VAR_SET_MSG)
            message(STATUS "Set BUILD_RANLIB to ${BUILD_RANLIB}")
        endif()
    endif()
endif()

if(NOT DEFINED BUILD_LD)
    if("$ENV{LD}" STREQUAL "")
        set(BUILD_LD "/usr/bin/ld")
        if(NOT DISABLE_BUILD_VAR_SET_MSG)
            message(WARNING "Defaulting BUILD_LD to /usr/bin/ld")
        endif()
    else()
        set(BUILD_LD "$ENV{LD}")
        if(NOT DISABLE_BUILD_VAR_SET_MSG)
            message(STATUS "Set BUILD_LD to ${BUILD_LD}")
        endif()
    endif()
endif()

# System we are building on
if(NOT DEFINED BUILD_TRIPLE)
    if("$ENV{BUILD_TRIPLE}" STREQUAL "")
        set(BUILD_TRIPLE "x86_64-pc-linux-gnu")
        if(NOT DISABLE_BUILD_VAR_SET_MSG)
            message(WARNING "Defaulting BUILD_TRIPLE to x86_64-pc-linux-gnu")
        endif()
    else()
        set(BUILD_TRIPLE "$ENV{BUILD_TRIPLE}")
        if(NOT DISABLE_BUILD_VAR_SET_MSG)
            message(STATUS "Set BUILD_TRIPLE to ${BUILD_TRIPLE}")
        endif()
    endif()
endif()

# System we are building for
if(NOT DEFINED TARGET_TRIPLE)
    if("$ENV{TARGET_TRIPLE}" STREQUAL "")
        set(TARGET_TRIPLE "x86_64-pc-linux-gnu")
        if(NOT DISABLE_BUILD_VAR_SET_MSG)
            message(WARNING "Defaulting TARGET_TRIPLE to x86_64-pc-linux-gnu")
        endif()
    else()
        set(TARGET_TRIPLE "$ENV{TARGET_TRIPLE}")
        if(NOT DISABLE_BUILD_VAR_SET_MSG)
            message(STATUS "Set TARGET_TRIPLE to ${TARGET_TRIPLE}")
        endif()
    endif()
endif()

# Note that aarch64 linux is typically: aarch64-linux-gnu

if(NOT DEFINED TARGET_ARCH)
    if("$ENV{TARGET_ARCH}" STREQUAL "")
        set(TARGET_ARCH "x86_64")
        if(NOT DISABLE_BUILD_VAR_SET_MSG)
            message(WARNING "Defaulting TARGET_ARCH to x86_64")
        endif()
    else()
        set(TARGET_ARCH "$ENV{TARGET_ARCH}")
        if(NOT DISABLE_BUILD_VAR_SET_MSG)
            message(STATUS "Set TARGET_ARCH to ${TARGET_ARCH}")
        endif()
    endif()
endif()

if("${CMAKE_BUILD_TYPE}" STREQUAL "")
    message(STATUS "CMAKE_BUILD_TYPE not specified, defaulting to \"Debug\".")
    set(CMAKE_BUILD_TYPE "Debug" CACHE STRING "Build type" FORCE)
else()
    message(STATUS "CMAKE_BUILD_TYPE is set to \"${CMAKE_BUILD_TYPE}\".")
endif()

set(poor_mans_anubis_bundled_SOURCES
    $<$<NOT:$<BOOL:${DISABLE_SQLITE}>>:${CMAKE_CURRENT_SOURCE_DIR}/../src/db.cc>
    $<$<NOT:$<BOOL:${DISABLE_MSQL}>>:${CMAKE_CURRENT_SOURCE_DIR}/../src/db_msql.cc>
    "${CMAKE_CURRENT_SOURCE_DIR}/../src/constants.cc"
    "${CMAKE_CURRENT_SOURCE_DIR}/../src/http.cc"
    "${CMAKE_CURRENT_SOURCE_DIR}/../src/helpers.cc"
    "${CMAKE_CURRENT_SOURCE_DIR}/../src/poor_mans_print.cc"
    "${CMAKE_CURRENT_SOURCE_DIR}/../src/args.cc"
    "${CMAKE_CURRENT_SOURCE_DIR}/../src/thread_pool.cc"
    "${CMAKE_CURRENT_SOURCE_DIR}/../src/thread_limit.cc"
    "${CMAKE_CURRENT_SOURCE_DIR}/../src/shutdown_handler.cc"
)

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

include_directories("${CMAKE_CURRENT_BINARY_DIR}/bundled_out/include")
link_directories("${CMAKE_CURRENT_BINARY_DIR}/bundled_out/lib")

set_property(DIRECTORY PROPERTY ADDITIONAL_CLEAN_FILES "${CMAKE_CURRENT_BINARY_DIR}/bundled_build;${CMAKE_CURRENT_BINARY_DIR}/bundled_out")

add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/bundled_build/sqlite/sqlite-autoconf-${SQLITE_VERSION_NUMBER}/"
    COMMAND mkdir -p "${CMAKE_CURRENT_SOURCE_DIR}/download_cache"
    COMMAND test -e "${CMAKE_CURRENT_SOURCE_DIR}/download_cache/sqlite-autoconf-${SQLITE_VERSION_NUMBER}.tar.gz" || curl -o "${CMAKE_CURRENT_SOURCE_DIR}/download_cache/sqlite-autoconf-${SQLITE_VERSION_NUMBER}.tar.gz" -L "${SQLITE_DOWNLOAD_URL}"
    COMMAND cd "${CMAKE_CURRENT_SOURCE_DIR}" && sha256sum -c "SHA256SUM_sqlite-${SQLITE_VERSION}.txt"
    COMMAND mkdir -p "${CMAKE_CURRENT_BINARY_DIR}/bundled_build/sqlite"
    COMMAND tar -xf "${CMAKE_CURRENT_SOURCE_DIR}/download_cache/sqlite-autoconf-${SQLITE_VERSION_NUMBER}.tar.gz" -C "${CMAKE_CURRENT_BINARY_DIR}/bundled_build/sqlite"
    VERBATIM
)
add_custom_target(SQLITE3_BINARY_DIR DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/bundled_build/sqlite/sqlite-autoconf-${SQLITE_VERSION_NUMBER}/")

add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/bundled_out/include/sqlite3.h"
    COMMAND install -D -m444 "${CMAKE_CURRENT_BINARY_DIR}/bundled_build/sqlite/sqlite-autoconf-${SQLITE_VERSION_NUMBER}/sqlite3.h" "${CMAKE_CURRENT_BINARY_DIR}/bundled_out/include/sqlite3.h"
    VERBATIM
)
add_custom_target(SQLITE3_HEADER DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/bundled_out/include/sqlite3.h")
add_dependencies(SQLITE3_HEADER SQLITE3_BINARY_DIR)

add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/bundled_out/lib/libsqlite3.a"
    COMMAND cd "${CMAKE_CURRENT_BINARY_DIR}/bundled_build/sqlite/sqlite-autoconf-${SQLITE_VERSION_NUMBER}" && CC=${BUILD_CC} CXX=${BUILD_CXX} AR=${BUILD_AR} RANLIB=${BUILD_RANLIB} LD=${BUILD_LD} ./configure --disable-shared && make libsqlite3.a
    COMMAND install -D -m444 "${CMAKE_CURRENT_BINARY_DIR}/bundled_build/sqlite/sqlite-autoconf-${SQLITE_VERSION_NUMBER}/libsqlite3.a" "${CMAKE_CURRENT_BINARY_DIR}/bundled_out/lib/libsqlite3.a"
    VERBATIM
)
add_custom_target(SQLITE3_LIB DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/bundled_out/lib/libsqlite3.a")
add_dependencies(SQLITE3_LIB SQLITE3_BINARY_DIR)

add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/bundled_out/lib/libblake3.a"
    COMMAND mkdir -p "${CMAKE_CURRENT_SOURCE_DIR}/download_cache"
    COMMAND test -e "${CMAKE_CURRENT_SOURCE_DIR}/download_cache/blake3_${BLAKE3_VERSION}.tar.gz" || curl -o "${CMAKE_CURRENT_SOURCE_DIR}/download_cache/blake3_${BLAKE3_VERSION}.tar.gz" -L "${BLAKE3_DOWNLOAD_URL}"
    COMMAND cd "${CMAKE_CURRENT_SOURCE_DIR}" && sha256sum -c "SHA256SUM_blake3_${BLAKE3_VERSION}.tar.gz.txt"
    COMMAND mkdir -p "${CMAKE_CURRENT_BINARY_DIR}/bundled_build/blake3"
    COMMAND tar -xf "${CMAKE_CURRENT_SOURCE_DIR}/download_cache/blake3_${BLAKE3_VERSION}.tar.gz" -C "${CMAKE_CURRENT_BINARY_DIR}/bundled_build/blake3"
    COMMAND env CC=${BUILD_CC} CXX=${BUILD_CXX} AR=${BUILD_AR} RANLIB=${BUILD_RANLIB} LD=${BUILD_LD} cmake -S "${CMAKE_CURRENT_BINARY_DIR}/bundled_build/blake3/BLAKE3-${BLAKE3_VERSION}/c" -B "${CMAKE_CURRENT_BINARY_DIR}/bundled_build/blake3/build" -DCMAKE_BUILD_TYPE=Release -DCMAKE_SYSTEM_PROCESSOR=${TARGET_ARCH} -DCMAKE_C_COMPILER_TARGET=${TARGET_ARCH} -DCMAKE_CXX_COMPILER_TARGET=${TARGET_ARCH} "$<$<STREQUAL:aarch64,${TARGET_ARCH}>:-DBLAKE3_SIMD_TYPE=neon-intrinsics>"
    COMMAND make -C "${CMAKE_CURRENT_BINARY_DIR}/bundled_build/blake3/build"
    COMMAND install -D -m444 "${CMAKE_CURRENT_BINARY_DIR}/bundled_build/blake3/build/libblake3.a" "${CMAKE_CURRENT_BINARY_DIR}/bundled_out/lib/libblake3.a"
    COMMAND install -D -m444 "${CMAKE_CURRENT_BINARY_DIR}/bundled_build/blake3/BLAKE3-${BLAKE3_VERSION}/c/blake3.h" "${CMAKE_CURRENT_BINARY_DIR}/bundled_out/include/blake3.h"
    VERBATIM
)
add_custom_target(BLAKE3_LIB DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/bundled_out/lib/libblake3.a")

add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/bundled_out/lib/libnghttp2.a"
    COMMAND mkdir -p "${CMAKE_CURRENT_SOURCE_DIR}/download_cache"
    COMMAND test -e "${CMAKE_CURRENT_SOURCE_DIR}/download_cache/nghttp2-${NGHTTP2_VERSION}.tar.xz" || curl -o "${CMAKE_CURRENT_SOURCE_DIR}/download_cache/nghttp2-${NGHTTP2_VERSION}.tar.xz" -L "${NGHTTP2_DOWNLOAD_URL}"
    COMMAND cd "${CMAKE_CURRENT_SOURCE_DIR}" && sha256sum -c "SHA256SUM_nghttp2-${NGHTTP2_VERSION}.tar.xz.txt"
    COMMAND mkdir -p "${CMAKE_CURRENT_BINARY_DIR}/bundled_build/nghttp2"
    COMMAND tar -xf "${CMAKE_CURRENT_SOURCE_DIR}/download_cache/nghttp2-${NGHTTP2_VERSION}.tar.xz" -C "${CMAKE_CURRENT_BINARY_DIR}/bundled_build/nghttp2"
    COMMAND cd "${CMAKE_CURRENT_BINARY_DIR}/bundled_build/nghttp2/nghttp2-${NGHTTP2_VERSION}" && CC=${BUILD_CC} CXX=${BUILD_CXX} AR=${BUILD_AR} RANLIB=${BUILD_RANLIB} LD=${BUILD_LD} ./configure --build=${BUILD_TRIPLE} --host=${TARGET_TRIPLE} --disable-examples --disable-python-bindings --enable-lib-only
    COMMAND make -C "${CMAKE_CURRENT_BINARY_DIR}/bundled_build/nghttp2/nghttp2-${NGHTTP2_VERSION}"
    COMMAND install -D -m444 "${CMAKE_CURRENT_BINARY_DIR}/bundled_build/nghttp2/nghttp2-${NGHTTP2_VERSION}/lib/.libs/libnghttp2.a" "${CMAKE_CURRENT_BINARY_DIR}/bundled_out/lib/libnghttp2.a"
    COMMAND mkdir -p "${CMAKE_CURRENT_BINARY_DIR}/bundled_out/include/nghttp2"
    COMMAND find "${CMAKE_CURRENT_BINARY_DIR}/bundled_build/nghttp2/nghttp2-${NGHTTP2_VERSION}/lib/includes/nghttp2" -regex .*\.h$ -execdir install -D -m444 {} "${CMAKE_CURRENT_BINARY_DIR}/bundled_out/include/nghttp2/{}" ";"
    VERBATIM
)
add_custom_target(NGHTTP2_LIB DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/bundled_out/lib/libnghttp2.a")

add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/bundled_out/lib/libunistring.a"
    COMMAND mkdir -p "${CMAKE_CURRENT_SOURCE_DIR}/download_cache"
    COMMAND test -e "${CMAKE_CURRENT_SOURCE_DIR}/download_cache/libunistring-${LIBUNISTRING_VERSION}.tar.xz" || curl -o "${CMAKE_CURRENT_SOURCE_DIR}/download_cache/libunistring-${LIBUNISTRING_VERSION}.tar.xz" -L "${LIBUNISTRING_DOWNLOAD_URL}"
    COMMAND cd "${CMAKE_CURRENT_SOURCE_DIR}" && sha256sum -c "SHA256SUM_libunistring-${LIBUNISTRING_VERSION}.tar.xz.txt"
    COMMAND mkdir -p "${CMAKE_CURRENT_BINARY_DIR}/bundled_build/libunistring"
    COMMAND tar -xf "${CMAKE_CURRENT_SOURCE_DIR}/download_cache/libunistring-${LIBUNISTRING_VERSION}.tar.xz" -C "${CMAKE_CURRENT_BINARY_DIR}/bundled_build/libunistring"
    COMMAND cd "${CMAKE_CURRENT_BINARY_DIR}/bundled_build/libunistring/libunistring-${LIBUNISTRING_VERSION}" && CC=${BUILD_CC} CXX=${BUILD_CXX} AR=${BUILD_AR} RANLIB=${BUILD_RANLIB} LD=${BUILD_LD} ./configure --build=${BUILD_TRIPLE} --host=${TARGET_TRIPLE} --enable-static --disable-shared --prefix=/usr
    COMMAND make -C "${CMAKE_CURRENT_BINARY_DIR}/bundled_build/libunistring/libunistring-${LIBUNISTRING_VERSION}"
    COMMAND make -C "${CMAKE_CURRENT_BINARY_DIR}/bundled_build/libunistring/libunistring-${LIBUNISTRING_VERSION}" DESTDIR=${CMAKE_CURRENT_BINARY_DIR}/bundled_build/libunistring/INSTALL_OUT install
    COMMAND install -D -m444 "${CMAKE_CURRENT_BINARY_DIR}/bundled_build/libunistring/INSTALL_OUT/usr/lib/libunistring.a" "${CMAKE_CURRENT_BINARY_DIR}/bundled_out/lib/libunistring.a"
    COMMAND cd "${CMAKE_CURRENT_BINARY_DIR}/bundled_build/libunistring/INSTALL_OUT/usr/include" && find . -regex .*\.h$ -exec install -D -m444 {} "${CMAKE_CURRENT_BINARY_DIR}/bundled_out/include/{}" ";"
    VERBATIM
)
add_custom_target(LIBUNISTRING_LIB DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/bundled_out/lib/libunistring.a")

add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/bundled_out/lib/libidn2.a"
    COMMAND mkdir -p "${CMAKE_CURRENT_SOURCE_DIR}/download_cache"
    COMMAND test -e "${CMAKE_CURRENT_SOURCE_DIR}/download_cache/libidn2-${LIBIDN2_VERSION}.tar.gz" || curl -o "${CMAKE_CURRENT_SOURCE_DIR}/download_cache/libidn2-${LIBIDN2_VERSION}.tar.gz" -L "${LIBIDN2_DOWNLOAD_URL}"
    COMMAND cd "${CMAKE_CURRENT_SOURCE_DIR}" && sha256sum -c SHA256SUM_idn2-${LIBIDN2_VERSION}.tar.gz.txt
    COMMAND mkdir -p "${CMAKE_CURRENT_BINARY_DIR}/bundled_build/libidn2"
    COMMAND tar -xf "${CMAKE_CURRENT_SOURCE_DIR}/download_cache/libidn2-${LIBIDN2_VERSION}.tar.gz" -C "${CMAKE_CURRENT_BINARY_DIR}/bundled_build/libidn2"
    COMMAND cd "${CMAKE_CURRENT_BINARY_DIR}/bundled_build/libidn2/libidn2-${LIBIDN2_VERSION}" && CC=${BUILD_CC} CXX=${BUILD_CXX} AR=${BUILD_AR} RANLIB=${BUILD_RANLIB} LD=${BUILD_LD} ./configure --build=${BUILD_TRIPLE} --host=${TARGET_TRIPLE} --enable-static --disable-shared --with-unistring-prefix="${CMAKE_CURRENT_BINARY_DIR}/bundled_out"
    COMMAND make -C "${CMAKE_CURRENT_BINARY_DIR}/bundled_build/libidn2/libidn2-${LIBIDN2_VERSION}"
    COMMAND install -D -m444 "${CMAKE_CURRENT_BINARY_DIR}/bundled_build/libidn2/libidn2-${LIBIDN2_VERSION}/lib/.libs/libidn2.a" "${CMAKE_CURRENT_BINARY_DIR}/bundled_out/lib/libidn2.a"
    COMMAND install -D -m444 "${CMAKE_CURRENT_BINARY_DIR}/bundled_build/libidn2/libidn2-${LIBIDN2_VERSION}/lib/idn2.h" "${CMAKE_CURRENT_BINARY_DIR}/bundled_out/include/idn2.h"
    VERBATIM
)
add_custom_target(LIBIDN2_LIB DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/bundled_out/lib/libidn2.a")
add_dependencies(LIBIDN2_LIB LIBUNISTRING_LIB)

add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/bundled_out/lib/libz.a"
    COMMAND mkdir -p "${CMAKE_CURRENT_SOURCE_DIR}/download_cache"
    COMMAND test -e "${CMAKE_CURRENT_SOURCE_DIR}/download_cache/zlib-${ZLIB_VERSION}.tar.xz" || curl -o "${CMAKE_CURRENT_SOURCE_DIR}/download_cache/zlib-${ZLIB_VERSION}.tar.xz" -L "${ZLIB_DOWNLOAD_URL}"
    COMMAND cd "${CMAKE_CURRENT_SOURCE_DIR}" && sha256sum -c "SHA256SUM_zlib-${ZLIB_VERSION}.tar.xz.txt"
    COMMAND mkdir -p "${CMAKE_CURRENT_BINARY_DIR}/bundled_build/zlib"
    COMMAND tar -xf "${CMAKE_CURRENT_SOURCE_DIR}/download_cache/zlib-${ZLIB_VERSION}.tar.xz" -C "${CMAKE_CURRENT_BINARY_DIR}/bundled_build/zlib"
    COMMAND cd "${CMAKE_CURRENT_BINARY_DIR}/bundled_build/zlib/zlib-${ZLIB_VERSION}" && CC=${BUILD_CC} CXX=${BUILD_CXX} AR=${BUILD_AR} RANLIB=${BUILD_RANLIB} LD=${BUILD_LD} ./configure --prefix=/usr --static
    COMMAND make -C "${CMAKE_CURRENT_BINARY_DIR}/bundled_build/zlib/zlib-${ZLIB_VERSION}"
    COMMAND make -C "${CMAKE_CURRENT_BINARY_DIR}/bundled_build/zlib/zlib-${ZLIB_VERSION}" DESTDIR=${CMAKE_CURRENT_BINARY_DIR}/bundled_build/zlib/INSTALL_OUT install
    COMMAND install -D -m444 "${CMAKE_CURRENT_BINARY_DIR}/bundled_build/zlib/INSTALL_OUT/usr/lib/libz.a" "${CMAKE_CURRENT_BINARY_DIR}/bundled_out/lib/libz.a"
    COMMAND cd "${CMAKE_CURRENT_BINARY_DIR}/bundled_build/zlib/INSTALL_OUT/usr/include" && find . -regex .*\.h$ -exec install -D -m444 {} "${CMAKE_CURRENT_BINARY_DIR}/bundled_out/include/{}" ";"
    VERBATIM
)
add_custom_target(LIBZ_LIB DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/bundled_out/lib/libz.a")

add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/bundled_out/lib/liblzma.a"
    COMMAND mkdir -p "${CMAKE_CURRENT_SOURCE_DIR}/download_cache"
    COMMAND test -e "${CMAKE_CURRENT_SOURCE_DIR}/download_cache/xz_v${XZ_VERSION}.tar.gz" || curl -o "${CMAKE_CURRENT_SOURCE_DIR}/download_cache/xz_v${XZ_VERSION}.tar.gz" -L "${XZ_DOWNLOAD_URL}"
    COMMAND cd "${CMAKE_CURRENT_SOURCE_DIR}" && sha256sum -c "SHA256SUM_xz_v${XZ_VERSION}.tar.gz.txt"
    COMMAND mkdir -p "${CMAKE_CURRENT_BINARY_DIR}/bundled_build/xz_lzma"
    COMMAND tar -xf "${CMAKE_CURRENT_SOURCE_DIR}/download_cache/xz_v${XZ_VERSION}.tar.gz" -C "${CMAKE_CURRENT_BINARY_DIR}/bundled_build/xz_lzma"
    COMMAND cd "${CMAKE_CURRENT_BINARY_DIR}/bundled_build/xz_lzma/xz-${XZ_VERSION}" && ./autogen.sh --no-po4a && CC=${BUILD_CC} CXX=${BUILD_CXX} AR=${BUILD_AR} RANLIB=${BUILD_RANLIB} LD=${BUILD_LD} ./configure --prefix=/usr --disable-rpath --disable-doxygen --build=${BUILD_TRIPLE} --host=${TARGET_TRIPLE} --disable-shared --enable-static
    COMMAND make -C "${CMAKE_CURRENT_BINARY_DIR}/bundled_build/xz_lzma/xz-${XZ_VERSION}"
    COMMAND install -D -m444 "${CMAKE_CURRENT_BINARY_DIR}/bundled_build/xz_lzma/xz-${XZ_VERSION}/src/liblzma/.libs/liblzma.a" "${CMAKE_CURRENT_BINARY_DIR}/bundled_out/lib/liblzma.a"
    COMMAND cd "${CMAKE_CURRENT_BINARY_DIR}/bundled_build/xz_lzma/xz-${XZ_VERSION}/src/liblzma/api" && find . -regex .*\.h$ -exec install -D -m444 {} "${CMAKE_CURRENT_BINARY_DIR}/bundled_out/include/{}" ";"
    VERBATIM
)
add_custom_target(LIBLZMA_LIB DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/bundled_out/lib/liblzma.a")

add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/bundled_out/lib/liblz4.a"
    COMMAND mkdir -p "${CMAKE_CURRENT_SOURCE_DIR}/download_cache"
    COMMAND test -e "${CMAKE_CURRENT_SOURCE_DIR}/download_cache/lz4_v${LZ4_VERSION}.tar.gz" || curl -o "${CMAKE_CURRENT_SOURCE_DIR}/download_cache/lz4_v${LZ4_VERSION}.tar.gz" -L "${LZ4_DOWNLOAD_URL}"
    COMMAND cd "${CMAKE_CURRENT_SOURCE_DIR}" && sha256sum -c "SHA256SUM_lz4_v${LZ4_VERSION}.tar.gz.txt"
    COMMAND mkdir -p "${CMAKE_CURRENT_BINARY_DIR}/bundled_build/lz4"
    COMMAND tar -xf "${CMAKE_CURRENT_SOURCE_DIR}/download_cache/lz4_v${LZ4_VERSION}.tar.gz" -C "${CMAKE_CURRENT_BINARY_DIR}/bundled_build/lz4"
    COMMAND env CC=${BUILD_CC} CXX=${BUILD_CXX} AR=${BUILD_AR} RANLIB=${BUILD_RANLIB} LD=${BUILD_LD} cmake -S "${CMAKE_CURRENT_BINARY_DIR}/bundled_build/lz4/lz4-${LZ4_VERSION}/build/cmake" -B "${CMAKE_CURRENT_BINARY_DIR}/bundled_build/lz4/BUILD" -DCMAKE_INSTALL_PREFIX=/usr -DBUILD_SHARED_LIBS=Off -DBUILD_STATIC_LIBS=On -DLZ4_BUILD_CLI=Off -DCMAKE_BUILD_TYPE=Release
    COMMAND make -C "${CMAKE_CURRENT_BINARY_DIR}/bundled_build/lz4/BUILD"
    COMMAND make -C "${CMAKE_CURRENT_BINARY_DIR}/bundled_build/lz4/BUILD" DESTDIR=${CMAKE_CURRENT_BINARY_DIR}/bundled_build/lz4/INSTALL_OUT install
    COMMAND find "${CMAKE_CURRENT_BINARY_DIR}/bundled_build/lz4/INSTALL_OUT" -name liblz4.a -execdir install -D -m444 {} "${CMAKE_CURRENT_BINARY_DIR}/bundled_out/lib/liblz4.a" ";"
    COMMAND cd "${CMAKE_CURRENT_BINARY_DIR}/bundled_build/lz4/INSTALL_OUT/usr/include" && find . -regex .*\.h$ -exec install -D -m444 {} "${CMAKE_CURRENT_BINARY_DIR}/bundled_out/include/{}" ";"
    VERBATIM
)
add_custom_target(LIBLZ4_LIB DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/bundled_out/lib/liblz4.a")

add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/bundled_out/lib/libzstd.a"
    COMMAND mkdir -p "${CMAKE_CURRENT_SOURCE_DIR}/download_cache"
    COMMAND test -e "${CMAKE_CURRENT_SOURCE_DIR}/download_cache/zstd-${ZSTD_VERSION}.tar.zst" || curl -o "${CMAKE_CURRENT_SOURCE_DIR}/download_cache/zstd-${ZSTD_VERSION}.tar.zst" -L "${ZSTD_DOWNLOAD_URL}"
    COMMAND cd "${CMAKE_CURRENT_SOURCE_DIR}" && sha256sum -c SHA256SUM_zstd-${ZSTD_VERSION}.tar.zst.txt
    COMMAND mkdir -p "${CMAKE_CURRENT_BINARY_DIR}/bundled_build/zstd"
    COMMAND tar -xf "${CMAKE_CURRENT_SOURCE_DIR}/download_cache/zstd-${ZSTD_VERSION}.tar.zst" -C "${CMAKE_CURRENT_BINARY_DIR}/bundled_build/zstd"
    COMMAND env CC=${BUILD_CC} CXX=${BUILD_CXX} AR=${BUILD_AR} RANLIB=${BUILD_RANLIB} LD=${BUILD_LD} cmake -S "${CMAKE_CURRENT_BINARY_DIR}/bundled_build/zstd/zstd-${ZSTD_VERSION}/build/cmake" -B "${CMAKE_CURRENT_BINARY_DIR}/bundled_build/zstd/BUILD" -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr -DZSTD_ZLIB_SUPPORT=On -DZSTD_LZMA_SUPPORT=On -DZSTD_LZ4_SUPPORT=On -DZSTD_BUILD_CONTRIB=On -DZSTD_BUILD_STATIC=On -DZSTD_BUILD_SHARED=Off -DZSTD_BUILD_TESTS=Off -DZSTD_PROGRAMS_LINK_SHARED=Off -DZLIB_INCLUDE_DIR=${CMAKE_CURRENT_BINARY_DIR}/bundled_out/include -DZLIB_LIBRARY=${CMAKE_CURRENT_BINARY_DIR}/bundled_out/lib/libz.a -DLIBLZMA_INCLUDE_DIR=${CMAKE_CURRENT_BINARY_DIR}/bundled_out/include -DLIBLZMA_LIBRARY=${CMAKE_CURRENT_BINARY_DIR}/bundled_out/lib/liblzma.a -DLIBLZ4_INCLUDE_DIR=${CMAKE_CURRENT_BINARY_DIR}/bundled_out/include -DLIBLZ4_LIBRARY=${CMAKE_CURRENT_BINARY_DIR}/bundled_out/lib/liblz4.a -DZSTD_BUILD_CONTRIB=Off
    COMMAND make -C "${CMAKE_CURRENT_BINARY_DIR}/bundled_build/zstd/BUILD"
    COMMAND make -C "${CMAKE_CURRENT_BINARY_DIR}/bundled_build/zstd/BUILD" DESTDIR=${CMAKE_CURRENT_BINARY_DIR}/bundled_build/zstd/INSTALL_OUT install
    COMMAND find "${CMAKE_CURRENT_BINARY_DIR}/bundled_build/zstd/INSTALL_OUT/usr/lib" -name libzstd.a -execdir install -D -m444 {} "${CMAKE_CURRENT_BINARY_DIR}/bundled_out/lib/libzstd.a" ";"
    COMMAND cd "${CMAKE_CURRENT_BINARY_DIR}/bundled_build/zstd/INSTALL_OUT/usr/include" && find . -regex .*\.h$ -exec install -D -m444 {} "${CMAKE_CURRENT_BINARY_DIR}/bundled_out/include/{}" ";"
    VERBATIM
)
add_custom_target(LIBZSTD_LIB DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/bundled_out/lib/libzstd.a")
add_dependencies(LIBZSTD_LIB
    LIBZ_LIB
    LIBLZMA_LIB
    LIBLZ4_LIB
)

add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/bundled_out/lib/libbrotlicommon.a"
    COMMAND mkdir -p "${CMAKE_CURRENT_SOURCE_DIR}/download_cache"
    COMMAND test -e "${CMAKE_CURRENT_SOURCE_DIR}/download_cache/brotli-${BROTLI_VERSION}.tar.gz" || curl -o "${CMAKE_CURRENT_SOURCE_DIR}/download_cache/brotli-${BROTLI_VERSION}.tar.gz" -L "${BROTLI_DOWNLOAD_URL}"
    COMMAND cd "${CMAKE_CURRENT_SOURCE_DIR}" && sha256sum -c SHA256SUM_brotli-${BROTLI_VERSION}.tar.gz.txt
    COMMAND mkdir -p "${CMAKE_CURRENT_BINARY_DIR}/bundled_build/brotli"
    COMMAND tar -xf "${CMAKE_CURRENT_SOURCE_DIR}/download_cache/brotli-${BROTLI_VERSION}.tar.gz" -C "${CMAKE_CURRENT_BINARY_DIR}/bundled_build/brotli"
    COMMAND env CC=${BUILD_CC} CXX=${BUILD_CXX} AR=${BUILD_AR} RANLIB=${BUILD_RANLIB} LD=${BUILD_LD} cmake -S "${CMAKE_CURRENT_BINARY_DIR}/bundled_build/brotli/brotli-${BROTLI_VERSION}" -B "${CMAKE_CURRENT_BINARY_DIR}/bundled_build/brotli/BUILD" -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr -DBUILD_SHARED_LIBS=Off -DBROTLI_DISABLE_TESTS=On
    COMMAND make -C "${CMAKE_CURRENT_BINARY_DIR}/bundled_build/brotli/BUILD"
    COMMAND make -C "${CMAKE_CURRENT_BINARY_DIR}/bundled_build/brotli/BUILD" DESTDIR=${CMAKE_CURRENT_BINARY_DIR}/bundled_build/brotli/INSTALL_OUT install
    COMMAND cd "${CMAKE_CURRENT_BINARY_DIR}/bundled_build/brotli/INSTALL_OUT/usr/lib" && find . -regex .*\.a$ -execdir install -D -m444 {} "${CMAKE_CURRENT_BINARY_DIR}/bundled_out/lib/{}" ";"
    COMMAND cd "${CMAKE_CURRENT_BINARY_DIR}/bundled_build/brotli/INSTALL_OUT/usr/include" && find . -regex .*\.h$ -exec install -D -m444 {} "${CMAKE_CURRENT_BINARY_DIR}/bundled_out/include/{}" ";"
    VERBATIM
)
add_custom_target(LIBBROTLI_LIB DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/bundled_out/lib/libbrotlicommon.a")

add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/bundled_out/lib/libssl.a"
    COMMAND mkdir -p "${CMAKE_CURRENT_SOURCE_DIR}/download_cache"
    COMMAND test -e "${CMAKE_CURRENT_SOURCE_DIR}/download_cache/openssl-${OPENSSL_VERSION}.tar.gz" || curl -o "${CMAKE_CURRENT_SOURCE_DIR}/download_cache/openssl-${OPENSSL_VERSION}.tar.gz" -L "${OPENSSL_DOWNLOAD_URL}"
    COMMAND cd "${CMAKE_CURRENT_SOURCE_DIR}" && sha256sum -c SHA256SUM_openssl-${OPENSSL_VERSION}.tar.gz.txt
    COMMAND mkdir -p "${CMAKE_CURRENT_BINARY_DIR}/bundled_build/openssl"
    COMMAND tar -xf "${CMAKE_CURRENT_SOURCE_DIR}/download_cache/openssl-${OPENSSL_VERSION}.tar.gz" -C "${CMAKE_CURRENT_BINARY_DIR}/bundled_build/openssl"
    COMMAND cd "${CMAKE_CURRENT_BINARY_DIR}/bundled_build/openssl/openssl-openssl-${OPENSSL_VERSION}" && sed -i -e s|./demoCA|/etc/ssl| apps/CA.pl.in apps/openssl.cnf && env CC=${BUILD_CC} CXX=${BUILD_CXX} AR=${BUILD_AR} RANLIB=${BUILD_RANLIB} LD=${BUILD_LD} ./Configure --prefix=/usr --openssldir=/etc/ssl --libdir=lib no-docs no-shared enable-ktls enable-ec_nistp_64_gcc_128 disable-tests linux-${TARGET_ARCH}
    COMMAND make -C "${CMAKE_CURRENT_BINARY_DIR}/bundled_build/openssl/openssl-openssl-${OPENSSL_VERSION}"
    COMMAND make -C "${CMAKE_CURRENT_BINARY_DIR}/bundled_build/openssl/openssl-openssl-${OPENSSL_VERSION}" DESTDIR=${CMAKE_CURRENT_BINARY_DIR}/bundled_build/openssl/INSTALL_OUT install
    COMMAND install -D -m444 "${CMAKE_CURRENT_BINARY_DIR}/bundled_build/openssl/INSTALL_OUT/usr/lib/libssl.a" "${CMAKE_CURRENT_BINARY_DIR}/bundled_out/lib/libssl.a"
    COMMAND install -D -m444 "${CMAKE_CURRENT_BINARY_DIR}/bundled_build/openssl/INSTALL_OUT/usr/lib/libcrypto.a" "${CMAKE_CURRENT_BINARY_DIR}/bundled_out/lib/libcrypto.a"
    COMMAND cd "${CMAKE_CURRENT_BINARY_DIR}/bundled_build/openssl/INSTALL_OUT/usr/include" && find . -regex .*\.h$ -exec install -D -m444 {} "${CMAKE_CURRENT_BINARY_DIR}/bundled_out/include/{}" ";"
    VERBATIM
)
add_custom_target(LIBOPENSSL_LIB DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/bundled_out/lib/libssl.a")

add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/bundled_out/lib/libcurl.a"
    COMMAND mkdir -p "${CMAKE_CURRENT_SOURCE_DIR}/download_cache"
    COMMAND test -e "${CMAKE_CURRENT_SOURCE_DIR}/download_cache/curl-${CURL_VERSION}.tar.xz" || curl -o "${CMAKE_CURRENT_SOURCE_DIR}/download_cache/curl-${CURL_VERSION}.tar.xz" -L "${CURL_DOWNLOAD_URL}"
    COMMAND cd "${CMAKE_CURRENT_SOURCE_DIR}" && sha256sum -c SHA256SUM_curl-${CURL_VERSION}.txt
    COMMAND mkdir -p "${CMAKE_CURRENT_BINARY_DIR}/bundled_build/curl"
    COMMAND tar -xf "${CMAKE_CURRENT_SOURCE_DIR}/download_cache/curl-${CURL_VERSION}.tar.xz" -C "${CMAKE_CURRENT_BINARY_DIR}/bundled_build/curl"
    COMMAND env CC=${BUILD_CC} CXX=${BUILD_CXX} AR=${BUILD_AR} RANLIB=${BUILD_RANLIB} LD=${BUILD_LD} cmake -S "${CMAKE_CURRENT_BINARY_DIR}/bundled_build/curl/curl-${CURL_VERSION}" -B "${CMAKE_CURRENT_BINARY_DIR}/bundled_build/curl/BUILD" -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=Off -DBUILD_LIBCURL_DOCS=Off -DBUILD_MISC_DOCS=Off -DBUILD_STATIC_LIBS=On -DBUILD_TESTING=Off -DENABLE_CURL_MANUAL=Off -DCURL_DEFAULT_SSL_BACKEND=openssl -DCURL_USE_OPENSSL=On -DOPENSSL_ROOT_DIR=${CMAKE_CURRENT_BINARY_DIR}/bundled_out -DOPENSSL_INCLUDE_DIR=${CMAKE_CURRENT_BINARY_DIR}/bundled_out/include -DOPENSSL_SSL_LIBRARY=${CMAKE_CURRENT_BINARY_DIR}/bundled_out/lib/libssl.a -DOPENSSL_CRYPTO_LIBRARY=${CMAKE_CURRENT_BINARY_DIR}/bundled_out/lib/libcrypto.a -DOPENSSL_USE_STATIC_LIBS=On -DZLIB_INCLUDE_DIR=${CMAKE_CURRENT_BINARY_DIR}/bundled_out/include -DZLIB_LIBRARY=${CMAKE_CURRENT_BINARY_DIR}/bundled_out/lib/libz.a -DZLIB_USE_STATIC_LIBS=On -DBROTLI_INCLUDE_DIR=${CMAKE_CURRENT_BINARY_DIR}/bundled_out/include -DBROTLICOMMON_LIBRARY=${CMAKE_CURRENT_BINARY_DIR}/bundled_out/lib/libbrotlicommon.a -DBROTLIDEC_LIBRARY=${CMAKE_CURRENT_BINARY_DIR}/bundled_out/lib/libbrotlidec.a -DZSTD_INCLUDE_DIR=${CMAKE_CURRENT_BINARY_DIR}/bundled_out/include -DZSTD_LIBRARY=${CMAKE_CURRENT_BINARY_DIR}/bundled_out/lib/libzstd.a -DNGHTTP2_INCLUDE_DIR=${CMAKE_CURRENT_BINARY_DIR}/bundled_out/include -DNGHTTP2_LIBRARY=${CMAKE_CURRENT_BINARY_DIR}/bundled_out/lib/libnghttp2.a -DCURL_DISABLE_LDAP=On -DLIBIDN2_INCLUDE_DIR=${CMAKE_CURRENT_BINARY_DIR}/bundled_out/include -DLIBIDN2_LIBRARY=${CMAKE_CURRENT_BINARY_DIR}/bundled_out/lib/libidn2.a -DCURL_USE_LIBPSL=Off -DCURL_USE_LIBSSH2=Off
    COMMAND make -C "${CMAKE_CURRENT_BINARY_DIR}/bundled_build/curl/BUILD" libcurl_static
    COMMAND install -D -m444 "${CMAKE_CURRENT_BINARY_DIR}/bundled_build/curl/BUILD/lib/libcurl.a" "${CMAKE_CURRENT_BINARY_DIR}/bundled_out/lib/libcurl.a"
    COMMAND find "${CMAKE_CURRENT_BINARY_DIR}/bundled_build/curl/curl-${CURL_VERSION}/include/curl" -regex .*\.h$ -execdir install -D -m444 {} "${CMAKE_CURRENT_BINARY_DIR}/bundled_out/include/curl/{}" ";"
    VERBATIM
)
add_custom_target(LIBCURL_LIB DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/bundled_out/lib/libcurl.a")
add_dependencies(LIBCURL_LIB
    NGHTTP2_LIB
    LIBIDN2_LIB
    LIBZSTD_LIB
    LIBBROTLI_LIB
    LIBOPENSSL_LIB
)

add_library(PMA_LIB STATIC ${poor_mans_anubis_bundled_SOURCES})
target_compile_features(PMA_LIB PUBLIC cxx_std_23)
target_include_directories(PMA_LIB PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/../../challenge_impl/src"
    "${CMAKE_CURRENT_SOURCE_DIR}/../../challenge_impl/third_party/SimpleArchiver/src"
)
add_dependencies(PMA_LIB
    BLAKE3_LIB
)
if(NOT DISABLE_SQLITE)
    add_dependencies(PMA_LIB
        SQLITE3_LIB
        SQLITE3_HEADER
    )
endif()
if(NOT DISABLE_LIBCURL)
    add_dependencies(PMA_LIB
        LIBCURL_LIB
    )
endif()

target_link_libraries(PMA_LIB
    $<$<NOT:$<BOOL:${DISABLE_SQLITE}>>:sqlite3>
    blake3
    $<$<NOT:$<BOOL:${DISABLE_LIBCURL}>>:curl>
    $<$<NOT:$<BOOL:${DISABLE_LIBCURL}>>:nghttp2>
    $<$<NOT:$<BOOL:${DISABLE_LIBCURL}>>:idn2>
    $<$<NOT:$<BOOL:${DISABLE_LIBCURL}>>:unistring>
    $<$<NOT:$<BOOL:${DISABLE_LIBCURL}>>:zstd>
    $<$<NOT:$<BOOL:${DISABLE_LIBCURL}>>:lzma>
    $<$<NOT:$<BOOL:${DISABLE_LIBCURL}>>:lz4>
    $<$<NOT:$<BOOL:${DISABLE_LIBCURL}>>:brotlidec>
    $<$<NOT:$<BOOL:${DISABLE_LIBCURL}>>:brotlicommon>
    $<$<NOT:$<BOOL:${DISABLE_LIBCURL}>>:z>
    $<$<NOT:$<BOOL:${DISABLE_LIBCURL}>>:ssl>
    $<$<NOT:$<BOOL:${DISABLE_MSQL}>>:crypto>
)
target_compile_definitions(PMA_LIB PRIVATE
    $<$<BOOL:${DISABLE_SQLITE}>:COM_SEODISPARATE_DISABLE_SQLITE>
    $<$<BOOL:${DISABLE_MSQL}>:COM_SEODISPARATE_DISABLE_MSQL>
    $<$<BOOL:${DISABLE_LIBCURL}>:COM_SEODISPARATE_DISABLE_LIBCURL>
)

add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../../challenge_impl" "${CMAKE_CURRENT_BINARY_DIR}/challenge_impl")

add_executable(poor_mans_anubis_bundled
    "${CMAKE_CURRENT_SOURCE_DIR}/../src/main.cc"
)
target_compile_features(poor_mans_anubis_bundled PUBLIC cxx_std_23)
target_include_directories(poor_mans_anubis_bundled PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/../../challenge_impl/src"
    "${CMAKE_CURRENT_SOURCE_DIR}/../../challenge_impl/third_party/SimpleArchiver/src"
)

add_dependencies(poor_mans_anubis_bundled
    BLAKE3_LIB
)
if(NOT DISABLE_SQLITE)
    add_dependencies(poor_mans_anubis_bundled
        SQLITE3_LIB
        SQLITE3_HEADER
    )
endif()
if(NOT DISABLE_LIBCURL)
    add_dependencies(poor_mans_anubis_bundled
        LIBCURL_LIB
    )
endif()

target_link_libraries(poor_mans_anubis_bundled
    PMA_LIB
    $<$<NOT:$<BOOL:${DISABLE_SQLITE}>>:sqlite3>
    blake3
    $<$<NOT:$<BOOL:${DISABLE_LIBCURL}>>:curl>
    $<$<NOT:$<BOOL:${DISABLE_LIBCURL}>>:nghttp2>
    $<$<NOT:$<BOOL:${DISABLE_LIBCURL}>>:idn2>
    $<$<NOT:$<BOOL:${DISABLE_LIBCURL}>>:unistring>
    $<$<NOT:$<BOOL:${DISABLE_LIBCURL}>>:zstd>
    $<$<NOT:$<BOOL:${DISABLE_LIBCURL}>>:lzma>
    $<$<NOT:$<BOOL:${DISABLE_LIBCURL}>>:lz4>
    $<$<NOT:$<BOOL:${DISABLE_LIBCURL}>>:brotlidec>
    $<$<NOT:$<BOOL:${DISABLE_LIBCURL}>>:brotlicommon>
    $<$<NOT:$<BOOL:${DISABLE_LIBCURL}>>:z>
    $<$<NOT:$<BOOL:${DISABLE_LIBCURL}>>:ssl>
    $<$<NOT:$<BOOL:${DISABLE_MSQL}>>:crypto>
    PMA_Challenge
)
target_compile_definitions(poor_mans_anubis_bundled PRIVATE
    $<$<BOOL:${DISABLE_SQLITE}>:COM_SEODISPARATE_DISABLE_SQLITE>
    $<$<BOOL:${DISABLE_MSQL}>:COM_SEODISPARATE_DISABLE_MSQL>
    $<$<BOOL:${DISABLE_LIBCURL}>:COM_SEODISPARATE_DISABLE_LIBCURL>
)

add_executable(unittest_bundled
    "${CMAKE_CURRENT_SOURCE_DIR}/../src/test.cc"
)
target_compile_features(unittest_bundled PUBLIC cxx_std_23)
target_include_directories(unittest_bundled PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/../../challenge_impl/src"
    "${CMAKE_CURRENT_SOURCE_DIR}/../../challenge_impl/third_party/SimpleArchiver/src"
)
target_link_libraries(unittest_bundled
    PMA_LIB
    $<$<NOT:$<BOOL:${DISABLE_SQLITE}>>:sqlite3>
    blake3
    $<$<NOT:$<BOOL:${DISABLE_MSQL}>>:crypto>
    PMA_Challenge
)

add_dependencies(unittest_bundled
    BLAKE3_LIB
    LIBOPENSSL_LIB
)
if(NOT DISABLE_SQLITE)
    add_dependencies(unittest_bundled
        SQLITE3_LIB
        SQLITE3_HEADER
    )
endif()

target_compile_definitions(unittest_bundled PRIVATE
    $<$<BOOL:${DISABLE_SQLITE}>:COM_SEODISPARATE_DISABLE_SQLITE>
    $<$<BOOL:${DISABLE_MSQL}>:COM_SEODISPARATE_DISABLE_MSQL>
    $<$<BOOL:${DISABLE_LIBCURL}>:COM_SEODISPARATE_DISABLE_LIBCURL>
)

add_executable(debug_serve_bundled
    "${CMAKE_CURRENT_SOURCE_DIR}/../debug/test_serve.cc"
)
target_compile_features(debug_serve_bundled PUBLIC cxx_std_23)
target_include_directories(debug_serve_bundled PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/../../challenge_impl/src"
    "${CMAKE_CURRENT_SOURCE_DIR}/../../challenge_impl/third_party/SimpleArchiver/src"
)
target_link_libraries(debug_serve_bundled
    PMA_LIB
    $<$<NOT:$<BOOL:${DISABLE_SQLITE}>>:sqlite3>
    blake3
    $<$<NOT:$<BOOL:${DISABLE_MSQL}>>:crypto>
)

add_dependencies(debug_serve_bundled
    BLAKE3_LIB
    LIBOPENSSL_LIB
)
if(DISABLE_SQLITE)
    add_dependencies(debug_serve_bundled
        SQLITE3_LIB
        SQLITE3_HEADER
    )
endif()

target_compile_definitions(debug_serve_bundled PRIVATE
    $<$<BOOL:${DISABLE_SQLITE}>:COM_SEODISPARATE_DISABLE_SQLITE>
    $<$<BOOL:${DISABLE_MSQL}>:COM_SEODISPARATE_DISABLE_MSQL>
    $<$<BOOL:${DISABLE_LIBCURL}>:COM_SEODISPARATE_DISABLE_LIBCURL>
)

add_executable(debug_client_bundled
    "${CMAKE_CURRENT_SOURCE_DIR}/../debug/test_client.cc"
)
target_compile_features(debug_client_bundled PUBLIC cxx_std_23)
target_include_directories(debug_client_bundled PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/../../challenge_impl/src"
    "${CMAKE_CURRENT_SOURCE_DIR}/../../challenge_impl/third_party/SimpleArchiver/src"
)
target_link_libraries(debug_client_bundled
    PMA_LIB
    $<$<NOT:$<BOOL:${DISABLE_SQLITE}>>:sqlite3>
    blake3
    $<$<NOT:$<BOOL:${DISABLE_MSQL}>>:crypto>
)

add_dependencies(debug_client_bundled
    BLAKE3_LIB
    LIBOPENSSL_LIB
)
if(DISABLE_SQLITE)
    add_dependencies(debug_client_bundled
        SQLITE3_LIB
        SQLITE3_HEADER
    )
endif()

target_compile_definitions(debug_client_bundled PRIVATE
    $<$<BOOL:${DISABLE_SQLITE}>:COM_SEODISPARATE_DISABLE_SQLITE>
    $<$<BOOL:${DISABLE_MSQL}>:COM_SEODISPARATE_DISABLE_MSQL>
    $<$<BOOL:${DISABLE_LIBCURL}>:COM_SEODISPARATE_DISABLE_LIBCURL>
)

add_library(db_msql_api_pre STATIC
    "${CMAKE_CURRENT_SOURCE_DIR}/../src/db_msql.cc"
    "${CMAKE_CURRENT_SOURCE_DIR}/../src/http.cc"
    "${CMAKE_CURRENT_SOURCE_DIR}/../src/helpers.cc"
    "${CMAKE_CURRENT_SOURCE_DIR}/../src/poor_mans_print.cc"
    "${CMAKE_CURRENT_SOURCE_DIR}/../src/constants.cc"
)
target_compile_features(db_msql_api_pre PUBLIC cxx_std_23)
target_include_directories(db_msql_api_pre PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/../../challenge_impl/src"
    "${CMAKE_CURRENT_SOURCE_DIR}/../../challenge_impl/third_party/SimpleArchiver/src"
)
target_compile_definitions(db_msql_api_pre PRIVATE COM_SEODISPARATE_MSQL_CHALLENGE_DISABLE)
add_dependencies(db_msql_api_pre
    LIBOPENSSL_LIB
)

add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/libdb_msql_capi.a"
    COMMAND mkdir -p "${CMAKE_CURRENT_BINARY_DIR}/db_msql_api_OBJECTS"
    COMMAND cd "${CMAKE_CURRENT_BINARY_DIR}/db_msql_api_OBJECTS" && ${BUILD_AR} x "${CMAKE_CURRENT_BINARY_DIR}/libdb_msql_api_pre.a" && ${BUILD_AR} x "${CMAKE_CURRENT_BINARY_DIR}/bundled_out/lib/libcrypto.a"
    COMMAND sh -c "${BUILD_AR} rcs \"${CMAKE_CURRENT_BINARY_DIR}/libdb_msql_capi.a\" $(find \"${CMAKE_CURRENT_BINARY_DIR}/db_msql_api_OBJECTS\" -type f)"
    DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/libdb_msql_api_pre.a"
    VERBATIM
)
add_custom_target(LIBDB_MSQL_API_FINALIZED DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/libdb_msql_capi.a")
add_dependencies(LIBDB_MSQL_API_FINALIZED
    db_msql_api_pre
)
set_property(TARGET LIBDB_MSQL_API_FINALIZED PROPERTY EXCLUDE_FROM_ALL OFF)

find_program(GIT_BINARY NAMES git)
find_program(SH_BINARY NAMES sh)
find_program(ECHO_BINARY NAMES echo)
find_program(ENV_BINARY NAMES env)
find_program(SED_BINARY NAMES sed)

if(GIT_BINARY AND SH_BINARY AND ECHO_BINARY AND ENV_BINARY AND SED_BINARY)
    message(STATUS "git_version.h enabled")
    add_custom_target(GitVersion
        COMMAND sh -c "echo -n \"#define COM_SEODISPARATE_POOR_MANS_ANUBIS_GIT_VERSION_STRING \\\"\" > ${CMAKE_CURRENT_BINARY_DIR}/git_version.h"
        COMMAND sh -c "env GIT_DIR=\"${CMAKE_CURRENT_SOURCE_DIR}/../../.git\" git describe --tags --long 2>/dev/null >> ${CMAKE_CURRENT_BINARY_DIR}/git_version.h || echo \"(no version)\" >> ${CMAKE_CURRENT_BINARY_DIR}/git_version.h"
        COMMAND sed -i -e "1s/$/\\\"/" "${CMAKE_CURRENT_BINARY_DIR}/git_version.h"
        BYPRODUCTS "${CMAKE_CURRENT_BINARY_DIR}/git_version.h"
        VERBATIM
    )
    set_source_files_properties("${CMAKE_CURRENT_SOURCE_DIR}/../src/args.cc"
        PROPERTIES
            COMPILE_OPTIONS "--include=${CMAKE_CURRENT_BINARY_DIR}/git_version.h"
            OBJECT_DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/git_version.h"
    )
else()
    message(STATUS "git_version.h disabled")
endif()
