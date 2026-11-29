#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
: "${BANANA_TOOLCHAIN_BIN:?Set BANANA_TOOLCHAIN_BIN to the directory with aarch64-linux-* tools}"
TOOLCHAIN="${BANANA_TOOLCHAIN_FILE:-$SCRIPT_DIR/toolchain-aarch64-bananaos.cmake}"
PREFIX="${SOH_DEPS_PREFIX:-$SCRIPT_DIR/sysroot-deps}"
SRC_DIR="${SOH_DEPS_SRC_DIR:-${TMPDIR:-/tmp}/soh-deps-src}"
BUILD_DIR="${SOH_DEPS_BUILD_DIR:-${TMPDIR:-/tmp}/soh-deps-build}"
JOBS="${SOH_JOBS:-$(nproc)}"

mkdir -p "$PREFIX" "$SRC_DIR" "$BUILD_DIR"

export PATH="$BANANA_TOOLCHAIN_BIN:$PATH"
export CC="aarch64-linux-gcc"
export CXX="aarch64-linux-g++"
export AR="aarch64-linux-ar"
export RANLIB="aarch64-linux-ranlib"
export PKG_CONFIG_SYSROOT_DIR="$PREFIX"
export PKG_CONFIG_LIBDIR="$PREFIX/lib/pkgconfig:$PREFIX/share/pkgconfig"

fetch() {
    local name="$1" url="$2"
    if [[ ! -f "$SRC_DIR/$name" ]]; then
        echo "==> Downloading $name"
        curl -fL --retry 3 -o "$SRC_DIR/$name.part" "$url"
        mv "$SRC_DIR/$name.part" "$SRC_DIR/$name"
    fi
}

cmake_build() {
    local name="$1" src="$2"
    shift 2
    local bdir="$BUILD_DIR/$name"
    rm -rf "$bdir"
    cmake -S "$src" -B "$bdir" -G Ninja \
        -DCMAKE_TOOLCHAIN_FILE="$TOOLCHAIN" \
        -DCMAKE_INSTALL_PREFIX="$PREFIX" \
        -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_POSITION_INDEPENDENT_CODE=ON \
        -DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
        "$@"
    cmake --build "$bdir" -j"$JOBS"
    cmake --install "$bdir"
}

# 1. zlib
if [[ ! -f "$PREFIX/lib/libz.a" ]]; then
    fetch "zlib-1.3.1.tar.gz" "https://zlib.net/fossils/zlib-1.3.1.tar.gz"
    rm -rf "$BUILD_DIR/zlib-1.3.1"
    tar -xzf "$SRC_DIR/zlib-1.3.1.tar.gz" -C "$BUILD_DIR"
    cmake_build "zlib" "$BUILD_DIR/zlib-1.3.1" -DZLIB_BUILD_EXAMPLES=OFF
    # Keep only static libz.a so CMake links statically
    rm -f "$PREFIX/lib/libz.so"*
fi

# 2. bzip2 (for libzip)
if [[ ! -f "$PREFIX/lib/libbz2.a" ]]; then
    fetch "bzip2-1.0.8.tar.gz" "https://sourceware.org/pub/bzip2/bzip2-1.0.8.tar.gz"
    rm -rf "$BUILD_DIR/bzip2-1.0.8"
    tar -xzf "$SRC_DIR/bzip2-1.0.8.tar.gz" -C "$BUILD_DIR"
    make -C "$BUILD_DIR/bzip2-1.0.8" -j"$JOBS" \
        CC="$CC" AR="$AR" RANLIB="$RANLIB" CFLAGS="-O2 -fPIC -mcpu=cortex-a55 -D_FILE_OFFSET_BITS=64" libbz2.a
    install -Dm644 "$BUILD_DIR/bzip2-1.0.8/bzlib.h" "$PREFIX/include/bzlib.h"
    install -Dm644 "$BUILD_DIR/bzip2-1.0.8/libbz2.a" "$PREFIX/lib/libbz2.a"
fi

# 3. libzip
if [[ ! -f "$PREFIX/lib/libzip.a" ]]; then
    fetch "libzip-1.11.3.tar.gz" "https://libzip.org/download/libzip-1.11.3.tar.gz"
    rm -rf "$BUILD_DIR/libzip-1.11.3"
    tar -xzf "$SRC_DIR/libzip-1.11.3.tar.gz" -C "$BUILD_DIR"
    cmake_build "libzip" "$BUILD_DIR/libzip-1.11.3" \
        -DBUILD_SHARED_LIBS=OFF \
        -DENABLE_BZIP2=ON -DENABLE_ZSTD=OFF -DENABLE_LZMA=OFF \
        -DENABLE_OPENSSL=OFF -DENABLE_GNUTLS=OFF -DENABLE_MBEDTLS=OFF \
        -DBUILD_TOOLS=OFF -DBUILD_REGRESS=OFF -DBUILD_EXAMPLES=OFF -DBUILD_DOC=OFF
fi

# 4. libogg
if [[ ! -f "$PREFIX/lib/libogg.a" ]]; then
    fetch "libogg-1.3.5.tar.gz" "https://downloads.xiph.org/releases/ogg/libogg-1.3.5.tar.gz"
    rm -rf "$BUILD_DIR/libogg-1.3.5"
    tar -xzf "$SRC_DIR/libogg-1.3.5.tar.gz" -C "$BUILD_DIR"
    cmake_build "libogg" "$BUILD_DIR/libogg-1.3.5" -DBUILD_SHARED_LIBS=OFF -DINSTALL_DOCS=OFF
