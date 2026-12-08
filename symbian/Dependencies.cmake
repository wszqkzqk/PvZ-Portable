# Dependencies for the Symbian target, included after project(pvz-portable).
# They satisfy the project's find_package and find_library calls unchanged.
enable_language(ASM)

# The symbian-platform source checkout supplies the SDL3 application backend:
# Window Server video, GLES, touch, DevSound audio and private-folder paths.
set(PVZP_SYMBIAN_PLATFORM_SOURCE_DIR "" CACHE PATH "symbian-platform source checkout")
if(NOT EXISTS "${PVZP_SYMBIAN_PLATFORM_SOURCE_DIR}/cpp/symbian/portable/sdl3/screen_keyboard.cc")
	message(FATAL_ERROR "Set PVZP_SYMBIAN_PLATFORM_SOURCE_DIR to the SDK checkout with the SDL3 application backend")
endif()
include(FetchContent)
FetchContent_Declare(pvz_sdl3
	URL https://github.com/libsdl-org/SDL/releases/download/release-3.4.0/SDL3-3.4.0.tar.gz
	URL_HASH SHA256=082cbf5f429e0d80820f68dc2b507a94d4cc1b4e70817b119bbb8ec6a69584b8
	SOURCE_SUBDIR unused)
FetchContent_Declare(pvz_sdl_mixer
	URL https://github.com/libsdl-org/SDL_mixer/releases/download/release-3.2.6/SDL3_mixer-3.2.6.tar.gz
	URL_HASH SHA256=21ae2d101350e0aae075383c01a51aa5a66f18bf87181fd83df1707926b50569
	SOURCE_SUBDIR unused)
FetchContent_Declare(pvz_openmpt
	URL https://lib.openmpt.org/files/libopenmpt/src/libopenmpt-0.8.10+release.autotools.tar.gz
	URL_HASH SHA256=976d259288c40cd285771f77d09eff3d02514511d5677ecfcfb53be5013317e2
	SOURCE_SUBDIR unused)
FetchContent_MakeAvailable(pvz_sdl3 pvz_sdl_mixer pvz_openmpt)

set(SYMBIAN_SDL3_SOURCE "${pvz_sdl3_SOURCE_DIR}")
set(SYMBIAN_SDL3_APP ON)
add_subdirectory("${PVZP_SYMBIAN_PLATFORM_SOURCE_DIR}/cpp/symbian/portable/sdl3"
	"${PROJECT_BINARY_DIR}/symbian-sdl3" EXCLUDE_FROM_ALL)
add_library(SDL3::SDL3 ALIAS symbian_portable_sdl3_app)
add_library(SDL3::Headers ALIAS symbian_portable_sdl3_app)

set(BUILD_SHARED_LIBS OFF)
set(SDLMIXER_INSTALL OFF)
set(SDLMIXER_SAMPLES OFF)
foreach(codec FLAC GME MOD MP3_MPG123 MIDI OPUS VORBIS_VORBISFILE WAVPACK)
	set(SDLMIXER_${codec} OFF)
endforeach()
add_subdirectory("${pvz_sdl_mixer_SOURCE_DIR}" "${PROJECT_BINARY_DIR}/symbian-sdl-mixer" EXCLUDE_FROM_ALL)
target_compile_definitions(SDL3_mixer-static PRIVATE __SOFTFP= __LIBM_ALIASES_H__)
target_link_libraries(SDL3_mixer-static PRIVATE Symbian::Streams)
if(SYMBIAN_TARGET_FPU STREQUAL "vfpv2")
	# Audio conversion, resampling and mixing are float code. ARMv6 Thumb
	# cannot encode VFP instructions.
	target_compile_options(symbian_portable_sdl3_app PRIVATE -marm)
	target_compile_options(SDL3_mixer-static PRIVATE -marm)
endif()

# Packages built above need no search.
foreach(package IN ITEMS SDL3 SDL3_mixer)
	set(config_dir "${PROJECT_BINARY_DIR}/symbian-packages/${package}")
	file(WRITE "${config_dir}/${package}Config.cmake" "set(${package}_FOUND TRUE)\n")
	file(WRITE "${config_dir}/${package}ConfigVersion.cmake"
		"set(PACKAGE_VERSION 3.4.0)\nset(PACKAGE_VERSION_COMPATIBLE TRUE)\n")
	set(${package}_DIR "${config_dir}")
endforeach()

