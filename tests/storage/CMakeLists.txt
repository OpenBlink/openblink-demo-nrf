# SPDX-License-Identifier: BSD-3-Clause
cmake_minimum_required(VERSION 3.20.0)
find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(demo_storage_test)

target_sources(app PRIVATE main.c ../../src/app/storage.c)
target_include_directories(app PRIVATE ../../src/app
    ${ZEPHYR_OPENBLINK_MODULE_DIR}/tests/host/fixtures)
