cmake_minimum_required(VERSION 3.22)
project(fcc LANGUAGES C)

set(CMAKE_C_STANDARD 23)
set(CMAKE_COLOR_DIAGNOSTICS ON)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

find_package(LLVM 23.1 REQUIRED CONFIG)
get_filename_component(FCC_CRANELIFT_OUTPUT_DIR "${CMAKE_BINARY_DIR}/../target/release" ABSOLUTE)

find_library(FCC_CRANELIFT_LIBRARY
    NAMES cranelift
    PATHS "${FCC_CRANELIFT_OUTPUT_DIR}"
    NO_DEFAULT_PATH
    REQUIRED
)

add_library(CRANELIFT SHARED IMPORTED GLOBAL)
set_target_properties(CRANELIFT PROPERTIES IMPORTED_LOCATION "${FCC_CRANELIFT_LIBRARY}")
target_include_directories(CRANELIFT INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/cranelift-c/include")
set(CRANELIFT_BUILD_DIR "${FCC_CRANELIFT_OUTPUT_DIR}")

set(FCC_INCLUDE_DIRS
    ${CMAKE_CURRENT_SOURCE_DIR}/cranelift-c/include
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}/src/fbe
    ${CMAKE_CURRENT_SOURCE_DIR}/src/fcc
    ${CMAKE_CURRENT_SOURCE_DIR}/src/fcc/abi
    ${CMAKE_CURRENT_SOURCE_DIR}/src/fcc/ast
    ${CMAKE_CURRENT_SOURCE_DIR}/src/fcc/codegen
    ${CMAKE_CURRENT_SOURCE_DIR}/src/fcc/hir
    ${CMAKE_CURRENT_SOURCE_DIR}/src/fcc/lexer
    ${CMAKE_CURRENT_SOURCE_DIR}/src/fcc/lir
    ${CMAKE_CURRENT_SOURCE_DIR}/src/fcc/mir
    ${CMAKE_CURRENT_SOURCE_DIR}/src/fcc/parser
    ${CMAKE_CURRENT_SOURCE_DIR}/src/fpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/fpp/driver
    ${CMAKE_CURRENT_SOURCE_DIR}/src/fpp/lexer
    ${CMAKE_CURRENT_SOURCE_DIR}/src/fpp/mpx
    ${CMAKE_CURRENT_SOURCE_DIR}/src/fpp/parser
    ${CMAKE_CURRENT_SOURCE_DIR}/src/fpp/report
    ${CMAKE_CURRENT_SOURCE_DIR}/src/include
)

set(FCC_QUOTE_INCLUDE_FLAGS
    -iquote${CMAKE_CURRENT_SOURCE_DIR}/src/fpp/libs
)

# Warning flags
set(FCC_FLAGS_CORE
    -Wall
    -Wextra
    -Wpedantic
    -Wno-unused-parameter
)

# Enable GNU extensions
set(FCC_FLAGS_GNU
    $<$<C_COMPILER_ID:Clang,AppleClang>:-Wno-gnu-designator>
    $<$<C_COMPILER_ID:Clang,AppleClang>:-Wno-gnu-statement-expression>
    $<$<C_COMPILER_ID:Clang,AppleClang>:-Wno-gnu-conditional-omitted-operand>
)

# Enable MSVC extensions
set(FCC_FLAGS_MSVC
    -fms-extensions
    $<$<C_COMPILER_ID:Clang,AppleClang>:-Wno-microsoft-anon-tag>
)

set(FCC_FLAGS_RELEASE
    $<$<CONFIG:Release>:-Wno-unused-variable>
)

# Show all compile errors without truncation
set(FCC_FLAGS_ERROR_LIMIT
    $<$<C_COMPILER_ID:GNU>:-fmax-errors=0>
    $<$<C_COMPILER_ID:Clang,AppleClang>:-ferror-limit=0>
)

set(FCC_COMPILE_FLAGS
    ${FCC_FLAGS_CORE}
    ${FCC_FLAGS_GNU}
    ${FCC_FLAGS_MSVC}
    ${FCC_FLAGS_RELEASE}
    ${FCC_FLAGS_ERROR_LIMIT}
)

file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
file(CREATE_LINK "${PROJECT_SOURCE_DIR}/include" "${CMAKE_BINARY_DIR}/bin/include" SYMBOLIC)

add_subdirectory(src/fpp)
add_subdirectory(src/fcc)
add_subdirectory(src/fbe)
