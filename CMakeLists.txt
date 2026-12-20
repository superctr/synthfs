# Copyright 2026 Ian Karlsson
# synthfs: synthesizer and sampler images read (the library), synthfs (the command line tool) and the tests
cmake_minimum_required(VERSION 3.23)
project(synthfs VERSION 0.2.0 LANGUAGES CXX)

option(SYNTHFS_TOOLS "Build synthfs, the command line tool" ${PROJECT_IS_TOP_LEVEL})
option(SYNTHFS_TESTS "Build the tests" ${PROJECT_IS_TOP_LEVEL})

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

if(MSVC)
	set(SYNTHFS_WARNINGS /W4)
else()
	set(SYNTHFS_WARNINGS -Wall -Wextra -Wno-missing-field-initializers)
endif()

add_library(synthfs STATIC src/synthfs.cpp src/image.cpp src/store.cpp src/vhd.cpp src/hfe.cpp src/smartmedia_format.cpp src/iso9660.cpp src/cue.cpp src/audio.cpp src/fat.cpp src/fat_write.cpp src/fat_format.cpp src/maps.cpp src/map.cpp
	src/roland/s700.cpp src/roland/s700_floppy.cpp src/roland/s700_format.cpp src/roland/s550.cpp src/roland/wave.cpp src/roland/syx.cpp src/roland/svd.cpp
	src/akai/s1000.cpp src/akai/s900.cpp
	src/emu/emu.cpp
	src/korg/pcm.cpp src/korg/sounds.cpp src/korg/memory.cpp src/korg/card.cpp src/korg/w01.cpp)
target_include_directories(synthfs PUBLIC include)
target_compile_options(synthfs PRIVATE ${SYNTHFS_WARNINGS})

if(SYNTHFS_TOOLS)
	add_executable(synthfs-cli tools/synthfs.cpp tools/commands.cpp tools/nodes.cpp)
	set_target_properties(synthfs-cli PROPERTIES OUTPUT_NAME synthfs)
	target_link_libraries(synthfs-cli PRIVATE synthfs)
	target_compile_options(synthfs-cli PRIVATE ${SYNTHFS_WARNINGS})
endif()

if(SYNTHFS_TESTS)
	enable_testing()
	add_executable(synthfs_test test/synthfs_test.cpp)
	target_link_libraries(synthfs_test PRIVATE synthfs)
	target_compile_options(synthfs_test PRIVATE ${SYNTHFS_WARNINGS})
	add_test(NAME synthfs COMMAND synthfs_test)
	if(SYNTHFS_TOOLS AND NOT WIN32)
		add_test(NAME synthfs-cli COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/test/cli_test.sh $<TARGET_FILE:synthfs-cli>)
	endif()
endif()
