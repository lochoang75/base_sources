project(picohttp VERSION 1.0.0 LANGUAGES C)
set(library_name picohttp)
add_library(${library_name} STATIC ${CMAKE_CURRENT_SOURCE_DIR}/picohttpparser.c)
target_include_directories(${library_name} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
