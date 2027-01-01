cmake_minimum_required(VERSION 3.20)
project(pocketnt CXX ASM)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

file(GLOB POCKETNT_SOURCES CONFIGURE_DEPENDS src/*.cpp src/*.S src/nt/*.cpp src/win32k/*.cpp)
add_executable(pocketnt ${POCKETNT_SOURCES})

# x18 holds the Windows TEB while Windows code runs; the kernel must never use it.
if(NOT CMAKE_SYSTEM_PROCESSOR STREQUAL "x86_64")
  target_compile_options(pocketnt PRIVATE -ffixed-x18 -fno-sanitize=shadow-call-stack)
endif()
target_compile_options(pocketnt PRIVATE
  -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers -fno-rtti)
target_link_options(pocketnt PRIVATE -Wl,-z,noexecstack -Wl,--image-base=0x1F00000000)
if (NOT POCKETNT_FORCE_DYNAMIC)
  # Static, so the only host code the seccomp filter lets through is this binary and the vDSO.
  # Far from where programs are: those that cannot be moved are for 0x400000, where static programs are too.
  target_link_options(pocketnt PRIVATE -static)
endif()

# Makes the root filesystem from an image, in the app and on a computer.
file(GLOB PNTSETUP_SOURCES CONFIGURE_DEPENDS ../setup/*.cpp)
add_executable(pntsetup ${PNTSETUP_SOURCES})
target_compile_options(pntsetup PRIVATE -O2 -Wall -Wextra)
if(ANDROID)
  target_link_options(pntsetup PRIVATE -static)
endif()

# The process with the phone's Vulkan driver: an ordinary Android program, for Android 13 (Vulkan
# 1.3) and later. On older versions it does not start, and there is only the software adapter.
# Those are of the app; a computer for x64 gets the kernel alone.
if(ANDROID AND CMAKE_ANDROID_ARCH_ABI STREQUAL "arm64-v8a")
  file(GLOB PNTGPU_SOURCES CONFIGURE_DEPENDS ../driver/gpu/*.cpp)
  list(FILTER PNTGPU_SOURCES EXCLUDE REGEX "ahb_jni\\.cpp$")
  add_executable(pntgpu ${PNTGPU_SOURCES} ../driver/common/vk_loader.cpp)
  target_compile_options(pntgpu PRIVATE --target=aarch64-linux-android33
    -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers)
  target_link_options(pntgpu PRIVATE --target=aarch64-linux-android33 -static-libstdc++)
  target_link_libraries(pntgpu PRIVATE dl nativewindow)
  # Minimal JNI helper for receiving zero-copy AHardwareBuffer direct-present frames in Java.
  add_library(pntbuf SHARED ../driver/gpu/ahb_jni.cpp)
  target_compile_options(pntbuf PRIVATE --target=aarch64-linux-android28
    -Wall -Wextra -Wno-unused-parameter -fno-rtti -fno-exceptions)
  target_link_options(pntbuf PRIVATE --target=aarch64-linux-android28)
  target_link_libraries(pntbuf PRIVATE android nativewindow)
  # The same for Windows programs that draw with Vulkan themselves (driver/vulkan).
  add_executable(pntvk ../driver/vulkan/host.cpp ../driver/vulkan/host_loader.cpp ../driver/common/vk_loader.cpp)
  target_compile_options(pntvk PRIVATE --target=aarch64-linux-android33
    -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers -fno-rtti)
  target_link_options(pntvk PRIVATE --target=aarch64-linux-android33 -static-libstdc++)
  target_link_libraries(pntvk PRIVATE dl)
  # The standalone OpenGL ES 3.x daemon (probe + triangle self-test) for future OpenGL 3+ support.
  add_executable(pntgl ../driver/gl/main.cpp ../driver/gl/glsl_es.cpp)
  target_compile_options(pntgl PRIVATE --target=aarch64-linux-android29
    -Wall -Wextra -Wno-unused-parameter -fno-rtti)
  target_link_options(pntgl PRIVATE --target=aarch64-linux-android29 -static-libstdc++)
  target_link_libraries(pntgl PRIVATE EGL GLESv3)
  # The process with the phone's audio.
  add_executable(pntsound ../driver/sound/main.cpp ../driver/sound/aaudio.cpp)
  target_compile_options(pntsound PRIVATE -Wall -Wextra)
  target_link_options(pntsound PRIVATE -static-libstdc++)
  target_link_libraries(pntsound PRIVATE aaudio log)
  # The process with the phone's camera (Camera2 NDK).
  add_executable(pntcamera ../driver/camera_host/main.cpp)
  target_compile_options(pntcamera PRIVATE -Wall -Wextra -Wno-unused-parameter)
  target_link_options(pntcamera PRIVATE -static-libstdc++)
  target_link_libraries(pntcamera PRIVATE camera2ndk mediandk dl log)
  # That with a Mac's, for the Linux of its virtual machine (macos/build_guest.sh).
  add_executable(pntsound-mac ../driver/sound/main.cpp ../driver/sound/vsock.cpp)
  target_compile_options(pntsound-mac PRIVATE -Wall -Wextra)
  target_link_options(pntsound-mac PRIVATE -static)
endif()
