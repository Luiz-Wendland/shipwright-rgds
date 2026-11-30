#!/usr/bin/env bash
# Build every third-party library that BananaOS does not ship, as AArch64
# *static* libraries, from public source tarballs.
#
# This is the CI counterpart of bananaos/build-deps-arm64.sh from the local
# functional port. Every archive is compiled with the pinned Bootlin cross
# compiler and its sysroot -- never with the host cc/c++. The two shared
# libraries that exist on the device (libSDL2-2.0.so.0 and libGLESv2.so.2,
# plus their Mesa/EGL dependencies) are extracted from the SHA-256 pinned
# public BananaOS firmware image, exactly like toolchain-aarch64-bananaos.cmake
# does with BANANA_SDL_SDK. See CMake/bananaos-rgds-ci.cmake for the main build.
#
# No ROM, save or private source is used.
set -euo pipefail

PREFIX="${1:-${GITHUB_WORKSPACE:-$PWD}/banana-static-deps}"
SRC_DIR="${BANANA_DEPS_SRC:-${TMPDIR:-/tmp}/soh-banana-deps-src}"
BUILD_DIR="${BANANA_DEPS_BUILD:-${TMPDIR:-/tmp}/soh-banana-deps-build}"
JOBS="${BANANA_DEPS_JOBS:-$(nproc)}"
ARCH_FLAGS="${BANANA_DEPS_ARCH_FLAGS:--mcpu=cortex-a55}"

# Pinned public artifacts. The Bootlin URL/hash come from the SDK preparation
# used by soh-rgds/bananaos (banana-native-ports/scripts/prepare-sdk.sh), the
# same values the workflow verifies before calling this script.
BOOTLIN_ROOT="${BANANA_BOOTLIN_ROOT:-}"
FIRMWARE_URL="https://github.com/JorreFog/BananaLinux/releases/download/v0.5.0/banana-rgds-plus.img.gz"
FIRMWARE_SHA256="900177637ebcd466acf9c72ede0e5cbc2123fa3a4b8eb86cbe8c9bc33f097422"
SDL2_TARBALL="SDL2-2.32.10.tar.gz"
SDL2_URL="https://www.libsdl.org/release/$SDL2_TARBALL"
SDL2_SHA256="5f5993c530f084535c65a6879e9b26ad441169b3e25d789d83287040a9ca5165"

if [[ -z "$BOOTLIN_ROOT" || ! -x "$BOOTLIN_ROOT/bin/aarch64-linux-gcc" ]]; then
    echo "ERROR: BANANA_BOOTLIN_ROOT must point to the SHA-256 verified Bootlin AArch64 toolchain" >&2
    exit 1
fi
SYSROOT="$BOOTLIN_ROOT/aarch64-buildroot-linux-gnu/sysroot"
if [[ ! -d "$SYSROOT/usr/include" ]]; then
    echo "ERROR: Bootlin sysroot not found in $SYSROOT" >&2
    exit 1
fi

# Hardcode the cross toolchain: ignore any host CC/CXX inherited from the
# runner or from a parent shell.
export PATH="$BOOTLIN_ROOT/bin:$PATH"
export CC="$BOOTLIN_ROOT/bin/aarch64-linux-gcc"
export CXX="$BOOTLIN_ROOT/bin/aarch64-linux-g++"
export AR="$BOOTLIN_ROOT/bin/aarch64-linux-ar"
export RANLIB="$BOOTLIN_ROOT/bin/aarch64-linux-ranlib"
export STRIP="$BOOTLIN_ROOT/bin/aarch64-linux-strip"
export PKG_CONFIG_SYSROOT_DIR="$PREFIX"
export PKG_CONFIG_LIBDIR="$PREFIX/lib/pkgconfig:$PREFIX/share/pkgconfig:$SYSROOT/usr/lib/pkgconfig"

mkdir -p "$PREFIX" "$PREFIX/lib" "$PREFIX/include" "$PREFIX/lib/pkgconfig" \
    "$PREFIX/share/pkgconfig" "$SRC_DIR" "$BUILD_DIR"

