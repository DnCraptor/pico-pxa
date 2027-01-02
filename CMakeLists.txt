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
# The boards looked after here: M1, M2, PC, OL, Z0 and C2 (README.md); tools/build_all.sh builds them all.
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
if(FRANK_BOARD STREQUAL "PC" OR FRANK_BOARD STREQUAL "Z2")     # murm386's names for two of murr's
    string(REPLACE "PC" "OP" FRANK_BOARD "${FRANK_BOARD}")
    string(REPLACE "Z2" "Z0" FRANK_BOARD "${FRANK_BOARD}")
endif()
if(FRANK_BOARD STREQUAL "Z0")       # as on the other boards: PS/2, and the USB port in both roles. murr's own choice, two hosts, leaves PS/2 out
    set(FRANK_USB_HOST none CACHE STRING "USB host: native, pio, both or none")
    set(FRANK_CONSOLE usb CACHE STRING "Console: usb (CDC on the native port), uart or none")
endif()
include(${FRANK_SDK}/cmake/board.cmake)
if(FRANK_BOARD_VIDEO_BACKEND STREQUAL "pio")    # HSTX doesn't reach the HDMI's pins: the PIO's driver that has windows, too, and what is used of it
    set(FRANK_HDMI_BACKEND lut CACHE STRING "HDMI back-end: hstx, pio, lut or murm")
    set(FRANK_HDMI_LUT_FORMATS "pal8;rgb444" CACHE STRING "")
    set(FRANK_HDMI_LUT_SCALES "1;2;1.5" CACHE STRING "")
endif()
include(pico_sdk_import.cmake)

project(pico_pxa C CXX ASM)
set(CMAKE_C_STANDARD 11)
pico_sdk_init()

# One image for HDMI and VGA where the board has both: the pins tell at the start which it is.
# A name of its own: murr's cached default (hdmi) would win in a build directory made before.
if(FRANK_BOARD_VGA_BASE STREQUAL "" OR FRANK_BOARD_VIDEO_BACKEND STREQUAL "")
    set(VIDEO_DEFAULT hdmi)
else()
    set(VIDEO_DEFAULT auto)
endif()
set(PXA_VIDEO_OUT ${VIDEO_DEFAULT} CACHE STRING "Video output: auto, hdmi or vga")
set(FRANK_VIDEO_OUT ${PXA_VIDEO_OUT} CACHE STRING "" FORCE)
# One image for both uses of a USB port that can be a host: src/usb.c has it in either role. murr knows
# one role an image; so to it the port is a host, and the console, unless it is the UART, none.
set(USB_BOTH OFF)
set(USB_CONSOLE 0)
if(FRANK_BOARD_USB_NATIVE STREQUAL "host" AND FRANK_USB_HOST MATCHES "^(none|native)$")
    set(USB_BOTH ON)
    set(FRANK_USB_HOST native)
    if(FRANK_CONSOLE STREQUAL "usb")
        set(FRANK_CONSOLE none)
        set(USB_CONSOLE 1)
    endif()
endif()
if(NOT FRANK_USB_HOST STREQUAL "none")
    set(FRANK_USB_MSC ON)           # a USB stick is FatFs's 1:/
endif()
add_subdirectory(${FRANK_SDK_DIR} frank-sdk)

# version.txt: "MAJOR MINOR", as in murm386: "1 00" is v1.00
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS version.txt)
file(READ version.txt VERSION)
string(REGEX MATCH "([0-9]+) +([0-9]+)" _ "${VERSION}")
set(VERSION_MAJOR "${CMAKE_MATCH_1}")
set(VERSION_MINOR "${CMAKE_MATCH_2}")
if(VERSION_MINOR MATCHES "^[0-9]$")
    string(PREPEND VERSION_MINOR 0)
endif()
set(FIRMWARE_VERSION "v${VERSION_MAJOR}.${VERSION_MINOR}")

