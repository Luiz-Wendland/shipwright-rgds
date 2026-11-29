#!/usr/bin/env bash
# Build every third-party library that BananaOS does not ship, as AArch64
# *static* libraries, from public source tarballs.
#
# This is the CI equivalent of bananaos/build-deps-arm64.sh from the local
# functional port: instead of extract-and-link against a firmware/SDK tree, we
# compile the same versions into a self-contained prefix and force CMake to
# resolve packages only from that prefix (see CMake/bananaos-rgds-ci.cmake).
# The resulting soh.elf keeps only the two shared libraries that actually exist
# on the device: libSDL2-2.0.so.0 and libGLESv2.so.2.
#
# No ROM, save, firmware image, vendor SDK or private source is used.
set -euo pipefail

PREFIX="${1:-${GITHUB_WORKSPACE:-$PWD}/banana-static-deps}"
SRC_DIR="${BANANA_DEPS_SRC:-${TMPDIR:-/tmp}/soh-banana-deps-src}"
BUILD_DIR="${BANANA_DEPS_BUILD:-${TMPDIR:-/tmp}/soh-banana-deps-build}"
JOBS="${BANANA_DEPS_JOBS:-$(nproc)}"
ARCH_FLAGS="${BANANA_DEPS_ARCH_FLAGS:--mcpu=cortex-a55}"

export CC="${CC:-cc}"
export CXX="${CXX:-c++}"
export AR="${AR:-ar}"
export RANLIB="${RANLIB:-ranlib}"

mkdir -p "$PREFIX" "$PREFIX/lib" "$PREFIX/include" "$PREFIX/lib/pkgconfig" \
    "$PREFIX/share/pkgconfig" "$SRC_DIR" "$BUILD_DIR"

fetch() {
    local name="$1" url="$2"
    if [[ ! -f "$SRC_DIR/$name" ]]; then
        echo "==> Downloading $name"
        curl -fsSL --retry 3 -o "$SRC_DIR/$name.part" "$url"
        mv "$SRC_DIR/$name.part" "$SRC_DIR/$name"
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
        -DCMAKE_INSTALL_PREFIX="$PREFIX" \
        -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_POSITION_INDEPENDENT_CODE=ON \
        -DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
        "$@"
    cmake --build "$bdir" -j"$JOBS"
    cmake --install "$bdir"
}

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
        CFLAGS="-O2 -fPIC $ARCH_FLAGS -D_FILE_OFFSET_BITS=64" libbz2.a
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
        -DENABLE_BZIP2=ON -DENABLE_ZSTD=OFF -DENABLE_LZMA=OFF \
        -DENABLE_OPENSSL=OFF -DENABLE_GNUTLS=OFF -DENABLE_MBEDTLS=OFF \
        -DBUILD_TOOLS=OFF -DBUILD_REGRESS=OFF -DBUILD_EXAMPLES=OFF -DBUILD_DOC=OFF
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
        DEPS_CFLAGS="-I$PREFIX/include -I$PREFIX/include/opus -O2 -fPIC $ARCH_FLAGS" \
        DEPS_LIBS="-L$PREFIX/lib -lopus -logg -lm" \
        CFLAGS="-O2 -fPIC $ARCH_FLAGS -I$PREFIX/include -I$PREFIX/include/opus" \
        LDFLAGS="-L$PREFIX/lib" \
        ./configure --prefix="$PREFIX" \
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
#    which is not present on BananaOS. Static only.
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
        -DPNG_SHARED=OFF -DPNG_STATIC=ON -DPNG_TESTS=OFF -DPNG_TOOLS=OFF
    rm -f "$PREFIX"/lib/libpng*.so*
fi

# 11. Architecture-independent Khronos headers (public mesa dev packages).
#     The runtime libGLESv2.so.2/libEGL.so.1 stay dynamic: they are present on
#     the device. Only the headers need to be visible to the compiler.
for _hdr in EGL GLES2 GLES3 KHR; do
    if [[ -d "/usr/include/$_hdr" && ! -d "$PREFIX/include/$_hdr" ]]; then
        cp -a "/usr/include/$_hdr" "$PREFIX/include/$_hdr"
    fi
