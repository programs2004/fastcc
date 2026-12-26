file(GLOB LIBFCC_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/abi/*.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/ast/*.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/codegen/*.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/hir/*.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/lir/*.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/mir/*.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/lexer/*.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/parser/*.c"
)

add_library(libfcc STATIC ${LIBFCC_SOURCES})
set_target_properties(libfcc PROPERTIES OUTPUT_NAME "fcc" ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")
target_include_directories(libfcc PUBLIC ${FCC_INCLUDE_DIRS})
target_link_libraries(libfcc PUBLIC pthread dl m)

target_compile_options(libfcc PUBLIC ${FCC_QUOTE_INCLUDE_FLAGS})
target_compile_options(libfcc PRIVATE ${FCC_COMPILE_FLAGS})
target_link_options(libfcc PRIVATE ${FCC_LINK_FLAGS})

add_executable(fcc "${CMAKE_CURRENT_SOURCE_DIR}/main.c")
target_link_libraries(fcc PRIVATE libfcc)
set_target_properties(fcc PROPERTIES 
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
    ENABLE_EXPORTS ON
)

target_compile_options(fcc PRIVATE ${FCC_COMPILE_FLAGS})
target_link_options(fcc PRIVATE ${FCC_LINK_FLAGS})
