# CI toolchain for the BananaOS RG DS / RG DS Plus AArch64 build.
#
# The runner is x86_64; target code is produced by the SHA-256 pinned Bootlin
# cross toolchain exported by .github/workflows/build-arm64.yml. The sysroot is
# Bootlin's, so no glibc/arc4random from an Ubuntu ARM host can leak in.
#
# All third-party libraries and CMake packages are resolved ONLY from the
# static dependency prefix produced by
# linux-build-deps/build-bananaos-static-deps.sh, plus the AArch64 runtime
# libraries extracted there from the pinned BananaOS firmware image. This
# prevents the runner from silently linking host shared libraries that do not
# exist on the device (libzip.so.4, libSDL2_net-2.0.so.0, libogg.so.0, ...).
#
# The only libraries kept dynamic are the ones on the device:
# libSDL2-2.0.so.0 and libGLESv2.so.2.

set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR aarch64)

set(BANANA_STATIC_DEPS "$ENV{GITHUB_WORKSPACE}/banana-static-deps"
    CACHE PATH "Prefix with the AArch64 static dependencies")
set(BANANA_BOOTLIN_ROOT "$ENV{BANANA_BOOTLIN_ROOT}"
    CACHE PATH "Root of the SHA-256 verified Bootlin AArch64 toolchain")

if(NOT BANANA_BOOTLIN_ROOT OR
   NOT EXISTS "${BANANA_BOOTLIN_ROOT}/bin/aarch64-linux-gcc")
    message(FATAL_ERROR
        "BANANA_BOOTLIN_ROOT must point to the verified Bootlin AArch64 "
        "toolchain extracted by build-arm64.yml.")
endif()

set(BANANA_BOOTLIN_SYSROOT
    "${BANANA_BOOTLIN_ROOT}/aarch64-buildroot-linux-gnu/sysroot")
if(NOT EXISTS "${BANANA_BOOTLIN_SYSROOT}/usr/include")
    message(FATAL_ERROR
        "Bootlin sysroot missing in ${BANANA_BOOTLIN_SYSROOT}.")
endif()
if(NOT EXISTS "${BANANA_STATIC_DEPS}/lib/libzip.a" OR
   NOT EXISTS "${BANANA_STATIC_DEPS}/lib/libSDL2_net.a" OR
   NOT EXISTS "${BANANA_STATIC_DEPS}/runtime/usr/lib/libGLESv2.so.2")
    message(FATAL_ERROR
        "Static BananaOS deps missing in ${BANANA_STATIC_DEPS}. "
        "Run bash linux-build-deps/build-bananaos-static-deps.sh first.")
endif()

set(BANANA_RUNTIME_LIB "${BANANA_STATIC_DEPS}/runtime/usr/lib")

# Cross compiler from the pinned Bootlin toolchain (source of truth:
# bananaos/toolchain-aarch64-bananaos.cmake), never the x86_64 host compiler.
set(CMAKE_SYSROOT "${BANANA_BOOTLIN_SYSROOT}")
set(CMAKE_C_COMPILER "${BANANA_BOOTLIN_ROOT}/bin/aarch64-linux-gcc")
set(CMAKE_CXX_COMPILER "${BANANA_BOOTLIN_ROOT}/bin/aarch64-linux-g++")
set(CMAKE_AR "${BANANA_BOOTLIN_ROOT}/bin/aarch64-linux-ar" CACHE FILEPATH "ar")
set(CMAKE_RANLIB "${BANANA_BOOTLIN_ROOT}/bin/aarch64-linux-ranlib"
    CACHE FILEPATH "ranlib")
set(CMAKE_STRIP "${BANANA_BOOTLIN_ROOT}/bin/aarch64-linux-strip"
    CACHE FILEPATH "strip")

set(CMAKE_FIND_ROOT_PATH
    "${BANANA_STATIC_DEPS}"
    "${BANANA_BOOTLIN_SYSROOT}"
    "${BANANA_STATIC_DEPS}/runtime/usr"
    "${BANANA_STATIC_DEPS}/include")
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)  # cmake, python, git, ninja from PATH
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)   # never link a host .so
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)   # never use host headers
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)   # never use host CMake configs