# The image's name, as in murm386: m2p2p-PXA-504MHz-1.65V-P168-v0.31. "p2p": it needs PSRAM ("p2"
# is for images that run without it as well). The clocks are the board file's unless FRANK_CPU_MHZ, FRANK_VREG or FRANK_PSRAM_MHZ are given; at another CPU clock
# murr takes 133 MHz for the PSRAM.
file(READ ${FRANK_SDK_DIR}/boards/gen/boards.json BOARDS)
string(JSON CPU_SPEED GET "${BOARDS}" ${FRANK_BOARD} clocks cpu_mhz)
string(JSON PSRAM_SPEED GET "${BOARDS}" ${FRANK_BOARD} clocks psram_mhz)
if(FRANK_CPU_MHZ AND NOT FRANK_CPU_MHZ EQUAL CPU_SPEED)
    set(CPU_SPEED ${FRANK_CPU_MHZ})
    set(PSRAM_SPEED 133)
endif()
if(FRANK_PSRAM_MHZ)
    set(PSRAM_SPEED ${FRANK_PSRAM_MHZ})
endif()
string(TOLOWER ${FRANK_BOARD} BOARD_PREFIX)
set(VREG "${FRANK_VREG}")
if(NOT VREG)
    file(STRINGS ${FRANK_SDK_DIR}/boards/gen/frank_${BOARD_PREFIX}.h VREG REGEX "define FRANK_VREG VREG_VOLTAGE_")
endif()
string(REGEX REPLACE ".*VOLTAGE_([0-9]+)_([0-9])0?([0-9]?)$" "\\1.\\2\\3" VOLTAGE "${VREG}")
if(FRANK_BOARD STREQUAL "OP")
    set(BOARD_PREFIX PC)        # Olimex PICO-PC, the board PC of murm386
endif()
set(BUILD_NAME "${BOARD_PREFIX}p2p-PXA-${CPU_SPEED}MHz-${VOLTAGE}V-P${PSRAM_SPEED}-${FIRMWARE_VERSION}")
if(FRANK_CONSOLE STREQUAL "uart")
    string(APPEND BUILD_NAME "-UART")   # on M2 its pins are the PS/2 mouse's
endif()
message(STATUS "Build name: ${BUILD_NAME}")

set(SOURCES src/main.c src/memory.c src/terminal.c src/screen.c src/input.c src/sound.c src/ui.c src/card.c src/usb.c src/usbserial.c src/serial.c src/network.c
    src/net/net.c src/net/at.c src/net/esp.c src/net/modem.c src/net/stack.c src/net/tls.c
    src/ce/coredll.c src/ce/coredll_tab.c src/ce/block.c src/ce/thread.c src/ce/seh.c src/ce/file.c src/ce/map.c src/ce/stdio.c src/ce/registry.c src/ce/time.c src/ce/pe.c src/ce/module.c
    src/ce/control.c src/ce/button.c src/ce/edit.c src/ce/list.c src/ce/combo.c src/ce/scroll.c src/ce/caret.c src/ce/dialog.c src/ce/menu.c src/ce/filedlg.c
    src/ce/common.c src/ce/imagelist.c src/ce/icons.c src/ce/toolbar.c src/ce/header.c src/ce/listview.c src/ce/treeview.c src/ce/tabs.c src/ce/date.c
    src/ce/arrays.c src/ce/aygshell.c src/ce/locale.c src/ce/sock.c src/ce/inet.c src/ce/url.c src/ce/http.c src/ce/ftp.c src/ce/ole32.c src/ce/shell.c src/ce/launch.c src/ce/cab.c
    src/ce/window.c src/ce/message.c src/ce/gdi.c src/ce/region.c src/ce/text.c src/ce/fonts.c src/ce/truetype.c src/ce/ttinterp.c src/ce/font.c src/ce/font_small.c src/ce/resource.c src/ce/gx.c src/ce/wave.c
    src/xlat/xlat.c src/xlat/xlat_interp.c)
add_executable(pico_pxa ${SOURCES} src/xlat/xlat_rt.S)
set_source_files_properties(${SOURCES} PROPERTIES COMPILE_OPTIONS "-Wall;-Wextra")
target_include_directories(pico_pxa PRIVATE src src/xlat src/ce src/net ${FRANK_SDK_DIR})

