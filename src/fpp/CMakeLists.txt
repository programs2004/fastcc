file(GLOB LIBFPP_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/driver/*.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/lexer/*.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/libs/*.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/libs/linux/*.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/libs/mpv/*.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/parser/*.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/report/*.c"
)

add_library(libfpp STATIC ${LIBFPP_SOURCES})
set_target_properties(libfpp PROPERTIES OUTPUT_NAME "fpp" ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")
target_include_directories(libfpp PUBLIC ${FCC_INCLUDE_DIRS})
target_compile_options(libfpp PUBLIC ${FCC_QUOTE_INCLUDE_FLAGS})
target_compile_options(libfpp PRIVATE ${FCC_COMPILE_FLAGS})
target_link_options(libfpp PRIVATE ${FCC_LINK_FLAGS})

if(NOT STANDARD_INCLUDE_DIR)
    set(STANDARD_INCLUDE_DIR "${CMAKE_SOURCE_DIR}/include")
endif()
target_compile_definitions(libfpp PRIVATE STANDARD_INCLUDE_DIR=\"${STANDARD_INCLUDE_DIR}\")
