# SPDX-License-Identifier: Apache-2.0

cmake_minimum_required(VERSION 3.20.0)
find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(OpenBlink)

target_sources(app PRIVATE
    src/main.c
    src/app/blink.c
    src/app/comm.c
    src/app/core.c
    src/app/init.c
    src/app/storage.c
    src/api/api.c
    src/api/ble.c
    src/api/input.c
    src/api/led.c
    src/api/symbol.c
    src/drv/ble.c
    src/drv/ble_blink.c
    src/drv/gpio.c)

target_link_libraries(app PRIVATE MRUBYC_API)
include(${ZEPHYR_MRUBYC_MODULE_DIR}/cmake/mrubyc.cmake)
mrubyc_embed_script(app slot1 src/rb/slot1.rb)
mrubyc_embed_script(app slot2 src/rb/slot2.rb)