# The dispatcher in SRAM; the tables that only a miss looks at in PSRAM.
set_source_files_properties(src/xlat/xlat_rt.S PROPERTIES COMPILE_DEFINITIONS "XLAT_ASM_SECTION=.time_critical.xlat_rt")
set(COLD "_COLD_BSS=__attribute__((section(\".psram_bss\")))")
set_source_files_properties(src/xlat/xlat.c PROPERTIES COMPILE_DEFINITIONS "XLAT${COLD}")
set_source_files_properties(src/ce/coredll_tab.c src/ce/module.c src/ce/thread.c src/ce/registry.c src/ce/gdi.c src/ce/message.c src/ce/menu.c src/ce/filedlg.c src/ce/launch.c src/ce/sock.c src/ce/inet.c src/ce/url.c
    src/net/net.c src/net/at.c src/net/esp.c src/net/modem.c src/net/stack.c PROPERTIES COMPILE_DEFINITIONS "CE${COLD}")
set_source_files_properties(src/net/tls.c PROPERTIES COMPILE_OPTIONS -Os OBJECT_DEPENDS ${CMAKE_CURRENT_LIST_DIR}/src/net/roots.bin
    COMPILE_DEFINITIONS "CE${COLD};TLS_ROOTS=\"${CMAKE_CURRENT_LIST_DIR}/src/net/roots.bin\"")
