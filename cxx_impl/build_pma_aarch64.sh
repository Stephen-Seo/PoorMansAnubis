#!/usr/bin/env bash

export TARGET_ARCH=aarch64
export TARGET_TRIPLE=${TARGET_ARCH}-linux-gnu
export CC=/usr/bin/${TARGET_TRIPLE}-gcc
export CXX=/usr/bin/${TARGET_TRIPLE}-g++
export AS=/usr/bin/${TARGET_TRIPLE}-as
export AR=/usr/bin/${TARGET_TRIPLE}-ar
export RANLIB=/usr/bin/${TARGET_TRIPLE}-ranlib
export LD=/usr/bin/${TARGET_TRIPLE}-ld
export STRIP=/usr/bin/${TARGET_TRIPLE}-strip

# This should be at least 3 seconds.
BUILD_START_TIMEOUT=3

ENABLE_SQLITE=1
ENABLE_MSQL=1

set -e

if (( $# == 0 )); then
    echo -n "Build in /tmp ? (y/n) > "

    read reply

    if [[ "$reply" =~ ^[yY]([eE][sS])?$ ]]; then
        BUILD_DESTINATION="/tmp/buildPMA_aarch64"
    else
        BUILD_DESTINATION="buildPMA_aarch64"
    fi

    echo "BUILD_DESTINATION set to $BUILD_DESTINATION"

    "$0" -d "$BUILD_DESTINATION"
    exit $?
else
    while getopts 'd:sm' op; do
        case "$op" in
            'd') BUILD_DESTINATION="$OPTARG";;
            's') ENABLE_SQLITE=0
                 echo 'disabling SQLITE...';;
            'm') ENABLE_MSQL=0
                 echo 'disabling MSQL...';;
        esac
    done

    if [[ -z "$BUILD_DESTINATION" ]]; then
        echo 'ERROR: Build destination is unset!'
        exit 1
    fi

    echo "Build to dest \"$BUILD_DESTINATION\" in $BUILD_START_TIMEOUT seconds..."

    for ((idx = 0; idx < BUILD_START_TIMEOUT; ++idx)); do
        sleep 1
        if (( idx + 2 == BUILD_START_TIMEOUT )); then
            echo "1 second..."
        elif (( idx + 2 < BUILD_START_TIMEOUT )); then
            echo "$(( (BUILD_START_TIMEOUT - 1) - idx )) seconds..."
        fi
    done

    cd "$(dirname "$0")"

    function do_build() {
        MAX_JOBS="$(nproc)"

        if ! [[ $MAX_JOBS =~ ^[0-9]+$ ]]; then
            MAX_JOBS=1
            MAX_LOAD_AVG=1
        elif (( MAX_JOBS > 1 )); then
            MAX_LOAD_AVG=$MAX_JOBS 
            MAX_JOBS=$(( MAX_JOBS - 1 ))
        else
            MAX_JOBS=1
            MAX_LOAD_AVG=1
        fi

        set -x

        local SQLITE_FLAG
        if (( ENABLE_SQLITE )); then
            SQLITE_FLAG="-DDISABLE_SQLITE=OFF"
        else
            SQLITE_FLAG="-DDISABLE_SQLITE=ON"
        fi

        local MSQL_FLAG
        if (( ENABLE_MSQL )); then
            MSQL_FLAG="-DDISABLE_MSQL=OFF"
        else
            MSQL_FLAG="-DDISABLE_MSQL=ON"
        fi

        cmake -S bundled/ -B "$BUILD_DESTINATION" -DCMAKE_BUILD_TYPE=Release $SQLITE_FLAG $MSQL_FLAG

        make -C "$BUILD_DESTINATION" -j $MAX_JOBS -l $MAX_LOAD_AVG poor_mans_anubis_bundled
        ${STRIP} --strip-all "$BUILD_DESTINATION/poor_mans_anubis_bundled"
    }

    time do_build
fi
