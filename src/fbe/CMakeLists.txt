add_library(libfbe STATIC loader.c)
set_target_properties(libfbe PROPERTIES OUTPUT_NAME "fbe")
target_link_libraries(libfbe PRIVATE fcc_options libfpp ${CMAKE_DL_LIBS})

add_library(fbe_llvm MODULE llvm.c)
set_target_properties(fbe_llvm PROPERTIES PREFIX "" SUFFIX ".so")
target_include_directories(fbe_llvm SYSTEM PRIVATE ${LLVM_INCLUDE_DIRS})
target_link_libraries(fbe_llvm PRIVATE fcc_options LLVM fcc)

add_library(fbe_cranelift MODULE cranelift.c)
set_target_properties(fbe_cranelift PROPERTIES PREFIX "" SUFFIX ".so")
target_link_libraries(fbe_cranelift PRIVATE fcc_options Cranelift::Cranelift fcc)
