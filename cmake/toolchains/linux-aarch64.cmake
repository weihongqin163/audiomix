# Use a toolchain with glibc <= 2.28 for Kylin Advanced Server V10SP1.
set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR aarch64)

set(AUDIOMIX_ARM64_TOOLCHAIN_ROOT "$ENV{AUDIOMIX_ARM64_TOOLCHAIN_ROOT}"
  CACHE PATH "Root of the Bootlin aarch64 glibc toolchain")
if(NOT EXISTS "${AUDIOMIX_ARM64_TOOLCHAIN_ROOT}/bin/aarch64-linux-gcc")
  message(FATAL_ERROR
    "Set AUDIOMIX_ARM64_TOOLCHAIN_ROOT to an extracted Bootlin aarch64 glibc toolchain")
endif()
set(CMAKE_C_COMPILER
  "${AUDIOMIX_ARM64_TOOLCHAIN_ROOT}/bin/aarch64-linux-gcc")
set(CMAKE_CXX_COMPILER
  "${AUDIOMIX_ARM64_TOOLCHAIN_ROOT}/bin/aarch64-linux-g++")
execute_process(COMMAND "${CMAKE_C_COMPILER}" -print-sysroot
  OUTPUT_VARIABLE CMAKE_SYSROOT OUTPUT_STRIP_TRAILING_WHITESPACE
  RESULT_VARIABLE sysroot_result)
if(NOT sysroot_result EQUAL 0 OR NOT IS_DIRECTORY "${CMAKE_SYSROOT}")
  message(FATAL_ERROR "Could not determine the ARM64 toolchain sysroot")
endif()
set(CMAKE_FIND_ROOT_PATH "${CMAKE_SYSROOT}")
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
list(APPEND CMAKE_TRY_COMPILE_PLATFORM_VARIABLES AUDIOMIX_ARM64_TOOLCHAIN_ROOT)

# Baseline ARMv8-A works on both Phytium and Kunpeng; no host CPU extensions.
set(CMAKE_C_FLAGS_INIT "-march=armv8-a")
set(CMAKE_CXX_FLAGS_INIT "-march=armv8-a")
