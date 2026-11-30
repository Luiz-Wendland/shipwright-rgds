# CMake toolchain for BananaOS (Anbernic RG DS / RG DS Plus, aarch64 Cortex-A55, glibc)

set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR aarch64)

# BANANA_SDK_ROOT must point at a local build of banana-native-ports; it is
# deliberately not defaulted to a personal home-directory path.
if(NOT DEFINED BANANA_SDK_ROOT AND DEFINED ENV{BANANA_SDK_ROOT})
    set(BANANA_SDK_ROOT "$ENV{BANANA_SDK_ROOT}" CACHE PATH "BananaOS native ports build directory")
endif()
if(NOT DEFINED BANANA_SDK_ROOT OR BANANA_SDK_ROOT STREQUAL "")
    message(FATAL_ERROR
        "Set BANANA_SDK_ROOT (env or -D) to the banana-native-ports build directory "
        "before using this toolchain file.")
endif()
set(BANANA_BOOTLIN_ROOT "${BANANA_SDK_ROOT}/bootlin")
set(BANANA_SDL_SDK "${BANANA_SDK_ROOT}/sdl-sdk")
set(BANANA_DEPS_PREFIX "${CMAKE_CURRENT_LIST_DIR}/sysroot-deps")

set(CMAKE_C_COMPILER "${BANANA_BOOTLIN_ROOT}/bin/aarch64-linux-gcc")
set(CMAKE_CXX_COMPILER "${BANANA_BOOTLIN_ROOT}/bin/aarch64-linux-g++")
set(CMAKE_AR "${BANANA_BOOTLIN_ROOT}/bin/aarch64-linux-ar" CACHE FILEPATH "ar")
set(CMAKE_RANLIB "${BANANA_BOOTLIN_ROOT}/bin/aarch64-linux-ranlib" CACHE FILEPATH "ranlib")
set(CMAKE_STRIP "${BANANA_BOOTLIN_ROOT}/bin/aarch64-linux-strip" CACHE FILEPATH "strip")

set(CMAKE_SYSROOT "${BANANA_BOOTLIN_ROOT}/aarch64-buildroot-linux-gnu/sysroot")

set(CMAKE_C_FLAGS_INIT "-mcpu=cortex-a55 -O2")
set(CMAKE_CXX_FLAGS_INIT "-mcpu=cortex-a55 -O2")
set(CMAKE_EXE_LINKER_FLAGS_INIT "-L${BANANA_SDL_SDK}/runtime/usr/lib -L${BANANA_DEPS_PREFIX}/lib -Wl,-rpath-link,${BANANA_SDL_SDK}/runtime/usr/lib -Wl,-rpath-link,${BANANA_DEPS_PREFIX}/lib -Wl,-rpath,/usr/lib -Wl,-rpath,\$ORIGIN/lib")
set(CMAKE_SHARED_LINKER_FLAGS_INIT "-Wl,-rpath-link,${BANANA_SDL_SDK}/runtime/usr/lib -Wl,-rpath-link,${BANANA_DEPS_PREFIX}/lib")

set(CMAKE_FIND_ROOT_PATH
    "${CMAKE_SYSROOT}"
    "${BANANA_SDL_SDK}/headers"
    "${BANANA_SDL_SDK}/runtime/usr"
    "${BANANA_DEPS_PREFIX}"
)

set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)

set(ENV{PKG_CONFIG_SYSROOT_DIR} "${BANANA_DEPS_PREFIX}")
set(ENV{PKG_CONFIG_LIBDIR} "${BANANA_DEPS_PREFIX}/lib/pkgconfig:${BANANA_DEPS_PREFIX}/share/pkgconfig:${CMAKE_SYSROOT}/usr/lib/pkgconfig")

# BananaOS SDL2 2.32.10 (headers from upstream SDL2, runtime .so from BananaOS v0.5.0)
set(SDL2_DIR "${BANANA_DEPS_PREFIX}/lib/cmake/SDL2" CACHE PATH "SDL2 CMake config dir")
set(SDL2_INCLUDE_DIR "${BANANA_SDL_SDK}/headers/include" CACHE PATH "SDL2 include dir")
set(SDL2_INCLUDE_DIRS "${BANANA_SDL_SDK}/headers/include" CACHE PATH "SDL2 include dirs")
set(SDL2_LIBRARY "${BANANA_SDL_SDK}/runtime/usr/lib/libSDL2-2.0.so.0.3200.10" CACHE FILEPATH "SDL2 library")
set(SDL2_LIBRARIES "${SDL2_LIBRARY}" CACHE STRING "SDL2 libraries")
set(SDL2_FOUND TRUE)

# OpenGL ES 3.1 / EGL from BananaOS v0.5.0 runtime
set(OPENGL_GLES2_INCLUDE_DIR "${BANANA_DEPS_PREFIX}/include" CACHE PATH "GLES2 include")
set(OPENGL_GLES3_INCLUDE_DIR "${BANANA_DEPS_PREFIX}/include" CACHE PATH "GLES3 include")
set(OPENGL_INCLUDE_DIR "${BANANA_DEPS_PREFIX}/include" CACHE PATH "OpenGL include")
set(OPENGL_egl_LIBRARY "${BANANA_SDL_SDK}/runtime/usr/lib/libEGL.so.1.0.0" CACHE FILEPATH "EGL library")
set(OPENGL_gles2_LIBRARY "${BANANA_SDL_SDK}/runtime/usr/lib/libGLESv2.so.2.0.0" CACHE FILEPATH "GLESv2 library")
set(OPENGL_GLESv2_LIBRARY "${BANANA_SDL_SDK}/runtime/usr/lib/libGLESv2.so.2.0.0" CACHE FILEPATH "GLESv2 library")