# Toolchain file used by every CMake-based dependency build. CMAKE_SYSROOT
# makes GCC search the Bootlin sysroot instead of the x86_64 host.
TOOLCHAIN_FILE="$BUILD_DIR/banana-deps-cross.cmake"
cat > "$TOOLCHAIN_FILE" <<EOF
set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR aarch64)
set(CMAKE_C_COMPILER "$CC")
set(CMAKE_CXX_COMPILER "$CXX")
set(CMAKE_AR "$AR" CACHE FILEPATH "ar")
set(CMAKE_RANLIB "$RANLIB" CACHE FILEPATH "ranlib")
set(CMAKE_STRIP "$STRIP" CACHE FILEPATH "strip")
set(CMAKE_SYSROOT "$SYSROOT")
set(CMAKE_C_FLAGS_INIT "$ARCH_FLAGS -O2 --sysroot=$SYSROOT")
set(CMAKE_CXX_FLAGS_INIT "$ARCH_FLAGS -O2 --sysroot=$SYSROOT")
set(CMAKE_FIND_ROOT_PATH "$PREFIX" "$SYSROOT")
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
set(SDL2_DIR "$PREFIX/lib/cmake/SDL2" CACHE PATH "SDL2 CMake config dir")
EOF

fetch() {
    local name="$1" url="$2" sha="${3:-}"
    if [[ ! -f "$SRC_DIR/$name" ]]; then
        echo "==> Downloading $name"
        curl -fsSL --retry 3 -o "$SRC_DIR/$name.part" "$url"
        if [[ -n "$sha" ]]; then
            printf '%s  %s\n' "$sha" "$SRC_DIR/$name.part" | sha256sum -c -
        fi
        mv "$SRC_DIR/$name.part" "$SRC_DIR/$name"
    elif [[ -n "$sha" ]]; then
        printf '%s  %s\n' "$sha" "$SRC_DIR/$name" | sha256sum -c -
    fi
}

cmake_build() {
    local name="$1" src="$2"
    shift 2
    local bdir="$BUILD_DIR/$name"
    rm -rf "$bdir"
    CFLAGS="${CFLAGS:-} -I$PREFIX/include" \
    CXXFLAGS="${CXXFLAGS:-} -I$PREFIX/include" \
    LDFLAGS="${LDFLAGS:-} -L$PREFIX/lib" \
    cmake -S "$src" -B "$bdir" -G Ninja \
        -DCMAKE_TOOLCHAIN_FILE="$TOOLCHAIN_FILE" \
        -DCMAKE_INSTALL_PREFIX="$PREFIX" \
        -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_POSITION_INDEPENDENT_CODE=ON \
        -DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
        "$@"
    cmake --build "$bdir" -j"$JOBS"
    cmake --install "$bdir"
}

# ---------------------------------------------------------------------------
# Device-provided shared libraries and architecture-independent headers.
# They must be AArch64: the host's libSDL2/libGLESv2 cannot be linked into the
# target ELF on an x86_64 runner.
# ---------------------------------------------------------------------------
RUNTIME_DIR="$PREFIX/runtime/usr"
# unsquashfs recreates the archive's leading "usr/" under -d, so the extraction
# destination must be the parent of RUNTIME_DIR, otherwise the libraries land
# in runtime/usr/usr/lib and the checks below (and the CMake toolchain) fail.
SDL_SDK_ROOT="${RUNTIME_DIR%/usr}"
if [[ ! -f "$RUNTIME_DIR/lib/libSDL2-2.0.so.0" || ! -f "$RUNTIME_DIR/lib/libGLESv2.so.2" ]]; then
    fetch "banana-rgds-plus.img.gz" "$FIRMWARE_URL" "$FIRMWARE_SHA256"
    card="$(mktemp "${TMPDIR:-/tmp}/soh-banana-firmware.XXXXXX")"
    trap 'rm -f -- "$card"' EXIT
    gzip -dc "$SRC_DIR/banana-rgds-plus.img.gz" | cp --sparse=always /dev/stdin "$card"
    offset="$(sfdisk -J "$card" | python3 -c 'import json,sys; t=json.load(sys.stdin)["partitiontable"]; print(t["partitions"][1]["start"]*t["sectorsize"])')"
    mkdir -p "$SDL_SDK_ROOT"
    unsquashfs -f -no-progress -o "$offset" -d "$SDL_SDK_ROOT" "$card" \
        'usr/lib/libSDL2-2.0.so*' 'usr/lib/libSDL2.so' \
        'usr/lib/libEGL.so*' 'usr/lib/libGLESv2.so*' \
        'usr/lib/libgallium-25.0.7.so' 'usr/lib/libgbm.so*' \
        'usr/lib/libdrm.so*' 'usr/lib/libz.so*'
    rm -f -- "$card"
    trap - EXIT
