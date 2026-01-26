# SPDX-License-Identifier: Apache-2.0

cmake_minimum_required(VERSION 3.20.0)

# Allow Zephyr to discover custom boards under this repository's boards/.
list(APPEND BOARD_ROOT ${CMAKE_CURRENT_LIST_DIR})

# Allow Zephyr to discover project-local devicetree bindings under dts/bindings/.
list(APPEND DTS_ROOT ${CMAKE_CURRENT_LIST_DIR})

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(MakeSense_nRF52810)

target_sources(app PRIVATE src/main.c)
target_sources(app PRIVATE src/ble_sample_service.c)
zephyr_include_directories(${CMAKE_CURRENT_SOURCE_DIR}/include)
target_sources(app PRIVATE src/lib/ads1220/ads1220.c)
target_sources(app PRIVATE src/lib/lmp91000/lmp91000.c)
target_sources(app PRIVATE src/sense_task.c)
