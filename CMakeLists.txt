cmake_minimum_required(VERSION 3.22.1)

project(Gladio C)
message("Building ${PROJECT_NAME}")

set(CMAKE_VERBOSE_MAKEFILE on)
set(WARNS "-Wall -Wno-discarded-qualifiers -Wno-unused-function -Wimplicit-function-declaration -Werror=incompatible-pointer-types")
set(CMAKE_SHARED_LINKER_FLAGS "${CMAKE_SHARED_LINKER_FLAGS} -Wl,--version-script=${CMAKE_SOURCE_DIR}/export_symbols")
set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -O2 ${WARNS} -DGL_GLEXT_PROTOTYPES")

message("${CMAKE_CURRENT_SOURCE_DIR}")

include_directories(include)

add_library(GL SHARED
            src/main.c
            src/gl_calls.c
            src/glx_calls.c
            src/arrays.c
            src/ring_buffer.c
            src/gl_buffer.c
            src/gl_vao.c)