fi

# 5. libvorbis
if [[ ! -f "$PREFIX/lib/libvorbis.a" ]]; then
    fetch "libvorbis-1.3.7.tar.gz" "https://downloads.xiph.org/releases/vorbis/libvorbis-1.3.7.tar.gz"
    rm -rf "$BUILD_DIR/libvorbis-1.3.7"
    tar -xzf "$SRC_DIR/libvorbis-1.3.7.tar.gz" -C "$BUILD_DIR"
    # CMake 4 compatibility: bump minimum policy if needed
    sed -i 's/cmake_minimum_required(VERSION 2.8.12)/cmake_minimum_required(VERSION 3.5)/' "$BUILD_DIR/libvorbis-1.3.7/CMakeLists.txt"
    cmake_build "libvorbis" "$BUILD_DIR/libvorbis-1.3.7" -DBUILD_SHARED_LIBS=OFF
fi

# 6. opus
if [[ ! -f "$PREFIX/lib/libopus.a" ]]; then
    fetch "opus-1.5.2.tar.gz" "https://downloads.xiph.org/releases/opus/opus-1.5.2.tar.gz"
    rm -rf "$BUILD_DIR/opus-1.5.2"
    tar -xzf "$SRC_DIR/opus-1.5.2.tar.gz" -C "$BUILD_DIR"
    cmake_build "opus" "$BUILD_DIR/opus-1.5.2" -DBUILD_SHARED_LIBS=OFF -DOPUS_BUILD_TESTING=OFF -DOPUS_BUILD_PROGRAMS=OFF
fi

# 7. opusfile
if [[ ! -f "$PREFIX/lib/libopusfile.a" ]]; then
    fetch "opusfile-0.12.tar.gz" "https://downloads.xiph.org/releases/opus/opusfile-0.12.tar.gz"
    rm -rf "$BUILD_DIR/opusfile-0.12"
    tar -xzf "$SRC_DIR/opusfile-0.12.tar.gz" -C "$BUILD_DIR"
    pushd "$BUILD_DIR/opusfile-0.12" >/dev/null
    DEPS_CFLAGS="-I$PREFIX/include -I$PREFIX/include/opus -O2 -fPIC -mcpu=cortex-a55" \
    DEPS_LIBS="-L$PREFIX/lib -lopus -logg -lm" \
    CFLAGS="-O2 -fPIC -mcpu=cortex-a55 -I$PREFIX/include -I$PREFIX/include/opus" \
    LDFLAGS="-L$PREFIX/lib" \
    ./configure --host=aarch64-linux --prefix="$PREFIX" \
        --disable-shared --enable-static --disable-http --disable-doc --disable-examples
    make -j"$JOBS"
    make install
    popd >/dev/null
fi

# 8. tinyxml2
if [[ ! -f "$PREFIX/lib/libtinyxml2.a" ]]; then
    fetch "tinyxml2-10.0.0.tar.gz" "https://github.com/leethomason/tinyxml2/archive/refs/tags/10.0.0.tar.gz"
    rm -rf "$BUILD_DIR/tinyxml2-10.0.0"
    tar -xzf "$SRC_DIR/tinyxml2-10.0.0.tar.gz" -C "$BUILD_DIR"
    cmake_build "tinyxml2" "$BUILD_DIR/tinyxml2-10.0.0" -DBUILD_SHARED_LIBS=OFF -Dtinyxml2_BUILD_TESTING=OFF
fi

# 9. nlohmann_json
if [[ ! -f "$PREFIX/include/nlohmann/json.hpp" ]]; then
    fetch "json-3.11.3.tar.gz" "https://github.com/nlohmann/json/archive/refs/tags/v3.11.3.tar.gz"
    rm -rf "$BUILD_DIR/json-3.11.3"
    tar -xzf "$SRC_DIR/json-3.11.3.tar.gz" -C "$BUILD_DIR"
    cmake_build "json" "$BUILD_DIR/json-3.11.3" -DJSON_BuildTests=OFF
fi

# 10. SDL2_net
if [[ ! -f "$PREFIX/lib/libSDL2_net.a" ]]; then
    fetch "SDL2_net-2.2.0.tar.gz" "https://github.com/libsdl-org/SDL_net/releases/download/release-2.2.0/SDL2_net-2.2.0.tar.gz"
    rm -rf "$BUILD_DIR/SDL2_net-2.2.0"
    tar -xzf "$SRC_DIR/SDL2_net-2.2.0.tar.gz" -C "$BUILD_DIR"
    cmake_build "SDL2_net" "$BUILD_DIR/SDL2_net-2.2.0" -DBUILD_SHARED_LIBS=OFF -DSDL2NET_SAMPLES=OFF
fi

# 11. libpng
if [[ ! -f "$PREFIX/lib/libpng16.a" && ! -f "$PREFIX/lib/libpng.a" ]]; then
    fetch "libpng-1.6.47.tar.gz" "https://download.sourceforge.net/libpng/libpng-1.6.47.tar.gz"
    rm -rf "$BUILD_DIR/libpng-1.6.47"
    tar -xzf "$SRC_DIR/libpng-1.6.47.tar.gz" -C "$BUILD_DIR"
    cmake_build "libpng" "$BUILD_DIR/libpng-1.6.47" -DPNG_SHARED=OFF -DPNG_STATIC=ON -DPNG_TESTS=OFF -DPNG_TOOLS=OFF
fi

echo "==> All ARM64 static deps built in $PREFIX"
