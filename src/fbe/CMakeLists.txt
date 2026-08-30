add_library(libfbe STATIC loader.c)
set_target_properties(libfbe PROPERTIES OUTPUT_NAME "fbe" ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")
target_include_directories(libfbe PUBLIC ${FCC_INCLUDE_DIRS})
target_compile_options(libfbe PUBLIC ${FCC_QUOTE_INCLUDE_FLAGS})
target_compile_options(libfbe PRIVATE ${FCC_COMPILE_FLAGS})
target_link_options(libfbe PRIVATE ${FCC_LINK_FLAGS})
target_link_libraries(libfbe PUBLIC libfpp dl)

add_library(fbe_llvm MODULE llvm.c)
target_include_directories(fbe_llvm PRIVATE ${FCC_INCLUDE_DIRS})
target_include_directories(fbe_llvm SYSTEM PRIVATE ${LLVM_INCLUDE_DIRS})
target_compile_options(fbe_llvm PRIVATE ${FCC_QUOTE_INCLUDE_FLAGS} ${FCC_COMPILE_FLAGS})
target_link_options(fbe_llvm PRIVATE ${FCC_LINK_FLAGS})
target_link_libraries(fbe_llvm PRIVATE LLVM fcc)
set_target_properties(fbe_llvm PROPERTIES
    PREFIX ""
    SUFFIX ".so"
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
)

add_library(fbe_cranelift MODULE cranelift.c)
target_include_directories(fbe_cranelift PRIVATE ${FCC_INCLUDE_DIRS})
target_compile_options(fbe_cranelift PRIVATE ${FCC_QUOTE_INCLUDE_FLAGS} ${FCC_COMPILE_FLAGS})
target_link_options(fbe_cranelift PRIVATE ${FCC_LINK_FLAGS})
target_link_libraries(fbe_cranelift PRIVATE CRANELIFT fcc)
set_target_properties(fbe_cranelift PROPERTIES
    PREFIX ""
    SUFFIX ".so"
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
    BUILD_RPATH "${CRANELIFT_BUILD_DIR}"
    INSTALL_RPATH "${CRANELIFT_BUILD_DIR}"
)

target_link_libraries(fcc PRIVATE libfbe)