fi
test -f "$RUNTIME_DIR/lib/libSDL2-2.0.so.0"
test -f "$RUNTIME_DIR/lib/libGLESv2.so.2"

# SDL2 headers come from the same public upstream tarball as prepare-sdk.sh.
if [[ ! -f "$PREFIX/include/SDL2/SDL.h" ]]; then
    fetch "$SDL2_TARBALL" "$SDL2_URL" "$SDL2_SHA256"
    rm -rf "$BUILD_DIR/SDL2-2.32.10"
    tar -xzf "$SRC_DIR/$SDL2_TARBALL" -C "$BUILD_DIR"
    mkdir -p "$PREFIX/include/SDL2"
    cp -a "$BUILD_DIR/SDL2-2.32.10/include/." "$PREFIX/include/SDL2/"
fi

# Khronos headers are architecture independent; libegl-dev/libgles-dev on the
# x86_64 runner supply only these headers, never a host shared library.
for _hdr in EGL GLES2 GLES3 KHR; do
    if [[ -d "/usr/include/$_hdr" && ! -d "$PREFIX/include/$_hdr" ]]; then
        cp -a "/usr/include/$_hdr" "$PREFIX/include/$_hdr"
    fi
done

# SDL2 package config: re-export the device .so so find_package(SDL2) resolves
# an AArch64 library with SONAME libSDL2-2.0.so.0.
SDL2_SO="$RUNTIME_DIR/lib/libSDL2-2.0.so.0"
mkdir -p "$PREFIX/lib/cmake/SDL2"
cat > "$PREFIX/lib/cmake/SDL2/SDL2Config.cmake" <<EOF
set(SDL2_FOUND TRUE)
set(SDL2_VERSION "2.32.10")
set(SDL2_INCLUDE_DIR "$PREFIX/include/SDL2")
set(SDL2_INCLUDE_DIRS "$PREFIX/include/SDL2")
set(SDL2_LIBRARIES "$SDL2_SO")
if(NOT TARGET SDL2::SDL2)
    add_library(SDL2::SDL2 SHARED IMPORTED)
    set_target_properties(SDL2::SDL2 PROPERTIES
        IMPORTED_LOCATION "$SDL2_SO"
        IMPORTED_SONAME "libSDL2-2.0.so.0"
        INTERFACE_INCLUDE_DIRECTORIES "$PREFIX/include/SDL2")
endif()
if(NOT TARGET SDL2::SDL2main)
    add_library(SDL2::SDL2main INTERFACE IMPORTED)
endif()
EOF
cat > "$PREFIX/lib/cmake/SDL2/SDL2ConfigVersion.cmake" <<'EOF'
set(PACKAGE_VERSION "2.32.10")
if(PACKAGE_VERSION VERSION_LESS PACKAGE_FIND_VERSION)
    set(PACKAGE_VERSION_COMPATIBLE FALSE)
else()
    set(PACKAGE_VERSION_COMPATIBLE TRUE)
    if(PACKAGE_FIND_VERSION STREQUAL PACKAGE_VERSION)
        set(PACKAGE_VERSION_EXACT TRUE)
    endif()
endif()
EOF
for _lib in "$RUNTIME_DIR"/lib/libSDL2.so*; do
    ln -sfn "$_lib" "$PREFIX/lib/$(basename "$_lib")"
done

# ---------------------------------------------------------------------------
# Static dependencies, all cross-compiled against the Bootlin sysroot.
# ---------------------------------------------------------------------------

# 1. zlib (static only: libzip's config pulls ZLIB::ZLIB transitively)
if [[ ! -f "$PREFIX/lib/libz.a" ]]; then
    fetch "zlib-1.3.1.tar.gz" "https://zlib.net/fossils/zlib-1.3.1.tar.gz"
    rm -rf "$BUILD_DIR/zlib-1.3.1"
    tar -xzf "$SRC_DIR/zlib-1.3.1.tar.gz" -C "$BUILD_DIR"
    cmake_build "zlib" "$BUILD_DIR/zlib-1.3.1" -DZLIB_BUILD_EXAMPLES=OFF
    rm -f "$PREFIX"/lib/libz.so*
fi

