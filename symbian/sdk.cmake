# CMake toolchain file for building PvZ-Portable for Symbian Belle (Nokia 808 / ARM11)
set(SYMBIAN TRUE)
set(SYMBIAN_TARGET_ARCH "armv6" CACHE STRING "Guest ISA")
set(SYMBIAN_SDK_PREFIX "$ENV{SYMBIAN_SDK_PREFIX}" CACHE PATH "Symbian SDK prefix")
# ARM11 phones have VFPv2. The SDK keeps the soft-float calling convention,
# so the game still links with the system libraries.
set(SYMBIAN_TARGET_FPU vfpv2 CACHE STRING "Guest floating point: none or vfpv2")
if(NOT EXISTS "${SYMBIAN_SDK_PREFIX}/cmake/symbian-arm.cmake")
	message(FATAL_ERROR "Set SYMBIAN_SDK_PREFIX to the installed symbian-platform SDK")
endif()

include("${SYMBIAN_SDK_PREFIX}/cmake/symbian-arm.cmake")
include("${SYMBIAN_SDK_PREFIX}/cmake/SymbianApp.cmake")
include("${SYMBIAN_SDK_PREFIX}/cmake/SymbianGraphics.cmake")
include("${SYMBIAN_SDK_PREFIX}/cmake/SymbianNativeSurface.cmake")
include("${SYMBIAN_SDK_PREFIX}/cmake/SymbianPic.cmake")

# The project's portable CMake code finds SDL3, SDL3_mixer, libopenmpt and the
# image libraries. Provide them right after project() declares the languages.
set(CMAKE_PROJECT_pvz-portable_INCLUDE "${CMAKE_CURRENT_LIST_DIR}/Dependencies.cmake")
set(LOW_MEMORY ON CACHE BOOL "Enable low memory mode")
