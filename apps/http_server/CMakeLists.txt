set(app_name http_server)
#add_subdirectory(adapter)
#add_subdirectory(config_parser)
#add_subdirectory(event_handler)

add_executable(${app_name} ${CMAKE_CURRENT_SOURCE_DIR}/src/main.c)
target_include_directories(${app_name} PRIVATE  ${PROJECT_SOURCE_DIR}/signal_handler/include)
target_include_directories(${app_name} PRIVATE  ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(${app_name} PRIVATE blogger signal_handler)
