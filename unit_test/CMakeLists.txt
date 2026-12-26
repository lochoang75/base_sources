# Standalone unit test and coverage build. It compiles the module sources
# directly, so the project's own CMakeLists.txt files are not involved.
# Usage: unit_test/run_coverage.sh
cmake_minimum_required(VERSION 3.13)
project(base_source_unit_test C CXX)
enable_testing()
find_package(Threads REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(SYSTEMD REQUIRED libsystemd)

get_filename_component(ROOT ${CMAKE_CURRENT_SOURCE_DIR}/.. ABSOLUTE)
set(CMOCKA_DIR ${ROOT}/third_party/cmocka-1.1.7)

# Same generated header as the project; the timerfd code is enabled so that it
# is tested too.
set(base_source_VERSION_MAJOR 1)
set(base_source_VERSION_MINOR 0)
set(base_source_VERSION_PATCH 0)
set(base_source_LOG_BUFFER_SIZE 4096)
set(SUPPORT_TIMER_FD_WITH_POLL ON)
set(USE_STDLOG_LOGGER ON)
configure_file(${ROOT}/cmake/config/module_config.h.in
               ${CMAKE_BINARY_DIR}/config_gen/module_config.h)

set(COVERAGE_FLAGS --coverage -fprofile-update=atomic -O0 -g)
set(COMMON_INCLUDES
    ${CMAKE_BINARY_DIR}/config_gen
    ${ROOT}/abstract/include ${ROOT}/logger/include ${ROOT}/data_structure/include
    ${ROOT}/fdmon_impl/include ${ROOT}/posix_timer/include
    ${ROOT}/threadpool/include ${ROOT}/signal_handler/include)

add_library(ut_cmocka STATIC ${CMOCKA_DIR}/src/cmocka.c)
target_include_directories(ut_cmocka PUBLIC ${CMOCKA_DIR}/include)
target_compile_definitions(ut_cmocka PRIVATE
    HAVE_SIGNAL_H HAVE_STRSIGNAL HAVE_UNISTD_H HAVE_INTTYPES_H HAVE_STRINGS_H
    HAVE_STRUCT_TIMESPEC HAVE_CLOCK_REALTIME HAVE_GCC_THREAD_LOCAL_STORAGE)
target_compile_options(ut_cmocka PRIVATE -w)

# OBJECT: always linked, because the malloc and free wrappers are always needed
add_library(ut_helper OBJECT helper/unit_helper.c)
target_link_libraries(ut_helper PUBLIC ut_cmocka)
target_include_directories(ut_helper PUBLIC helper)

add_library(ut_log_stub STATIC helper/unit_log_stub.c)
target_include_directories(ut_log_stub PRIVATE ${COMMON_INCLUDES})

# ut_module(<name> <source dir>...): static library instrumented for coverage
function(ut_module name)
    set(sources)
    foreach(dir ${ARGN})
        file(GLOB found CONFIGURE_DEPENDS ${ROOT}/${dir}/*.c ${ROOT}/${dir}/*.cpp)
        list(APPEND sources ${found})
    endforeach()
    add_library(cov_${name} STATIC ${sources})
    target_include_directories(cov_${name} PRIVATE ${COMMON_INCLUDES})
    target_compile_options(cov_${name} PRIVATE ${COVERAGE_FLAGS} $<$<COMPILE_LANGUAGE:C>:-std=gnu11>)
endfunction()

ut_module(posix_timer posix_timer/src)
ut_module(abstract abstract/src)
ut_module(fdmon fdmon_impl/src)
target_include_directories(cov_fdmon PRIVATE ${ROOT}/fdmon_impl/internal)
ut_module(threadpool threadpool/src)
ut_module(signal_handler signal_handler/src)
ut_module(logger logger/src logger/adapter/src)
target_include_directories(cov_logger PRIVATE ${ROOT}/logger/adapter/include ${SYSTEMD_INCLUDE_DIRS})

# ut_test(<name> SOURCE <file> [LIBS ...] [WRAP ...] [DEFS ...])
# WRAP lists the libc functions that the test replaces with __wrap_<function>.
function(ut_test name)
    cmake_parse_arguments(T "" "SOURCE" "LIBS;WRAP;DEFS" ${ARGN})
    add_executable(${name} ${ROOT}/${T_SOURCE})
    target_include_directories(${name} PRIVATE ${COMMON_INCLUDES})
    target_compile_definitions(${name} PRIVATE ${T_DEFS})
    target_compile_options(${name} PRIVATE -Wall -Wextra -Wno-unused-function -g)
    target_link_options(${name} PRIVATE --coverage -Wl,--wrap=malloc -Wl,--wrap=free)
    foreach(symbol ${T_WRAP})
        target_link_options(${name} PRIVATE -Wl,--wrap=${symbol})
    endforeach()
    target_link_libraries(${name} PRIVATE ${T_LIBS} ut_helper Threads::Threads)
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES TIMEOUT 20)
endfunction()

ut_test(unit_linked_list SOURCE data_structure/test/unit_linked_list.c LIBS ut_log_stub)
target_compile_options(unit_linked_list PRIVATE ${COVERAGE_FLAGS}) # header-only module

ut_test(unit_event SOURCE abstract/test/unit_event.c LIBS cov_abstract ut_log_stub)
ut_test(unit_utils SOURCE abstract/test/unit_utils.c LIBS cov_abstract ut_log_stub WRAP nanosleep)
ut_test(unit_timer SOURCE abstract/test/unit_timer.c
        LIBS cov_abstract cov_fdmon cov_abstract ut_log_stub WRAP poll timerfd_create timerfd_settime)
ut_test(unit_posix_timer SOURCE posix_timer/test/unit_posix_timer.c
        LIBS cov_posix_timer ut_log_stub WRAP timer_create timer_settime timer_delete)

# One behaviour suite, run against each of the three monitors.
foreach(type POLL SELECT EPOLL)
    string(TOLOWER ${type} lower)
    ut_test(unit_fd_mon_${lower} SOURCE fdmon_impl/test/unit_fd_mon.c
            LIBS cov_abstract cov_fdmon cov_abstract cov_posix_timer ut_log_stub
            WRAP poll select epoll_wait DEFS MON_TYPE=eMON_USE_${type} MON_IS_${type})
endforeach()

# The eventfd wake-up and the request queue of the epoll monitor
ut_test(unit_event_fd_handler SOURCE fdmon_impl/test/unit_event_fd_handler.c
        LIBS cov_fdmon cov_abstract cov_fdmon cov_abstract cov_posix_timer ut_log_stub WRAP eventfd)
target_include_directories(unit_event_fd_handler PRIVATE ${ROOT}/fdmon_impl/internal)
ut_test(unit_epoll_request_queue SOURCE fdmon_impl/test/unit_epoll_request_queue.c
        LIBS cov_abstract cov_fdmon cov_abstract cov_posix_timer ut_log_stub WRAP epoll_wait epoll_create1)
# Each of its 12 tests may run into the 3 second limit of ut_run_in_child()
set_tests_properties(unit_epoll_request_queue PROPERTIES TIMEOUT 60)

ut_test(unit_threadpool SOURCE threadpool/test/unit_threadpool.c LIBS cov_threadpool ut_log_stub
        WRAP pthread_create pthread_cond_init pthread_cond_broadcast)
ut_test(unit_signal_handler SOURCE signal_handler/test/unit_signal_handler.c
        LIBS cov_signal_handler ut_log_stub WRAP raise)
ut_test(unit_logger SOURCE logger/test/unit_logger.cpp LIBS cov_logger ${SYSTEMD_LIBRARIES}
        WRAP fopen sync syslog __syslog_chk sd_journal_send_with_location)
target_include_directories(unit_logger PRIVATE ${ROOT}/logger/adapter/include)

# socket_data.c currently returns error codes from functions that return a
# pointer. gcc rejects that, so it is only a warning here and the tests report it.
add_library(cov_socket_data STATIC ${ROOT}/apps/generic_server/socket_handler/src/socket_data.c)
target_include_directories(cov_socket_data PRIVATE ${COMMON_INCLUDES} ${ROOT}/apps/generic_server/include)
target_compile_options(cov_socket_data PRIVATE ${COVERAGE_FLAGS} -std=gnu11 -Wno-error=int-conversion)
ut_test(unit_socket_data SOURCE apps/generic_server/test/unit_socket_data.c LIBS cov_socket_data ut_log_stub)
target_include_directories(unit_socket_data PRIVATE ${ROOT}/apps/generic_server/include)
