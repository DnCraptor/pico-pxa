# == DO NOT EDIT THE FOLLOWING LINES for the Raspberry Pi Pico VS Code Extension to work ==
if(WIN32)
    set(USERHOME $ENV{USERPROFILE})
else()
    set(USERHOME $ENV{HOME})
endif()
set(sdkVersion 2.3.1)
set(toolchainVersion 15_2_Rel1)
set(picotoolVersion 2.3.1)
set(picoVscode ${USERHOME}/.pico-sdk/cmake/pico-vscode.cmake)
if (EXISTS ${picoVscode})
    include(${picoVscode})
endif()
# ====================================================================================
set(PICO_BOARD pico2 CACHE STRING "Board type")

# pico-pxa: Windows CE programs on an RP2350.
# SPDX-License-Identifier: MIT
#
#   git submodule update --init
#   cmake -B build -DFRANK_BOARD=M2 && cmake --build build
#
# The boards, drivers and boot come from murr, https://github.com/DnCraptor/murr: the submodule
# frank-sdk, as murr calls itself. -DFRANK_SDK=PATH takes another checkout.
cmake_minimum_required(VERSION 3.19)

set(FRANK_BOARD "M2" CACHE STRING "Board of murr's fleet, with an RP2350 and PSRAM")
if(NOT FRANK_SDK)
    set(FRANK_SDK ${CMAKE_CURRENT_LIST_DIR}/frank-sdk)
endif()
get_filename_component(FRANK_SDK "${FRANK_SDK}" ABSOLUTE)
if(NOT EXISTS ${FRANK_SDK}/cmake/board.cmake)
    message(FATAL_ERROR "No murr in ${FRANK_SDK}. In the project's directory: git submodule update --init\n"
                        "If that is an old path, delete the build directory as well.")
endif()
include(${FRANK_SDK}/cmake/board.cmake)
include(pico_sdk_import.cmake)

project(pico_pxa C CXX ASM)
set(CMAKE_C_STANDARD 11)
pico_sdk_init()

add_subdirectory(${FRANK_SDK_DIR} frank-sdk)

set(SOURCES src/main.c src/ce/coredll.c src/ce/coredll_tab.c src/ce/pe.c src/xlat/xlat.c src/xlat/xlat_interp.c)
add_executable(pico_pxa ${SOURCES} src/xlat/xlat_rt.S)
set_source_files_properties(${SOURCES} PROPERTIES COMPILE_OPTIONS "-Wall;-Wextra")
target_include_directories(pico_pxa PRIVATE src/xlat src/ce)

# The dispatcher in SRAM; the tables that only a miss looks at in PSRAM.
set_source_files_properties(src/xlat/xlat_rt.S PROPERTIES COMPILE_DEFINITIONS "XLAT_ASM_SECTION=.time_critical.xlat_rt")
set(COLD "_COLD_BSS=__attribute__((section(\".psram_bss\")))")
set_source_files_properties(src/xlat/xlat.c PROPERTIES COMPILE_DEFINITIONS "XLAT${COLD}")
set_source_files_properties(src/ce/coredll_tab.c PROPERTIES COMPILE_DEFINITIONS "CE${COLD}")

target_link_libraries(pico_pxa frank_storage hardware_exception)
frank_firmware(pico_pxa NAME pico-pxa)