# 2. bzip2 (libzip backend)
if [[ ! -f "$PREFIX/lib/libbz2.a" ]]; then
    fetch "bzip2-1.0.8.tar.gz" "https://sourceware.org/pub/bzip2/bzip2-1.0.8.tar.gz"
    rm -rf "$BUILD_DIR/bzip2-1.0.8"
    tar -xzf "$SRC_DIR/bzip2-1.0.8.tar.gz" -C "$BUILD_DIR"
    make -C "$BUILD_DIR/bzip2-1.0.8" -j"$JOBS" \
        CC="$CC" AR="$AR" RANLIB="$RANLIB" \
        CFLAGS="--sysroot=$SYSROOT -O2 -fPIC $ARCH_FLAGS -D_FILE_OFFSET_BITS=64" \
        libbz2.a
    install -Dm644 "$BUILD_DIR/bzip2-1.0.8/bzlib.h" "$PREFIX/include/bzlib.h"
    install -Dm644 "$BUILD_DIR/bzip2-1.0.8/libbz2.a" "$PREFIX/lib/libbz2.a"
fi

# 3. libzip 1.11.x: the device only has libzip.so.5, so never link its .so.4.
if [[ ! -f "$PREFIX/lib/libzip.a" ]]; then
    fetch "libzip-1.11.3.tar.gz" "https://libzip.org/download/libzip-1.11.3.tar.gz"
    rm -rf "$BUILD_DIR/libzip-1.11.3"
    tar -xzf "$SRC_DIR/libzip-1.11.3.tar.gz" -C "$BUILD_DIR"
    cmake_build "libzip" "$BUILD_DIR/libzip-1.11.3" \
        -DBUILD_SHARED_LIBS=OFF \
        -DZLIB_INCLUDE_DIR="$PREFIX/include" -DZLIB_LIBRARY="$PREFIX/lib/libz.a" \
        -DBZIP2_INCLUDE_DIR="$PREFIX/include" \
        -DBZIP2_LIBRARIES="$PREFIX/lib/libbz2.a" \
        -DBZIP2_LIBRARY_RELEASE="$PREFIX/lib/libbz2.a" \
        -DENABLE_BZIP2=ON -DENABLE_ZSTD=OFF -DENABLE_LZMA=OFF \
        -DENABLE_OPENSSL=OFF -DENABLE_GNUTLS=OFF -DENABLE_MBEDTLS=OFF \
        -DBUILD_TOOLS=OFF -DBUILD_REGRESS=OFF -DBUILD_EXAMPLES=OFF -DBUILD_DOC=OFF \
        -DBUILD_OSSFUZZ=OFF
    rm -f "$PREFIX"/lib/libzip.so*
fi

# 4-6. Ogg / Vorbis / Opus / OpusFile (audio decoding)
if [[ ! -f "$PREFIX/lib/libogg.a" ]]; then
    fetch "libogg-1.3.5.tar.gz" "https://downloads.xiph.org/releases/ogg/libogg-1.3.5.tar.gz"
    rm -rf "$BUILD_DIR/libogg-1.3.5"
    tar -xzf "$SRC_DIR/libogg-1.3.5.tar.gz" -C "$BUILD_DIR"
    cmake_build "libogg" "$BUILD_DIR/libogg-1.3.5" \
        -DBUILD_SHARED_LIBS=OFF -DINSTALL_DOCS=OFF
    rm -f "$PREFIX"/lib/libogg.so*
fi

if [[ ! -f "$PREFIX/lib/libvorbis.a" ]]; then
    fetch "libvorbis-1.3.7.tar.gz" "https://downloads.xiph.org/releases/vorbis/libvorbis-1.3.7.tar.gz"
    rm -rf "$BUILD_DIR/libvorbis-1.3.7"
    tar -xzf "$SRC_DIR/libvorbis-1.3.7.tar.gz" -C "$BUILD_DIR"
    sed -i 's/cmake_minimum_required(VERSION 2.8.12)/cmake_minimum_required(VERSION 3.5)/' \
        "$BUILD_DIR/libvorbis-1.3.7/CMakeLists.txt"
    cmake_build "libvorbis" "$BUILD_DIR/libvorbis-1.3.7" \
        -DBUILD_SHARED_LIBS=OFF \
        -DOGG_INCLUDE_DIR="$PREFIX/include" -DOGG_LIBRARY="$PREFIX/lib/libogg.a"
    rm -f "$PREFIX"/lib/libvorbis*.so*
