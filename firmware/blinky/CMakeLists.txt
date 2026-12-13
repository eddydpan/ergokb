cmake_minimum_required(VERSION 3.13)

# ergokb daughterboard: RP2354A (RP2350A + 2 MB in-package flash), Arm cores
set(PICO_PLATFORM rp2350-arm-s)
set(PICO_BOARD ergokb_daughter)
set(PICO_BOARD_HEADER_DIRS ${CMAKE_CURRENT_LIST_DIR}/boards)

include($ENV{PICO_SDK_PATH}/external/pico_sdk_import.cmake)

project(ergokb_blinky C CXX ASM)
set(CMAKE_C_STANDARD 11)
pico_sdk_init()

add_executable(blinky blinky.c pintest.c)
pico_generate_pio_header(blinky ${CMAKE_CURRENT_LIST_DIR}/ws2812.pio)
target_link_libraries(blinky pico_stdlib hardware_pio hardware_adc)

pico_enable_stdio_usb(blinky 1)
pico_enable_stdio_uart(blinky 0)
pico_add_extra_outputs(blinky)  # blinky.uf2 for drag-and-drop

# Bring-up test for an assembled half (ribbon, LED chain, key matrix). Standalone; see boardtest.c.
add_executable(boardtest boardtest.c pintest.c)
# own output dir: two targets generating ws2812.pio.h into the same folder would clash
pico_generate_pio_header(boardtest ${CMAKE_CURRENT_LIST_DIR}/ws2812.pio OUTPUT_DIR ${CMAKE_CURRENT_BINARY_DIR}/boardtest_pio)
target_link_libraries(boardtest pico_stdlib hardware_pio)
target_compile_options(boardtest PRIVATE -Wall -Wextra)
pico_enable_stdio_usb(boardtest 1)
pico_enable_stdio_uart(boardtest 0)
pico_add_extra_outputs(boardtest)
