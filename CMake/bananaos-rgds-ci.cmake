# CI toolchain for the BananaOS RG DS / RG DS Plus AArch64 build.
#
# All third-party libraries and CMake packages are resolved ONLY from the
# static dependency prefix produced by
# linux-build-deps/build-bananaos-static-deps.sh. This prevents the Ubuntu ARM
# runner from silently linking host shared libraries that do not exist on the
# device (libzip.so.4, libSDL2_net-2.0.so.0, libogg.so.0, libvorbisfile.so.3,
# libopusfile.so.0, libz.so.1, libbz2.so.1.0).
#
# The two libraries that ARE on the device (libSDL2-2.0.so.0 and
# libGLESv2.so.2) are re-exported from the prefix by the deps script and are
# intentionally kept dynamic.

set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR aarch64)

set(BANANA_STATIC_DEPS "$ENV{GITHUB_WORKSPACE}/banana-static-deps"
    CACHE PATH "Prefix with the AArch64 static dependencies")
if(NOT EXISTS "${BANANA_STATIC_DEPS}/lib/libzip.a" OR
   NOT EXISTS "${BANANA_STATIC_DEPS}/lib/libSDL2_net.a")
    message(FATAL_ERROR
        "Static BananaOS deps missing in ${BANANA_STATIC_DEPS}. "
        "Run bash linux-build-deps/build-bananaos-static-deps.sh first.")
endif()

set(CMAKE_FIND_ROOT_PATH "${BANANA_STATIC_DEPS}")
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)  # cmake, python, ninja from PATH
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)   # never link a host .so
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)   # never use host headers
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)   # never use host CMake configs

set(ENV{PKG_CONFIG_SYSROOT_DIR} "${BANANA_STATIC_DEPS}")
set(ENV{PKG_CONFIG_LIBDIR}
    "${BANANA_STATIC_DEPS}/lib/pkgconfig:${BANANA_STATIC_DEPS}/share/pkgconfig")

set(CMAKE_C_FLAGS_INIT "-mcpu=cortex-a55 -O2")
set(CMAKE_CXX_FLAGS_INIT "-mcpu=cortex-a55 -O2")
