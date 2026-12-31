cmake_minimum_required(VERSION 3.13)
# C only: nothing in arqPCKT's build is C++ (Arqulators' app then draws with SDL's renderer).
project(arqPCKT C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_EXTENSIONS ON)
if(NOT CMAKE_BUILD_TYPE)
	set(CMAKE_BUILD_TYPE Release)
endif()
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
add_compile_options(-Wall -Wextra -Wno-unused-parameter)

set(CORE_SOURCES
	src/pckt.c
	src/ws/ws.c
	src/ws/wsppu.c
	src/ws/wsapu.c
	src/ws/wscart.c
	src/ngp/ngp.c
	src/ngp/ngpcpu.c
	src/ngp/ngpio.c
	src/ngp/ngpapu.c
	src/ngp/ngpz80.c
	src/ngp/ngpkge.c
	src/ngp/ngpcart.c
	src/ngp/jit.c
	src/ngp/jitprobe.c
	src/ngp/nojit.c
	src/ngp/blocks.c
	src/ngp/a64/backend.c
	src/openbios-ngp.c
	src/openbios-pokemini.c
	src/openbios-ws.c
	src/openbios-wsc.c
	src/pokemini/pm.c
	src/pokemini/pmprc.c
	src/gamecom/gc.c
	src/gmaster/gm.c
)

