# Android CMake Toolchain for Zero Hour Reforged
# Usage: cmake -DCMAKE_TOOLCHAIN_FILE=Tools/android.toolchain.cmake -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-34 ...

cmake_minimum_required(VERSION 3.20)

# --- NDK Detection ---
if(NOT DEFINED ENV{ANDROID_NDK_HOME} AND NOT DEFINED ENV{ANDROID_NDK_ROOT})
  message(FATAL_ERROR "ANDROID_NDK_HOME or ANDROID_NDK_ROOT must be set to the NDK root directory (e.g., /opt/android-ndk-r26d)")
endif()

set(ANDROID_NDK $ENV{ANDROID_NDK_HOME})
if(NOT ANDROID_NDK)
  set(ANDROID_NDK $ENV{ANDROID_NDK_ROOT})
endif()

if(NOT EXISTS "${ANDROID_NDK}/build/cmake/android.toolchain.cmake")
  message(FATAL_ERROR "NDK not found at ${ANDROID_NDK}. Expected ${ANDROID_NDK}/build/cmake/android.toolchain.cmake")
endif()

# --- Architecture & API Level ---
set(ANDROID_ABI "arm64-v8a" CACHE STRING "Target ABI (arm64-v8a, armeabi-v7a, x86, x86_64)")
set(ANDROID_PLATFORM "android-34" CACHE STRING "Minimum Android API level (34 = Android 14)")

# Only arm64-v8a is supported for this port
if(NOT ANDROID_ABI STREQUAL "arm64-v8a")
  message(FATAL_ERROR "Only arm64-v8a is supported. Set -DANDROID_ABI=arm64-v8a")
endif()

# --- Include NDK's toolchain ---
include("${ANDROID_NDK}/build/cmake/android.toolchain.cmake")

# --- Compiler Flags for Determinism (matching POSIX builds) ---
# These must be set AFTER including the NDK toolchain
set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -ffp-contract=off -fsigned-char -fno-strict-aliasing -fno-delete-null-pointer-checks")
set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -ffp-contract=off -fsigned-char -fno-strict-aliasing -fno-delete-null-pointer-checks -fexceptions")

# --- Linker Flags ---
set(CMAKE_SHARED_LINKER_FLAGS "${CMAKE_SHARED_LINKER_FLAGS} -Wl,--exclude-libs,ALL")
set(CMAKE_MODULE_LINKER_FLAGS "${CMAKE_MODULE_LINKER_FLAGS} -Wl,--exclude-libs,ALL")

# --- Static linking preferred for portability ---
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)

# --- Android-specific Definitions ---
# ZH_PLATFORM_ANDROID/ZH_PLATFORM_POSIX are set from CMakeLists.txt (CMAKE_SYSTEM_NAME is
# "Android"), which is also what makes the `if(ZH_PLATFORM_ANDROID)` branches there run.  The
# compiler already predefines ANDROID and __ANDROID__; these are the ones only the port needs.
# add_compile_definitions() here would be lost: a toolchain file runs before project(), so the
# directory it writes to is not the project's.
set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -D_RELEASE -DIG_DEBUG_STACKTRACE -DZ_PREFIX")
set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -D_RELEASE -DIG_DEBUG_STACKTRACE -DZ_PREFIX")

