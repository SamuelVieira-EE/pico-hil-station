cmake_minimum_required(VERSION 3.13)
include($ENV{PICO_SDK_PATH}/external/pico_sdk_import.cmake)
project(hil C CXX ASM)
pico_sdk_init()

set(VERSION "1" CACHE STRING "app version string")

add_executable(blink blink.c)
target_link_libraries(blink pico_stdlib hardware_timer hardware_irq)
pico_add_extra_outputs(blink)

add_executable(boot boot.c)
target_link_libraries(boot pico_stdlib hardware_flash hardware_watchdog)
pico_enable_stdio_usb(boot 1)
pico_enable_stdio_uart(boot 0)
pico_add_extra_outputs(boot)

# One app image per slot: same code, different flash origin
file(READ ${PICO_SDK_PATH}/src/rp2_common/pico_crt0/rp2040/memmap_default.ld LD)
foreach(slot a b)
    if(slot STREQUAL a)
        set(origin 0x10010000)
    else()
        set(origin 0x10080000)
    endif()
    string(REPLACE "INCLUDE \"pico_flash_region.ld\""
           "FLASH(rx) : ORIGIN = ${origin}, LENGTH = 448k" OUT "${LD}")
    file(WRITE ${CMAKE_BINARY_DIR}/slot_${slot}.ld "${OUT}")
    add_executable(app_${slot} app.c rtos.c)
    pico_set_linker_script(app_${slot} ${CMAKE_BINARY_DIR}/slot_${slot}.ld)
    target_compile_definitions(app_${slot} PRIVATE VERSION="${VERSION}")
    target_link_libraries(app_${slot} pico_stdlib hardware_pio hardware_dma
        hardware_flash hardware_watchdog hardware_clocks)
    pico_enable_stdio_usb(app_${slot} 1)
    pico_enable_stdio_uart(app_${slot} 0)
    pico_add_extra_outputs(app_${slot})
endforeach()
