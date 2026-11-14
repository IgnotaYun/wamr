# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

set (PLATFORM_SHARED_DIR ${CMAKE_CURRENT_LIST_DIR})

add_definitions (-DBH_PLATFORM_HORIZ)
add_definitions (-DWASM_MEM_DUAL_BUS_MIRROR=1)

set (CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -std=gnu11")

include_directories (${PLATFORM_SHARED_DIR})
include_directories (${PLATFORM_SHARED_DIR}/../include)

file (GLOB source_all ${PLATFORM_SHARED_DIR}/*.c)

set (PLATFORM_SHARED_SOURCE ${source_all})
