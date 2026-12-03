#!/usr/bin/env bash
set -euo pipefail
prefix=${1:?usage: build-release.sh DEPENDENCY_PREFIX BUILD_DIRECTORY}
build=${2:?usage: build-release.sh DEPENDENCY_PREFIX BUILD_DIRECTORY}
export PATH="$prefix/bin:$PATH"
export PKG_CONFIG_PATH="$prefix/lib/pkgconfig${PKG_CONFIG_PATH:+:$PKG_CONFIG_PATH}"
gcc --version
getconf GNU_LIBC_VERSION
# Check that C11 consumers see full prototypes in the public header.
gcc -std=c11 -Werror=strict-prototypes -fsyntax-only -isystem "$prefix/include" -x c include/route4me.h
cmake -S . -B "$build" -G Ninja -DCMAKE_C_COMPILER=gcc -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_PREFIX_PATH="$prefix" -DROUTE4ME_BUILD_EXAMPLES=ON -DROUTE4ME_BUILD_LIVE_TESTS=ON
cmake --build "$build"
ctest --test-dir "$build" -L offline --no-tests=error --output-on-failure
sed -n '/^[a-z]* sorts=[0-9][0-9]* url_bytes=/p' "$build/Testing/Temporary/LastTest.log"
sed -n '/^route_page source=/p' "$build/Testing/Temporary/LastTest.log"
sed -n '/^VENDOR_COUNTERS /p' "$build/Testing/Temporary/LastTest.log"
timeout 150 bash ci/compare-response-capacity.sh "$prefix" "$build" --candidate

# Exercise request behavior with the downstream executable size configuration.
cmake -S ci/consumer-footprint -B "$build/consumer" -G Ninja -DCMAKE_C_COMPILER=gcc \
    -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$prefix" -DBUILD_TESTING=OFF
cmake --build "$build/consumer"
ctest --test-dir "$build/consumer" --no-tests=error --output-on-failure