fi

if [[ ! -f "$PREFIX/lib/libopus.a" ]]; then
    fetch "opus-1.5.2.tar.gz" "https://downloads.xiph.org/releases/opus/opus-1.5.2.tar.gz"
    rm -rf "$BUILD_DIR/opus-1.5.2"
    tar -xzf "$SRC_DIR/opus-1.5.2.tar.gz" -C "$BUILD_DIR"
    cmake_build "opus" "$BUILD_DIR/opus-1.5.2" \
        -DBUILD_SHARED_LIBS=OFF -DOPUS_BUILD_TESTING=OFF -DOPUS_BUILD_PROGRAMS=OFF
    rm -f "$PREFIX"/lib/libopus.so*
fi

if [[ ! -f "$PREFIX/lib/libopusfile.a" ]]; then
    fetch "opusfile-0.12.tar.gz" "https://downloads.xiph.org/releases/opus/opusfile-0.12.tar.gz"
    rm -rf "$BUILD_DIR/opusfile-0.12"
    tar -xzf "$SRC_DIR/opusfile-0.12.tar.gz" -C "$BUILD_DIR"
    (
        cd "$BUILD_DIR/opusfile-0.12"
        DEPS_CFLAGS="-I$PREFIX/include -I$PREFIX/include/opus -O2 -fPIC $ARCH_FLAGS --sysroot=$SYSROOT" \
        DEPS_LIBS="-L$PREFIX/lib -lopus -logg -lm" \
        CFLAGS="-O2 -fPIC $ARCH_FLAGS --sysroot=$SYSROOT -I$PREFIX/include -I$PREFIX/include/opus" \
        LDFLAGS="-L$PREFIX/lib --sysroot=$SYSROOT" \
        ./configure --host=aarch64-linux-gnu --build=x86_64-pc-linux-gnu \
            --prefix="$PREFIX" \
            --disable-shared --enable-static --disable-http --disable-doc --disable-examples
        make -j"$JOBS"
        make install
    )
    rm -f "$PREFIX"/lib/libopusfile*.so* "$PREFIX"/lib/libopusurl*.so*
fi

# 7. tinyxml2 >= 10 (CMake config required by libultraship)
if [[ ! -f "$PREFIX/lib/libtinyxml2.a" ]]; then
    fetch "tinyxml2-10.0.0.tar.gz" \
        "https://github.com/leethomason/tinyxml2/archive/refs/tags/10.0.0.tar.gz"
    rm -rf "$BUILD_DIR/tinyxml2-10.0.0"
    tar -xzf "$SRC_DIR/tinyxml2-10.0.0.tar.gz" -C "$BUILD_DIR"
    cmake_build "tinyxml2" "$BUILD_DIR/tinyxml2-10.0.0" \
        -DBUILD_SHARED_LIBS=OFF -Dtinyxml2_BUILD_TESTING=OFF
    rm -f "$PREFIX"/lib/libtinyxml2.so*
fi

# 8. nlohmann_json (header only, but Shipwright wants its CMake package config)
if [[ ! -f "$PREFIX/include/nlohmann/json.hpp" ]]; then
    fetch "json-3.11.3.tar.gz" \
        "https://github.com/nlohmann/json/archive/refs/tags/v3.11.3.tar.gz"
    rm -rf "$BUILD_DIR/json-3.11.3"
    tar -xzf "$SRC_DIR/json-3.11.3.tar.gz" -C "$BUILD_DIR"
    cmake_build "json" "$BUILD_DIR/json-3.11.3" -DJSON_BuildTests=OFF
fi

# 9. SDL2_net 2.2: the host's shared lib has SONAME libSDL2_net-2.0.so.0,
#    which is not present on BananaOS. Static only, built against the device
#    SDL2 headers and the AArch64 SDL2 config above.
if [[ ! -f "$PREFIX/lib/libSDL2_net.a" ]]; then
    fetch "SDL2_net-2.2.0.tar.gz" \
        "https://github.com/libsdl-org/SDL_net/releases/download/release-2.2.0/SDL2_net-2.2.0.tar.gz"
    rm -rf "$BUILD_DIR/SDL2_net-2.2.0"
    tar -xzf "$SRC_DIR/SDL2_net-2.2.0.tar.gz" -C "$BUILD_DIR"
    cmake_build "SDL2_net" "$BUILD_DIR/SDL2_net-2.2.0" \
        -DBUILD_SHARED_LIBS=OFF -DSDL2NET_SAMPLES=OFF
    rm -f "$PREFIX"/lib/libSDL2_net.so*
    install -Dm644 "$BUILD_DIR/SDL2_net-2.2.0/SDL_net.h" \
        "$PREFIX/include/SDL2/SDL_net.h"
