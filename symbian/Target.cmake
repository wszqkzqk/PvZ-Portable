# Symbian packaging and runtime settings for the pvz-portable executable.
# symbian/sdk.cmake supplies the dependencies through Dependencies.cmake.
symbian_adopt_executable(pvz-portable)

include(SymbianGuestServices)
symbian_enable_guest_services(pvz-portable)
symbian_set_default_thread_stack_sizes(pvz-portable 262144 65536)
# The mixer and DevSound share one rate. SDL would open the device at 44.1 kHz
# and resample every buffer in software floating point.
set(PVZP_SYMBIAN_AUDIO_RATE 22050)
# Resources live in <drive>:/pvz/; saves stay in the private folder.
symbian_configure_sdl3_app(pvz-portable
	RESOURCE_FOLDER /pvz/
	LANDSCAPE
	SECOND_TOUCH_RIGHT_CLICK
	INITIAL_VOLUME 20
	AUDIO_RATE ${PVZP_SYMBIAN_AUDIO_RATE})

target_compile_definitions(pvz-portable PRIVATE
	PVZP_AUDIO_SAMPLE_RATE=${PVZP_SYMBIAN_AUDIO_RATE} __SOFTFP= __LIBM_ALIASES_H__)
target_compile_options(pvz-portable PRIVATE -fvisibility-inlines-hidden)
# Use ARM for frequently used code. ARMv6 Thumb cannot encode VFP
# instructions, so VFP builds use ARM everywhere; otherwise the remaining code
# uses Thumb to minimize code size.
if(SYMBIAN_TARGET_FPU STREQUAL "vfpv2")
	set(_cold_options -marm -O2)
else()
	set(_cold_options -mthumb -Os)
endif()
foreach(_src IN LISTS SOURCES)
	if(_src MATCHES "/(graphics|sound|imagelib)/" OR
	   _src MATCHES "/Lawn/(Board|Zombie|Plant|Projectile|GridItem|LawnMower|Coin|SeedPacket|CursorObject|Cutscene)\\.cpp$" OR
	   _src MATCHES "/Lawn/System/(Reanimation|TodParticle|Trail|EffectSystem)\\.cpp$")
		set_property(SOURCE "${_src}" APPEND PROPERTY COMPILE_OPTIONS -marm -O3)
	else()
		set_property(SOURCE "${_src}" APPEND PROPERTY COMPILE_OPTIONS ${_cold_options})
	endif()
endforeach()

target_link_libraries(pvz-portable PRIVATE
	Symbian::Streams
	Symbian::GLES2
	Symbian::OpenC
)
symbian_enable_cpp_rtti(pvz-portable)
symbian_enable_emulated_tls(pvz-portable)
# Error reporting, save and resource readers keep C++ exception handling.
symbian_enable_cpp_exceptions(pvz-portable SOURCES
	${CMAKE_CURRENT_SOURCE_DIR}/src/Lawn/System/DataSync.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/src/Lawn/System/PlayerInfo.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/src/Lawn/System/ProfileMgr.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/src/Lawn/System/SaveGame.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/src/PvzpLib/PvzpDebug.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/src/Resources.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/src/SexyAppFramework/misc/ResourceManager.cpp
)
if(LOW_MEMORY)
	# The two tracker instances and SDL's audio thread need more mimalloc
	# address space. Pages are committed on demand.
	symbian_set_mimalloc_address_budget(pvz-portable 512)
else()
	symbian_set_mimalloc_address_budget(pvz-portable 768)
endif()
symbian_publish_executable(pvz-portable UID3 0xe0005056 CAPABILITIES 0x00018000
	HEAP_MIN 0x00100000 HEAP_MAX 0x04000000 STACK_SIZE 0x00040000)