file(GLOB FONTS ${CMAKE_CURRENT_LIST_DIR}/src/ce/fonts/*.ttf)       # they get into fonts.c by .incbin
set_source_files_properties(src/ce/fonts.c PROPERTIES OBJECT_DEPENDS "${FONTS}"
    COMPILE_DEFINITIONS "CE${COLD};CE_FONTS=\"${CMAKE_CURRENT_LIST_DIR}/src/ce/fonts/\"")
set_source_files_properties(src/ce/inet.c src/ce/url.c src/ce/http.c src/ce/ftp.c PROPERTIES COMPILE_OPTIONS -Os)       # they wait for the network
set_source_files_properties(src/ce/coredll.c PROPERTIES COMPILE_DEFINITIONS "CE_SNPRINTF=__real_snprintf")

target_link_libraries(pico_pxa frank_storage frank_video frank_input frank_audio hardware_exception hardware_uart pico_rand)
target_compile_definitions(pico_pxa PRIVATE PXA_VERSION="${FIRMWARE_VERSION}"
    FF_USE_CHMOD=1                  # f_utime() and f_chmod(): SetFileTime(), SetFileAttributes()
    FRANK_VIDEO_MAX_W=640           # the only mode here; the lines' buffers are for that
    FRANK_AUDIO_RING=1024 FRANK_AUDIO_DMA_FRAMES=128)       # src/sound.c
# TCP/IP for a modem: src/net/stack.c. Its tables and memory in PSRAM, too.
if(NOT TARGET pico_lwip_core)
    message(FATAL_ERROR "The Pico SDK in ${PICO_SDK_PATH} has no lwIP. There: git submodule update --init lib/lwip")
endif()
target_link_libraries(pico_pxa pico_lwip_core pico_lwip_core4 pico_lwip_arch)
foreach(LIBRARY pico_lwip_core pico_lwip_core4)
    get_target_property(FILES ${LIBRARY} INTERFACE_SOURCES)
    set_source_files_properties(${FILES} PROPERTIES COMPILE_DEFINITIONS "CE${COLD}")
endforeach()
# TLS for https: src/net/tls.c, by Mbed TLS, of which only this is wanted. Its memory is the pool.
if(NOT PICO_MBEDTLS_PATH)
    set(PICO_MBEDTLS_PATH ${PICO_SDK_PATH}/lib/mbedtls)
endif()
if(NOT EXISTS ${PICO_MBEDTLS_PATH}/library/ssl_tls12_client.c)
    message(FATAL_ERROR "The Pico SDK in ${PICO_SDK_PATH} has no Mbed TLS 3. There: git submodule update --init lib/mbedtls")
endif()
set(TLS_FILES aes asn1parse asn1write base64 bignum bignum_core chacha20 chachapoly cipher cipher_wrap constant_time ctr_drbg ecdh ecdsa ecp ecp_curves gcm md oid pem
    pk pk_ecc pk_wrap pkparse platform platform_util poly1305 rsa rsa_alt_helpers sha256 sha512 ssl_ciphersuites ssl_client ssl_msg ssl_tls ssl_tls12_client x509 x509_crt)
list(TRANSFORM TLS_FILES PREPEND ${PICO_MBEDTLS_PATH}/library/)
list(TRANSFORM TLS_FILES APPEND .c)
target_sources(pico_pxa PRIVATE ${TLS_FILES})
set_source_files_properties(${TLS_FILES} PROPERTIES COMPILE_OPTIONS -Os)
target_include_directories(pico_pxa SYSTEM PRIVATE ${PICO_MBEDTLS_PATH}/include)
target_compile_definitions(pico_pxa PRIVATE "MBEDTLS_CONFIG_FILE=<tls_config.h>")
set_source_files_properties(${FRANK_SDK_DIR}/platform/init.c PROPERTIES
    COMPILE_OPTIONS "-include;${CMAKE_CURRENT_LIST_DIR}/src/murr_init.h")
set_source_files_properties(${FRANK_SDK_DIR}/drivers/input/ps2/ps2.c PROPERTIES
    COMPILE_OPTIONS "-include;${CMAKE_CURRENT_LIST_DIR}/src/ps2_mouse.h")
set_source_files_properties(${FRANK_SDK_DIR}/drivers/audio/frank_audio.c PROPERTIES
    COMPILE_OPTIONS "-include;${CMAKE_CURRENT_LIST_DIR}/src/pwm_sound.h")
if(FRANK_HDMI_BACKEND STREQUAL "lut")
    set_source_files_properties(${FRANK_SDK_DIR}/drivers/video/frank_video.c PROPERTIES
        COMPILE_OPTIONS "-include;${CMAKE_CURRENT_LIST_DIR}/src/lut_top.h")
endif()
if(USB_BOTH OR (FRANK_CONSOLE STREQUAL "usb" AND FRANK_USB_HOST STREQUAL "none"))   # Win+F10: src/card.c
    target_compile_definitions(pico_pxa PRIVATE PXA_USB_DISK=1 CFG_TUD_MSC=1 CFG_TUD_MSC_EP_BUFSIZE=4096)
    target_link_options(pico_pxa PRIVATE -Wl,--wrap=tud_descriptor_configuration_cb)
endif()
pico_set_program_version(pico_pxa ${FIRMWARE_VERSION})
frank_firmware(pico_pxa NAME pico-pxa)
if(NOT FRANK_USB_HOST STREQUAL "none")
    target_include_directories(pico_pxa BEFORE PRIVATE src/tusb)        # its tusb_config.h, before murr's and the SDK's
    target_link_options(pico_pxa PRIVATE -Wl,--wrap=frank_usb_poll
        -Wl,--wrap=hcd_edpt_open -Wl,--wrap=hcd_edpt_xfer -Wl,--wrap=hcd_event_handler)         # src/usbserial.c
endif()
if(USB_BOTH)
    pico_enable_stdio_usb(pico_pxa 1)
    target_compile_definitions(pico_pxa PRIVATE PXA_USB_CONSOLE=${USB_CONSOLE})
    target_link_options(pico_pxa PRIVATE -Wl,--wrap=stdio_usb_init -Wl,--wrap=usbhid_init -Wl,--wrap=tuh_deinit)
    foreach(LIBRARY pico_stdio_usb pico_usb_reset)      # nothing is left of them where a host is linked: as if none were
        get_target_property(FILES ${LIBRARY} INTERFACE_SOURCES)
        set_source_files_properties(${FILES} PROPERTIES COMPILE_OPTIONS "-ULIB_TINYUSB_HOST;-ULIB_TINYUSB_DEVICE")
    endforeach()
endif()

# The finished image: bin/Release/<name>.uf2
set(OUTPUT_DIR ${CMAKE_CURRENT_LIST_DIR}/bin/${CMAKE_BUILD_TYPE})
add_custom_command(TARGET pico_pxa POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory ${OUTPUT_DIR}
    COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE_DIR:pico_pxa>/$<TARGET_FILE_BASE_NAME:pico_pxa>.uf2 ${OUTPUT_DIR}/${BUILD_NAME}.uf2
    COMMENT "bin/${CMAKE_BUILD_TYPE}/${BUILD_NAME}.uf2" VERBATIM)
