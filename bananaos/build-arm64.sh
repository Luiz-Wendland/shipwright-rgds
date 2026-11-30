#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
REPO_DIR="$(cd -- "$SCRIPT_DIR/.." && pwd)"
BUILD_DIR="${SOH_BUILD_DIR:-$REPO_DIR/build-arm64}"
DIST_DIR="${SOH_DIST_DIR:-$REPO_DIR/dist/SoH}"
ASSETS_DIR="${SOH_ASSETS_DIR:-$REPO_DIR/../soh-rgds-assets}"
SDK_DIR="${BANANA_SDK_DIR:-$REPO_DIR/../banana-native-ports}"
SDL_LIB_DIR="${BANANA_SDL_LIB_DIR:-$SDK_DIR/build/sdl-sdk/runtime/usr/lib}"
RUNTIME_DIR="$SCRIPT_DIR/sysroot-deps/lib-runtime"
RUNTIME_LIB_DIR="$RUNTIME_DIR/usr/lib"
GL_HEADER_SOURCE="${BANANA_GL_HEADERS:-/usr/include}"
GL_HEADERS="$SCRIPT_DIR/sysroot-deps/include"
FIRMWARE="${BANANA_FIRMWARE_IMAGE:-$SDK_DIR/images/banana-rgds-plus.img.gz}"
STRIP="${BANANA_STRIP:-$SDK_DIR/build/bootlin/bin/aarch64-linux-strip}"

for asset in oot.o2r soh.o2r; do
    if [[ ! -s "$ASSETS_DIR/$asset" ]]; then
        printf 'Missing archive %s\n' "$ASSETS_DIR/$asset" >&2
        exit 1
    fi
done

if [[ ! -f "$SDL_LIB_DIR/libSDL2-2.0.so.0.3200.10" ]]; then
    printf 'Prepare the BananaOS SDL SDK with bash %s/scripts/prepare-sdk.sh --sdl\n' "$SDK_DIR" >&2
    exit 1
fi

# Stage only the architecture-independent Khronos headers in the target include tree.
for header in EGL/egl.h GLES2/gl2.h GLES3/gl3.h KHR/khrplatform.h; do
    if [[ ! -f "$GL_HEADERS/$header" ]]; then
        if [[ ! -f "$GL_HEADER_SOURCE/$header" ]]; then
            printf 'Missing %s. Set BANANA_GL_HEADERS to a Khronos header directory.\n' "$header" >&2
            exit 1
        fi
        mkdir -p "$GL_HEADERS/${header%/*}"
        cp -R "$GL_HEADER_SOURCE/${header%/*}/." "$GL_HEADERS/${header%/*}/"
    fi
done

prepare_runtime_libraries() (
    printf '%s  %s\n' 900177637ebcd466acf9c72ede0e5cbc2123fa3a4b8eb86cbe8c9bc33f097422 "$FIRMWARE" | sha256sum -c -
    local card offset
    card="$(mktemp -t soh-banana-firmware.XXXXXX)"
    trap 'rm -f -- "$card"' EXIT
    gzip -dc "$FIRMWARE" | cp --sparse=always /dev/stdin "$card"
    offset="$(sfdisk -J "$card" | python3 -c 'import json, sys; t = json.load(sys.stdin)["partitiontable"]; print(t["partitions"][1]["start"] * t["sectorsize"])')"
    unsquashfs -f -no-progress -o "$offset" -d "$RUNTIME_DIR" "$card" \
        'usr/lib/libEGL.so*' 'usr/lib/libGLESv2.so*' 'usr/lib/libgallium-25.0.7.so' \
        'usr/lib/libgbm.so*' 'usr/lib/libdrm.so*' 'usr/lib/libz.so*'
)

if [[ ! -f "$RUNTIME_LIB_DIR/libGLESv2.so.2" || ! -f "$RUNTIME_LIB_DIR/libEGL.so.1" ||
      ! -f "$RUNTIME_LIB_DIR/libgallium-25.0.7.so" || ! -f "$RUNTIME_LIB_DIR/libgbm.so.1" ||
      ! -f "$RUNTIME_LIB_DIR/libdrm.so.2" || ! -f "$RUNTIME_LIB_DIR/libz.so.1" ]]; then
    prepare_runtime_libraries
