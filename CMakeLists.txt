cmake_minimum_required(VERSION 3.20)
option(ZEPHYR_FIRMWARE "Build real Zephyr firmware instead of skeleton libraries" OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
if(ZEPHYR_FIRMWARE)
    set(BOARD apollo_stm32h743 CACHE STRING "Zephyr board")
    list(APPEND BOARD_ROOT "${CMAKE_CURRENT_SOURCE_DIR}")
    # Older builds cached the Apollo board inside the Zephyr source tree.
    # Zephyr passes cached BOARD_DIRECTORIES to its lookup as an explicit filter,
    # so BOARD_ROOT alone cannot relocate it to this repository.
    if(BOARD MATCHES "^apollo_stm32h743([/@]|$)" AND DEFINED BOARD_DIRECTORIES)
        set(apollo_board_directory "${CMAKE_CURRENT_SOURCE_DIR}/boards/alientek/apollo_stm32h743")
        if(NOT apollo_board_directory IN_LIST BOARD_DIRECTORIES)
            message(STATUS "Rediscovering Apollo board in application BOARD_ROOT")
            unset(BOARD_DIRECTORIES CACHE)
            unset(BOARD_DIR CACHE)
        endif()
    endif()
    # Discard the config cached by the retired standalone 3.6 build.
    if(MBEDTLS_CONFIG_FILE MATCHES "apollo_mbedtls_config[.]h$")
        unset(MBEDTLS_CONFIG_FILE CACHE)
    endif()
    find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
    project(apollo_fct_test LANGUAGES C)
    target_sources(app PRIVATE
        app/fct/ethernet_test.c app/fct/ethernet_tx_test.c app/fct/touch_test.c app/fct/lvgl_partial_test.c app/fct/lvgl_test.c app/main.c app/fct/fct.c app/fct/basic_tests.c app/fct/can_test.c app/fct/can_args.c app/fct/lcd_test.c app/fct/eeprom_test.c app/fct/dma2d_test.c app/fct/shell.c
        backends/osal/zephyr/osal_runtime.c
        backends/hal/zephyr/hal_gpio_runtime.c
        backends/hal/zephyr/hal_i2c_runtime.c
        backends/hal/zephyr/hal_can_runtime.c
        backends/hal/zephyr/hal_touch_runtime.c
        backends/hal/zephyr/hal_display_runtime.c
        backends/hal/zephyr/hal_display_dma2d.c
        backends/support/zephyr/test_fixture.c
        backends/support/zephyr/lwip_platform.c
        backends/support/zephyr/lwip_stack.c
        backends/support/zephyr/ethernet_lwip.c
        backends/support/zephyr/tls_stack.c
        backends/support/zephyr/lcd_log.c
        backends/support/zephyr/lvgl_accel.c
        backends/support/zephyr/lvgl_flush_dma.c)
    zephyr_link_libraries(-Wl,--wrap=lv_draw_dma2d_configure_and_start_transfer)
    add_subdirectory(third_party/lwip)
    target_link_libraries(app PRIVATE apollo_lwip)
    target_include_directories(app PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/app)
    target_compile_options(app PRIVATE -Wall -Wextra)
    include(cmake/vscode_workspace.cmake)
    apollo_generate_vscode_workspace()
    return()
endif()
project(apollo_fct_test LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

set(PLATFORM "zephyr" CACHE STRING "Backend: zephyr or linux (compile-check skeletons)")
set_property(CACHE PLATFORM PROPERTY STRINGS zephyr linux)
if(PLATFORM STREQUAL "zephyr")
    set(OSAL_BACKEND zephyr)
elseif(PLATFORM STREQUAL "linux")
    set(OSAL_BACKEND posix)
else()
    message(FATAL_ERROR "Unsupported PLATFORM='${PLATFORM}'; use zephyr or linux")
endif()

# Static libraries only: no startup code, linker script or fake firmware image.
add_library(apollo_osal STATIC
    backends/osal/${OSAL_BACKEND}/osal_task.c
    backends/osal/${OSAL_BACKEND}/osal_mutex.c
    backends/osal/${OSAL_BACKEND}/osal_sem.c
    backends/osal/${OSAL_BACKEND}/osal_mq.c
    backends/osal/${OSAL_BACKEND}/osal_mem.c)
add_library(apollo_hal STATIC
    backends/hal/${PLATFORM}/hal_i2c.c
    backends/hal/${PLATFORM}/hal_spi.c
    backends/hal/${PLATFORM}/hal_uart.c
    backends/hal/${PLATFORM}/hal_can.c
    backends/hal/${PLATFORM}/hal_gpio.c
    backends/hal/${PLATFORM}/hal_adc.c
    backends/hal/${PLATFORM}/hal_pwm.c
    backends/hal/${PLATFORM}/hal_flash.c
    backends/hal/${PLATFORM}/hal_rng.c
    backends/hal/${PLATFORM}/hal_display.c
    backends/hal/${PLATFORM}/hal_touch.c)
add_library(apollo_support STATIC
    backends/support/${PLATFORM}/network_stack_stub.c
    backends/support/${PLATFORM}/tls_stack_stub.c
    backends/support/${PLATFORM}/lcd_log_stub.c
    backends/support/${PLATFORM}/console.c
    backends/support/${PLATFORM}/args.c
    backends/support/${PLATFORM}/config_source.c
    backends/support/${PLATFORM}/can_bus.c)

foreach(target IN ITEMS apollo_osal apollo_hal apollo_support)
    target_include_directories(${target} PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
    if(PLATFORM STREQUAL "zephyr")
        target_include_directories(${target} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/cmake/zephyr_stubs)
    endif()
endforeach()
target_link_libraries(apollo_support PUBLIC apollo_osal apollo_hal)
message(STATUS "${PLATFORM}: skeleton compile-check only; hardware operations are unavailable")