fi

# Upstream SDL2_net 2.2.0 installs only SDL2_net::SDL2_net-static, but
# soh/CMakeLists.txt links SDL2_net::SDL2_net. Add the alias (same fix as the
# functional local port) and keep it idempotent.
SDL2_NET_CONFIG="$PREFIX/lib/cmake/SDL2_net/SDL2_netConfig.cmake"
if [[ -f "$SDL2_NET_CONFIG" ]] && \
   ! grep -q 'SDL2_net::SDL2_net ALIAS' "$SDL2_NET_CONFIG"; then
    cat >> "$SDL2_NET_CONFIG" <<'EOF'

if(TARGET SDL2_net::SDL2_net-static AND NOT TARGET SDL2_net::SDL2_net)
    add_library(SDL2_net::SDL2_net ALIAS SDL2_net::SDL2_net-static)
endif()
EOF
fi

# 10. libpng (static; used by asset tooling, not needed as a runtime .so)
if [[ ! -f "$PREFIX/lib/libpng16.a" && ! -f "$PREFIX/lib/libpng.a" ]]; then
    fetch "libpng-1.6.47.tar.gz" "https://download.sourceforge.net/libpng/libpng-1.6.47.tar.gz"
    rm -rf "$BUILD_DIR/libpng-1.6.47"
    tar -xzf "$SRC_DIR/libpng-1.6.47.tar.gz" -C "$BUILD_DIR"
    cmake_build "libpng" "$BUILD_DIR/libpng-1.6.47" \
        -DPNG_SHARED=OFF -DPNG_STATIC=ON -DPNG_TESTS=OFF -DPNG_TOOLS=OFF \
        -DZLIB_INCLUDE_DIR="$PREFIX/include" -DZLIB_LIBRARY="$PREFIX/lib/libz.a"
    rm -f "$PREFIX"/lib/libpng*.so*
fi

# Fail fast if any shared copy of a statically-provided dependency survived.
if compgen -G "$PREFIX/lib/libzip.so*" >/dev/null || \
   compgen -G "$PREFIX/lib/libSDL2_net.so*" >/dev/null || \
   compgen -G "$PREFIX/lib/libogg.so*" >/dev/null || \
   compgen -G "$PREFIX/lib/libvorbis*.so*" >/dev/null || \
   compgen -G "$PREFIX/lib/libopusfile*.so*" >/dev/null || \
   compgen -G "$PREFIX/lib/libz.so*" >/dev/null || \
   compgen -G "$PREFIX/lib/libbz2.so*" >/dev/null; then
    echo "ERROR: a shared static-dep artifact leaked into $PREFIX/lib" >&2
    exit 1
fi

# Every static archive must really be AArch64, not an x86_64 host artifact.
# `file` on an ar archive only reports "current ar archive", so inspect one
# member object instead.
CHECK_DIR="$(mktemp -d "${TMPDIR:-/tmp}/soh-banana-arch-check.XXXXXX")"
trap 'rm -rf -- "$CHECK_DIR"' EXIT
for _a in libz.a libbz2.a libzip.a libogg.a libvorbis.a libopus.a \
          libopusfile.a libtinyxml2.a libSDL2_net.a; do
    test -f "$PREFIX/lib/$_a" || { echo "ERROR: missing $_a" >&2; exit 1; }
    ( cd "$CHECK_DIR" && rm -f -- ./*.o && ar x "$PREFIX/lib/$_a" )
    _obj="$(find "$CHECK_DIR" -maxdepth 1 -name '*.o' -print -quit)"
    test -n "$_obj" || { echo "ERROR: $_a has no object members" >&2; exit 1; }
    file "$_obj" | grep -Eq 'ELF 64-bit.*(ARM aarch64|AArch64)' || {
        echo "ERROR: $_a was not built by the AArch64 cross compiler" >&2
        exit 1
    }
done
rm -rf -- "$CHECK_DIR"
trap - EXIT

echo "==> AArch64 static deps ready in $PREFIX (cross toolchain: $BOOTLIN_ROOT)"
