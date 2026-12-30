cmake_minimum_required(VERSION 3.24...4.5)
project(fcc LANGUAGES C)

set(CMAKE_COLOR_DIAGNOSTICS ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")

find_package(LLVM 23.1 REQUIRED CONFIG)

find_library(CRANELIFT_LIBRARY
    NAMES cranelift
    PATHS "${CRANELIFT_BUILD_DIR}"
    NO_DEFAULT_PATH
    NO_CACHE
    REQUIRED
)

add_library(Cranelift::Cranelift SHARED IMPORTED)
set_target_properties(Cranelift::Cranelift PROPERTIES IMPORTED_LOCATION "${CRANELIFT_LIBRARY}")
target_include_directories(Cranelift::Cranelift INTERFACE cranelift-c/include)

add_library(fcc_options INTERFACE)
target_compile_features(fcc_options INTERFACE c_std_23)

target_include_directories(fcc_options INTERFACE
    src
    src/fbe
    src/fcc
    src/fcc/abi
    src/fcc/ast
    src/fcc/codegen
    src/fcc/hir
    src/fcc/lexer
    src/fcc/lir
    src/fcc/mir
    src/fcc/parser
    src/fpp
    src/fpp/driver
    src/fpp/lexer
    src/fpp/mpx
    src/fpp/parser
    src/fpp/report
    src/include
)

target_compile_options(fcc_options INTERFACE
    -iquote${CMAKE_CURRENT_SOURCE_DIR}/src/fpp/libs
    -Wall
    -Wextra
    -Wpedantic
    -Wno-unused-parameter
    -fms-extensions
    $<$<CONFIG:Release>:-Wno-unused-variable>
)

if(CMAKE_C_COMPILER_ID MATCHES "^(Clang|AppleClang)$")
    target_compile_options(fcc_options INTERFACE
        -Wno-gnu-designator
        -Wno-gnu-statement-expression
        -Wno-gnu-conditional-omitted-operand
        -Wno-microsoft-anon-tag
        -ferror-limit=0
    )
elseif(CMAKE_C_COMPILER_ID STREQUAL "GNU")
    target_compile_options(fcc_options INTERFACE -fmax-errors=0)
endif()

file(MAKE_DIRECTORY "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}")
file(CREATE_LINK "${PROJECT_SOURCE_DIR}/include" "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/include" SYMBOLIC)

add_subdirectory(src/fpp)
add_subdirectory(src/fcc)
add_subdirectory(src/fbe)

set_target_properties(fbe_llvm PROPERTIES INSTALL_RPATH_USE_LINK_PATH ON)
set_target_properties(fbe_cranelift PROPERTIES INSTALL_RPATH "$<IF:$<PLATFORM_ID:Darwin>,@loader_path,$ORIGIN>")

install(TARGETS fcc fbe_llvm fbe_cranelift DESTINATION lib/fcc)
install(IMPORTED_RUNTIME_ARTIFACTS Cranelift::Cranelift DESTINATION lib/fcc)
install(DIRECTORY include DESTINATION lib/fcc FILES_MATCHING PATTERN "*.h")
install(CODE [[
    set(bindir "$ENV{DESTDIR}${CMAKE_INSTALL_PREFIX}/bin")
    file(MAKE_DIRECTORY "${bindir}")
    file(CREATE_LINK "../lib/fcc/fcc" "${bindir}/fcc" SYMBOLIC)
]])