if(CMAKE_SYSTEM_PROCESSOR MATCHES "^arm" AND NOT CMAKE_SYSTEM_PROCESSOR MATCHES "aarch64|arm64")
	include(CheckCSourceCompiles)
	check_c_source_compiles("#if !defined(__ARM_ARCH) || __ARM_ARCH < 7 || __ARM_ARCH_PROFILE == 'M'
#error not ARMv7-A or later
#endif
int main(void) { return 0; }" ARQ_PCKT_THUMB2)
	# Thumb-2's smaller machine code improves i-cache locality and cuts the binary's size by about 20%
	if(ARQ_PCKT_THUMB2)
		add_compile_options(-mthumb)
		add_link_options(-mthumb)
	endif()
endif()

# Arqulators, from the arqulators submodule (git submodule update --init): libretro.h and the libretro
# core's options, RetroArch's archive reading, and the app; the V30MZ and the TLCS-900/H as they come.
if(NOT EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/arqulators/CMakeLists.txt)
	message(FATAL_ERROR "arqPCKT builds with the arqulators submodule: git submodule update --init")
endif()
add_subdirectory(arqulators)

add_library(arq_pckt STATIC ${CORE_SOURCES})
target_include_directories(arq_pckt PUBLIC src)
target_link_libraries(arq_pckt PUBLIC m arqulators-common PRIVATE arqulators-v30 arqulators-tlcs900 arqulators-z80 arqulators-emit)
target_compile_options(arq_pckt PRIVATE -O3 -falign-functions=64)
# The block interpreter's one function: each operation's jump to the next stays its own
if(CMAKE_C_COMPILER_ID STREQUAL "GNU")
	set_source_files_properties(src/ngp/blocks.c PROPERTIES COMPILE_OPTIONS "-fno-gcse;-fno-crossjumping")
endif()
include(CheckIPOSupported)
check_ipo_supported(RESULT ipo)
if(ipo)
	set_property(TARGET arq_pckt PROPERTY INTERPROCEDURAL_OPTIMIZATION TRUE)
endif()

# The open BIOSes' calls, made as a game makes them
add_executable(openbiostest tests/openbiostest.c)
target_link_libraries(openbiostest arq_pckt arqulators-tlcs900 arqulators-z80)

# Random programs on the interpreter, the blocks and the recompiler, compared
if(UNIX)
	add_executable(ngpfuzz tests/ngpfuzz.c)
	target_link_libraries(ngpfuzz arq_pckt arqulators-tlcs900 arqulators-z80)
endif()

# The openings, resets and states made during them and during play
add_executable(boottest tests/boottest.c)
target_link_libraries(boottest arq_pckt ZLIB::ZLIB m)

# Headless runner for games and test ROMs
add_executable(pcktrun tests/pcktrun.c)
target_link_libraries(pcktrun arq_pckt ZLIB::ZLIB m)

# Link Mode Together's second console: another copy of the whole core and its libretro frontend, linked
# into one object whose names are its own but its libretro functions, renamed arqpair_retro_*
# (Arqulators' arqulators_pair_object), so the libretro core and the app hold both consoles
add_library(arq_pckt_pair OBJECT ${CORE_SOURCES} libretro/libretro.c libretro/link.c)
target_include_directories(arq_pckt_pair PRIVATE src arqulators/libretro)
target_link_libraries(arq_pckt_pair PRIVATE arqulators-v30 arqulators-tlcs900 arqulators-z80 arqulators-emit
	arqulators-common arqulators-libretro arqulators-archive)
target_compile_options(arq_pckt_pair PRIVATE -O3 -falign-functions=64)
arqulators_pair_object(arq_pckt_pair PAIR_OBJECT)
find_package(Threads REQUIRED)

# The libretro core, with Arqulators' libretro pieces (core options) and RetroArch's archive reading for
# games in a .zip or .7z (arqulators-archive)
add_library(arq_pckt_libretro SHARED libretro/libretro.c libretro/link.c ${PAIR_OBJECT})
target_compile_definitions(arq_pckt_libretro PRIVATE ARQ_PCKT_PAIR)
if(ANDROID)
	set_target_properties(arq_pckt_libretro PROPERTIES OUTPUT_NAME arq_pckt_libretro_android)
endif()
target_link_libraries(arq_pckt_libretro arq_pckt arqulators-libretro arqulators-archive ZLIB::ZLIB m Threads::Threads)
set_target_properties(arq_pckt_libretro PROPERTIES PREFIX "")
if(APPLE)
	# Apple's linker has no version script; it exports by name and refuses undefined names by itself
	target_link_options(arq_pckt_libretro PRIVATE -Wl,-exported_symbol,_retro_*)
else()
	target_link_options(arq_pckt_libretro PRIVATE -Wl,--version-script=${ARQULATORS_LINK_SCRIPT} -Wl,--no-undefined)
endif()

# arq_pckt, the standalone app: Arqulators' (arqulators/app) with the core linked in, named by app.cmake
option(ARQ_PCKT_APP "Build arq_pckt, the standalone SDL2 app" OFF)
if(ARQ_PCKT_APP)
	arqulators_app(arq_pckt-app DESCRIPTOR ${CMAKE_CURRENT_SOURCE_DIR}/app.cmake
		SOURCES libretro/libretro.c libretro/link.c ${PAIR_OBJECT} app/hooks.c INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/libretro
		LIBS arq_pckt arqulators-libretro arqulators-archive Threads::Threads)
	target_compile_definitions(arq_pckt-app PRIVATE ARQ_PCKT_PAIR)
endif()

# Drives the libretro core like a frontend and checks save states replay exactly
add_executable(coretest tests/coretest.c)
target_include_directories(coretest PRIVATE arqulators/libretro)
target_link_libraries(coretest ZLIB::ZLIB dl)

# A build that logs the NGP and Pokemon mini BIOS calls (tests/biostrace/README.md); its own copy of the core, so the others are untouched
option(PCKT_BIOS_TRACE "Build the core with BIOS call tracing, and the bt runner" OFF)
if(PCKT_BIOS_TRACE)
	add_library(arq_pckt_trace STATIC ${CORE_SOURCES})
	target_compile_definitions(arq_pckt_trace PRIVATE PCKT_BIOS_TRACE)
	target_include_directories(arq_pckt_trace PUBLIC src)
	target_link_libraries(arq_pckt_trace PUBLIC m arqulators-common PRIVATE arqulators-v30 arqulators-tlcs900 arqulators-z80 arqulators-emit)
	add_executable(bt tests/bt.c tests/trace.c tests/pmtrace.c)
	target_link_libraries(bt arq_pckt_trace arqulators-tlcs900 arqulators-z80 arqulators-v30 m)
endif()