set(ENV{PKG_CONFIG_SYSROOT_DIR} "${BANANA_STATIC_DEPS}")
set(ENV{PKG_CONFIG_LIBDIR}
    "${BANANA_STATIC_DEPS}/lib/pkgconfig:${BANANA_STATIC_DEPS}/share/pkgconfig:${BANANA_BOOTLIN_SYSROOT}/usr/lib/pkgconfig")

# ImGui and other targets compile <GLES3/gl3.h> / <opusfile.h> without going
# through FindOpenGL's include dirs; stage the cross-built/arch-independent
# headers from the static prefix on every target compile. Never a host .so.
set(CMAKE_C_FLAGS_INIT "-mcpu=cortex-a55 -O2 --sysroot=${BANANA_BOOTLIN_SYSROOT} -I${BANANA_STATIC_DEPS}/include")
set(CMAKE_CXX_FLAGS_INIT "-mcpu=cortex-a55 -O2 --sysroot=${BANANA_BOOTLIN_SYSROOT} -I${BANANA_STATIC_DEPS}/include")
# -rpath-link only resolves the device .so dependencies at link time; it does
# not write RPATH/RUNPATH into soh.elf (CMAKE_SKIP_RPATH=ON as well).
set(CMAKE_EXE_LINKER_FLAGS_INIT
    "-L${BANANA_RUNTIME_LIB} -Wl,-rpath-link,${BANANA_RUNTIME_LIB} -L${BANANA_STATIC_DEPS}/lib -Wl,-rpath-link,${BANANA_STATIC_DEPS}/lib")
set(CMAKE_SHARED_LINKER_FLAGS_INIT
    "-Wl,-rpath-link,${BANANA_RUNTIME_LIB} -Wl,-rpath-link,${BANANA_STATIC_DEPS}/lib")

# Device-provided shared libraries, exported by the deps script.
set(SDL2_DIR "${BANANA_STATIC_DEPS}/lib/cmake/SDL2" CACHE PATH "SDL2 CMake config dir")
set(SDL2_INCLUDE_DIR "${BANANA_STATIC_DEPS}/include/SDL2" CACHE PATH "SDL2 include dir")
set(SDL2_INCLUDE_DIRS "${SDL2_INCLUDE_DIR}" CACHE PATH "SDL2 include dirs")
set(SDL2_LIBRARY "${BANANA_RUNTIME_LIB}/libSDL2-2.0.so.0" CACHE FILEPATH "SDL2 library")
set(SDL2_LIBRARIES "${SDL2_LIBRARY}" CACHE STRING "SDL2 libraries")

set(OPENGL_INCLUDE_DIR "${BANANA_STATIC_DEPS}/include" CACHE PATH "OpenGL include")
set(OPENGL_GLES2_INCLUDE_DIR "${BANANA_STATIC_DEPS}/include" CACHE PATH "GLES2 include")
set(OPENGL_GLES3_INCLUDE_DIR "${BANANA_STATIC_DEPS}/include" CACHE PATH "GLES3 include")
set(OPENGL_egl_LIBRARY "${BANANA_RUNTIME_LIB}/libEGL.so.1" CACHE FILEPATH "EGL library")
set(OPENGL_gles2_LIBRARY "${BANANA_RUNTIME_LIB}/libGLESv2.so.2" CACHE FILEPATH "GLESv2 library")
set(OPENGL_GLESv2_LIBRARY "${OPENGL_gles2_LIBRARY}" CACHE FILEPATH "GLESv2 library")

# opusfile installs opusfile.h under include/opus. FindOpusFile.cmake's built-in
# hint (/usr/include/opus) is re-rooted by CMAKE_FIND_ROOT_PATH and never sees
# the static prefix, so point it at the cross-built header explicitly.
set(OPUSFILE_INCLUDE_DIR "${BANANA_STATIC_DEPS}/include/opus" CACHE PATH "opusfile include dir")
