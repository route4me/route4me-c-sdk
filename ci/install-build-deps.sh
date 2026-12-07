#!/usr/bin/env bash
# Install the CI toolchain dependencies into a caller-owned prefix on Linux x86-64.
set -euo pipefail
ci_dir=$(cd "$(dirname "$0")" && pwd)
prefix=${1:?usage: install-build-deps.sh INSTALL_PREFIX}
mkdir -p "$prefix"
prefix=$(cd "$prefix" && pwd)
work=$(mktemp -d)
cd "$work"

fetch() {
    local url=$1 checksum=$2 filename=${1##*/}
    curl --fail --show-error --silent --location --output "$filename" "$url"
    printf '%s  %s\n' "$checksum" "$filename" | sha256sum --check -
    tar -xf "$filename"
}

fetch https://github.com/Kitware/CMake/releases/download/v4.5.1/cmake-4.5.1-linux-x86_64.tar.gz \
    83b71181fb62b4fe8f26067a9321448572e7a43bd04ff6c7f54a24c33698f16d
cp -a cmake-4.5.1-linux-x86_64/bin cmake-4.5.1-linux-x86_64/share "$prefix/"
export PATH="$prefix/bin:$PATH"

build_dep() {
    local source=$1
    shift
    cmake -S "$source" -B "$source-build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_INSTALL_PREFIX="$prefix" -DCMAKE_INSTALL_LIBDIR=lib "$@"
    cmake --build "$source-build" --parallel 2
    cmake --install "$source-build"
}

fetch https://curl.se/download/curl-8.23.0.tar.gz \
    e3de77cfa6367083c776a26647fc9f633b538c06c3baa73d931a252ac8f72b49
build_dep curl-8.23.0 -DBUILD_TESTING=OFF -DBUILD_CURL_EXE=OFF -DCURL_USE_OPENSSL=ON
fetch https://s3.amazonaws.com/json-c_releases/releases/json-c-0.19.tar.gz \
    37ad0249902e301bd9052bf712e511fcc6acff4ecaad4b5900aad9ce564e26de
# Backport json-c/json-c@f291fa81c6f21d925ea771a8cca597f5886309cc for Release builds.
git -C json-c-0.19 apply "$ci_dir/patches/json-c-0.19-container-cleanup.patch"
build_dep json-c-0.19 -DBUILD_TESTING=OFF -DBUILD_APPS=OFF -DBUILD_STATIC_LIBS=OFF
fetch https://cmocka.org/files/2.0/cmocka-2.0.2.tar.xz \
    39f92f366bdf3f1a02af4da75b4a5c52df6c9f7e736c7d65de13283f9f0ef416
build_dep cmocka-2.0.2 -DWITH_UNIT_TESTING=OFF -DWITH_EXAMPLES=OFF