fi

if [[ ! -f "$SCRIPT_DIR/sysroot-deps/lib/libzip.a" ]]; then
    bash "$SCRIPT_DIR/build-deps-arm64.sh"
fi

cmake -S "$REPO_DIR" -B "$BUILD_DIR" -G Ninja \
    -DCMAKE_TOOLCHAIN_FILE="$SCRIPT_DIR/toolchain-aarch64-bananaos.cmake" \
    -DCMAKE_BUILD_TYPE=Release \
    -DSOH_RELEASE_OPT_LEVEL="${SOH_OPT_LEVEL:-2}" \
    -DCMAKE_INTERPROCEDURAL_OPTIMIZATION_RELEASE="${SOH_LTO:-OFF}" \
    -DFETCHCONTENT_FULLY_DISCONNECTED="${SOH_OFFLINE:-OFF}" \
    -DUSE_OPENGLES=1 \
    -DCMAKE_EXE_LINKER_FLAGS="-L$RUNTIME_LIB_DIR -Wl,-rpath-link,$RUNTIME_LIB_DIR" \
    -DCMAKE_SKIP_RPATH=ON \
    -DOPENGL_INCLUDE_DIR="$GL_HEADERS" \
    -DOPENGL_GLES2_INCLUDE_DIR="$GL_HEADERS" \
    -DOPENGL_GLES3_INCLUDE_DIR="$GL_HEADERS" \
    -DOPENGL_egl_LIBRARY="$RUNTIME_LIB_DIR/libEGL.so.1" \
    -DOPENGL_gles2_LIBRARY="$RUNTIME_LIB_DIR/libGLESv2.so.2" \
    -DOPENGL_GLESv2_LIBRARY="$RUNTIME_LIB_DIR/libGLESv2.so.2" \
    -DSOH_DOWNLOAD_GAMECONTROLLER_DB=OFF \
    -DCMAKE_POLICY_VERSION_MINIMUM=3.5

cmake --build "$BUILD_DIR" --target soh -j"${SOH_JOBS:-$(nproc)}"

mkdir -p "$DIST_DIR/soh/lib"
cp -f "$BUILD_DIR/soh/soh.elf" "$DIST_DIR/soh/soh.elf"
"$STRIP" "$DIST_DIR/soh/soh.elf"
cp -f "$SCRIPT_DIR/SoH.sh" "$DIST_DIR/SoH.sh"
chmod +x "$DIST_DIR/SoH.sh" "$DIST_DIR/soh/soh.elf"

# Ship one mapping for the built-in controller and retain the other upstream mappings.
{
    if [[ -f "$BUILD_DIR/gamecontrollerdb.txt" ]]; then
        awk -F, 'NR == FNR { replaced[tolower($1)] = 1; next }
                  !(tolower($1) in replaced)' \
            "$SCRIPT_DIR/rgds-gamecontroller.db" "$BUILD_DIR/gamecontrollerdb.txt"
    fi
    cat "$SCRIPT_DIR/rgds-gamecontroller.db"
} > "$DIST_DIR/soh/gamecontrollerdb.txt.tmp"
mv -f "$DIST_DIR/soh/gamecontrollerdb.txt.tmp" "$DIST_DIR/soh/gamecontrollerdb.txt"
cp -f "$SCRIPT_DIR/shipofharkinian.default.json" "$DIST_DIR/soh/shipofharkinian.default.json"

# Opt-in C-stick profile. These files are inert unless SOH_RGDS_ANALOG=1.
cp -f "$SCRIPT_DIR/rgds-gamecontroller-analog.db" "$DIST_DIR/soh/gamecontrollerdb-analog.txt"
cp -f "$SCRIPT_DIR/shipofharkinian.analog.default.json" "$DIST_DIR/soh/shipofharkinian.analog.default.json"

cp -f "$ASSETS_DIR/oot.o2r" "$ASSETS_DIR/soh.o2r" "$DIST_DIR/soh/"

echo "==> Packaged ARM64 port in $DIST_DIR"