done

# 12. SDL2 itself remains a device-provided shared library, but with
#     CMAKE_FIND_ROOT_PATH_MODE_PACKAGE=ONLY the runner's SDL2 CMake package is
#     hidden from the main build. Re-export it from our prefix, using the host
#     paths discovered via pkg-config. The imported library is a symlink to the
#     distro .so, so its SONAME stays libSDL2-2.0.so.0 (available on device).
SDL2_INC="$(pkg-config --variable=includedir sdl2)"
SDL2_LIBDIR="$(pkg-config --variable=libdir sdl2)"
SDL2_VERSION="$(pkg-config --modversion sdl2)"
SDL2_SO="$(find "$SDL2_LIBDIR" -maxdepth 1 -name 'libSDL2.so' -print -quit)"
if [[ -z "$SDL2_INC" || -z "$SDL2_SO" ]]; then
    echo "ERROR: libsdl2-dev not installed (pkg-config sdl2)" >&2
    exit 1
fi

mkdir -p "$PREFIX/include/SDL2"
cp -a "$SDL2_INC/." "$PREFIX/include/SDL2/"
if [[ ! -f "$BUILD_DIR/SDL2_net-2.2.0/SDL_net.h" ]]; then
    fetch "SDL2_net-2.2.0.tar.gz" \
        "https://github.com/libsdl-org/SDL_net/releases/download/release-2.2.0/SDL2_net-2.2.0.tar.gz"
    rm -rf "$BUILD_DIR/SDL2_net-2.2.0"
    tar -xzf "$SRC_DIR/SDL2_net-2.2.0.tar.gz" -C "$BUILD_DIR"
fi
install -Dm644 "$BUILD_DIR/SDL2_net-2.2.0/SDL_net.h" "$PREFIX/include/SDL2/SDL_net.h"

# Keep the symlink chain so both -lSDL2 and the SONAME resolve from the prefix.
for _lib in "$SDL2_LIBDIR"/libSDL2.so*; do
    ln -sfn "$_lib" "$PREFIX/lib/$(basename "$_lib")"
done

mkdir -p "$PREFIX/lib/cmake/SDL2"
cat > "$PREFIX/lib/cmake/SDL2/SDL2Config.cmake" <<EOF
set(SDL2_FOUND TRUE)
set(SDL2_VERSION "$SDL2_VERSION")
set(SDL2_INCLUDE_DIR "$PREFIX/include/SDL2")
set(SDL2_INCLUDE_DIRS "$PREFIX/include/SDL2")
set(SDL2_LIBRARIES "$SDL2_SO")
if(NOT TARGET SDL2::SDL2)
    add_library(SDL2::SDL2 SHARED IMPORTED)
    set_target_properties(SDL2::SDL2 PROPERTIES
        IMPORTED_LOCATION "$SDL2_SO"
        INTERFACE_INCLUDE_DIRECTORIES "$PREFIX/include/SDL2")
endif()
if(NOT TARGET SDL2::SDL2main)
    add_library(SDL2::SDL2main INTERFACE IMPORTED)
endif()
EOF
cat > "$PREFIX/lib/cmake/SDL2/SDL2ConfigVersion.cmake" <<EOF
set(PACKAGE_VERSION "$SDL2_VERSION")
if(PACKAGE_VERSION VERSION_LESS PACKAGE_FIND_VERSION)
    set(PACKAGE_VERSION_COMPATIBLE FALSE)
else()
    set(PACKAGE_VERSION_COMPATIBLE TRUE)
    if(PACKAGE_FIND_VERSION STREQUAL PACKAGE_VERSION)
        set(PACKAGE_VERSION_EXACT TRUE)
    endif()
endif()
EOF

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

echo "==> AArch64 static deps ready in $PREFIX"