# --- SDL3 Configuration for Android ---
set(SDL_STATIC ON CACHE BOOL "" FORCE)
set(SDL_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
set(SDL_TESTS OFF CACHE BOOL "" FORCE)
set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
set(SDL_INSTALL OFF CACHE BOOL "" FORCE)
set(SDL_UNINSTALL OFF CACHE BOOL "" FORCE)
set(SDL_AUDIO OFF CACHE BOOL "" FORCE)      # miniaudio handles audio
set(SDL_RENDER OFF CACHE BOOL "" FORCE)     # We use GPU API directly
set(SDL_CAMERA OFF CACHE BOOL "" FORCE)
set(SDL_JOYSTICK ON CACHE BOOL "" FORCE)    # Gamepad support
set(SDL_HAPTIC ON CACHE BOOL "" FORCE)      # Vibration
set(SDL_HIDAPI ON CACHE BOOL "" FORCE)
set(SDL_POWER ON CACHE BOOL "" FORCE)
set(SDL_SENSOR ON CACHE BOOL "" FORCE)      # Accelerometer/gyroscope
set(SDL_TRAY OFF CACHE BOOL "" FORCE)
set(SDL_OPENGL OFF CACHE BOOL "" FORCE)
set(SDL_OPENGLES OFF CACHE BOOL "" FORCE)
set(SDL_VIDEO ON CACHE BOOL "" FORCE)
set(SDL_GPU ON CACHE BOOL "" FORCE)         # Vulkan backend
set(SDL_DIALOG ON CACHE BOOL "" FORCE)      # Folder picker via SAF

# --- miniaudio: link against AAudio and OpenSL ES ---
# miniaudio.c will be compiled with MA_API=MA_API_AAUDIO | MA_API_OPENSL_ES

# --- FreeType: minimal build ---
set(FT_DISABLE_ZLIB ON CACHE BOOL "" FORCE)
set(FT_DISABLE_BZIP2 ON CACHE BOOL "" FORCE)
set(FT_DISABLE_PNG ON CACHE BOOL "" FORCE)
set(FT_DISABLE_HARFBUZZ ON CACHE BOOL "" FORCE)
set(FT_DISABLE_BROTLI ON CACHE BOOL "" FORCE)

# --- glslang / SPIRV-Cross: static, minimal ---
set(ENABLE_HLSL ON CACHE BOOL "" FORCE)
set(ENABLE_OPT OFF CACHE BOOL "" FORCE)
set(ENABLE_SPIRV ON CACHE BOOL "" FORCE)
set(ENABLE_GLSLANG_BINARIES OFF CACHE BOOL "" FORCE)
set(ENABLE_PCH OFF CACHE BOOL "" FORCE)
set(GLSLANG_TESTS OFF CACHE BOOL "" FORCE)
set(GLSLANG_ENABLE_INSTALL OFF CACHE BOOL "" FORCE)

set(SPIRV_CROSS_CLI OFF CACHE BOOL "" FORCE)
set(SPIRV_CROSS_ENABLE_TESTS OFF CACHE BOOL "" FORCE)
set(SPIRV_CROSS_SHARED OFF CACHE BOOL "" FORCE)
set(SPIRV_CROSS_STATIC ON CACHE BOOL "" FORCE)
set(SPIRV_CROSS_ENABLE_HLSL OFF CACHE BOOL "" FORCE)
set(SPIRV_CROSS_ENABLE_CPP OFF CACHE BOOL "" FORCE)
set(SPIRV_CROSS_ENABLE_REFLECT OFF CACHE BOOL "" FORCE)
set(SPIRV_CROSS_ENABLE_UTIL OFF CACHE BOOL "" FORCE)
set(SPIRV_CROSS_ENABLE_MSL OFF CACHE BOOL "" FORCE)   # No Metal on Android
set(SPIRV_CROSS_ENABLE_GLSL ON CACHE BOOL "" FORCE)
set(SPIRV_CROSS_ENABLE_C_API ON CACHE BOOL "" FORCE)
set(SPIRV_CROSS_SKIP_INSTALL ON CACHE BOOL "" FORCE)

# --- mbedTLS ---
set(MBEDTLS_CONFIG_FILE "\"mbedtls_config.h\"" CACHE STRING "")

# --- FFmpeg: will be cross-compiled separately ---
# See Tools/ffmpeg-build-android.sh

# --- Output Directories ---
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib/${ANDROID_ABI})
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib/${ANDROID_ABI})

# --- Strip Symbols in Release ---
if(CMAKE_BUILD_TYPE STREQUAL "Release")
  set(CMAKE_C_FLAGS_RELEASE "${CMAKE_C_FLAGS_RELEASE} -fvisibility=hidden")
  set(CMAKE_CXX_FLAGS_RELEASE "${CMAKE_CXX_FLAGS_RELEASE} -fvisibility=hidden")
  set(CMAKE_SHARED_LINKER_FLAGS_RELEASE "${CMAKE_SHARED_LINKER_FLAGS_RELEASE} -Wl,--strip-all")
  set(CMAKE_MODULE_LINKER_FLAGS_RELEASE "${CMAKE_MODULE_LINKER_FLAGS_RELEASE} -Wl,--strip-all")
endif()

# --- Thread Support ---
# Not here: a toolchain file runs before project(), so no language is enabled yet and
# find_package(Threads) aborts with "FindThreads only works if either C or CXX language is
# enabled".  CMakeLists.txt asks for it before the first target that names Threads::Threads.

# --- Log Library (for Android logging) ---
find_library(ANDROID_LOG log)
find_library(ANDROID_NATIVE_WINDOW android)
# NDK r27 no longer ships liblooper.so.  find_library then leaves the variable at
# <name>-NOTFOUND, and passing that to target_link_libraries makes CMake refuse to generate;
# an empty list entry is what a platform library that is not there should be.
find_library(ANDROID_LOOPER looper)
if(NOT ANDROID_LOOPER)
  set(ANDROID_LOOPER "")
endif()
find_library(ANDROID_AAUDIO aaudio)
find_library(ANDROID_OPENSL_OPENMAX OpenSLES)
# FFmpeg's MediaCodec half (AMediaFormat/AMediaCodec) is built for --target-os=android whether or
# not a hardware decoder is used, so the library it calls has to be linked.
find_library(ANDROID_MEDIA mediandk)

# --- Helper Function for Android Libraries ---
function(zh_android_target_link_libraries target)
  target_link_libraries(${target} PRIVATE
    ${ANDROID_LOG}
    ${ANDROID_NATIVE_WINDOW}
    ${ANDROID_LOOPER}
    ${ANDROID_AAUDIO}
    ${ANDROID_OPENSL_OPENMAX}
    ${ANDROID_MEDIA}
    Threads::Threads
    ${CMAKE_DL_LIBS}
    m
  )
endfunction()

message(STATUS "Android toolchain configured: ABI=${ANDROID_ABI}, API=${ANDROID_PLATFORM}, NDK=${ANDROID_NDK}")