# Use the release's static library source list, without the command-line
# player.
file(STRINGS "${pvz_openmpt_SOURCE_DIR}/Makefile.am" openmpt_sources
	REGEX "^(MPT_FILES_[A-Z0-9_]+|libopenmpt_la_SOURCES) \\+= [^$]+\\.cpp$")
list(TRANSFORM openmpt_sources REPLACE "^[^ ]+ \\+= " "${pvz_openmpt_SOURCE_DIR}/")

# MO3 stores its samples as Vorbis streams, which libopenmpt decodes with the
# stb_vorbis push API. SDL3_mixer's bundled copy omits that API, so build a
# second copy of the same file with prefixed functions for libopenmpt alone.
set(stb_vorbis_header "${pvz_sdl_mixer_SOURCE_DIR}/src/stb_vorbis/stb_vorbis.h")
file(STRINGS "${stb_vorbis_header}" stb_vorbis_functions REGEX "^extern .*stb_vorbis_[a-z_0-9]+ *\\(")
list(TRANSFORM stb_vorbis_functions REPLACE "^.*(stb_vorbis_[a-z_0-9]+) *\\(.*$" "#define \\1 pvzp_\\1")
list(REMOVE_DUPLICATES stb_vorbis_functions)
list(JOIN stb_vorbis_functions "\n" stb_vorbis_renames)
set(stb_vorbis_dir "${PROJECT_BINARY_DIR}/symbian-stb-vorbis")
file(CONFIGURE OUTPUT "${stb_vorbis_dir}/stb_vorbis/stb_vorbis.c" CONTENT
	"${stb_vorbis_renames}\n#include \"${stb_vorbis_header}\"\n")
file(CONFIGURE OUTPUT "${stb_vorbis_dir}/stb_vorbis_impl.c" CONTENT
	"#include <stb_vorbis/stb_vorbis.c>\n")
set_property(SOURCE "${stb_vorbis_dir}/stb_vorbis_impl.c" APPEND PROPERTY COMPILE_DEFINITIONS STB_VORBIS_NO_STDIO)

add_library(pvz_symbian_openmpt STATIC ${openmpt_sources} "${stb_vorbis_dir}/stb_vorbis_impl.c")
# TinyFFT only multiplies finite values. Avoid the complex libcall missing
# from older SDKs without changing the rest of libopenmpt's arithmetic.
set_property(SOURCE "${pvz_openmpt_SOURCE_DIR}/soundlib/TinyFFT.cpp"
	APPEND PROPERTY COMPILE_OPTIONS -fcx-limited-range)
target_include_directories(pvz_symbian_openmpt PUBLIC "${pvz_openmpt_SOURCE_DIR}"
	PRIVATE "${pvz_openmpt_SOURCE_DIR}/common" "${pvz_openmpt_SOURCE_DIR}/src" "${stb_vorbis_dir}")
target_compile_definitions(pvz_symbian_openmpt PRIVATE
	LIBOPENMPT_BUILD MPT_WITH_STBVORBIS MPT_COMPILER_QUIRK_RANDOM_NO_RANDOM_DEVICE __SOFTFP= __LIBM_ALIASES_H__)
target_compile_options(pvz_symbian_openmpt PRIVATE -marm -O2)
target_link_libraries(pvz_symbian_openmpt PRIVATE Symbian::Streams)
symbian_enable_cpp_exceptions(pvz_symbian_openmpt SOURCES ${openmpt_sources})
set(OPENMPT_LIBRARY pvz_symbian_openmpt)
set(OPENMPT_INCLUDE_DIR "${pvz_openmpt_SOURCE_DIR}")

# Image libraries from the SDK.
set(sdk_lib "${SYMBIAN_SDK_PREFIX}/lib/${SYMBIAN_TARGET_ARCH}")
foreach(library IN ITEMS ZLIB PNG JPEG)
	string(TOLOWER "${library}" name)
	set(${library}_LIBRARY "${sdk_lib}/libsymbian_portable_${name}.a")
	set(${library}_LIBRARY_RELEASE "${${library}_LIBRARY}")
endforeach()
set(ZLIB_INCLUDE_DIR "${SYMBIAN_SDK_PREFIX}/include/portable/zlib")
set(PNG_PNG_INCLUDE_DIR "${SYMBIAN_SDK_PREFIX}/include/portable/png")
set(JPEG_INCLUDE_DIR "${SYMBIAN_SDK_PREFIX}/include/portable/jpeg")
# Open C provides POSIX threads in its C library.
set(CMAKE_HAVE_PTHREAD_H 1 CACHE INTERNAL "")
set(CMAKE_HAVE_LIBC_PTHREAD 1 CACHE INTERNAL "")
