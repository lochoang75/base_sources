# Base source
Base source to re-use in multiple project(C sources)
## Folder structure
```text
abstract
   |-- CMakeLists.txt
   |-- include
   |   |-- abstract_config.h
   |   |-- abstract_enum.h
   |   |-- abstract_errors.h
   |   |-- abstract_event.h
   |   |-- abstract_fd_mon.h
   |   |-- abstract_string_helper.h
   |-- src
   |   |-- abstract_event.c
   |   |-- abstract_fd_mon.c
   |   |-- abstract_string_helper.c
   |-- test
   |   |-- CMakeLists.txt
   |   |-- test_pollfd_mon.c
data_structure
   |-- CMakeLists.txt
   |-- include
   |   |-- linked_list.h
   |-- test
   |   |-- CMakeLists.txt
   |   |-- test_list.c
fdmon_impl
   |-- CMakeLists.txt
   |-- include
   |   |-- mon_factory.h
   |-- internal
   |   |-- epollfd_mon.h
   |   |-- pollfd_mon.h
   |   |-- selectfd_mon.h
   |-- src
   |   |-- epollfd_mon.c
   |   |-- mon_factory.c
   |   |-- pollfd_mon.c
   |   |-- selectfd_mon.c
logger
   |-- CMakeLists.txt
   |-- include
   |   |-- blogger.h
   |-- src
   |   |-- blogger.c
   |-- test
   |   |-- logger_test.c
script
   |-- run_unit_testapp.sh
signal_handler
   |-- CMakeLists.txt
   |-- include
   |   |-- signal_handler.h
   |-- src
   |   |-- signal_handler.c
   |-- test
   |   |-- CMakeLists.txt
   |   |-- signal_test.c
```
- **abstract** is the abstration of the base source, only the abstract info should be store here
- **data_structure** data structure to be use project wide
- **logger** logger for project wide
- **signal_handler** signal handle and backtrace
- **fdmon_impl** concrete implement for fd monitor on linux
- **third_party** third party sources
## How to build
```bash
mkdir build
cd build && cmake ..
make
```
## Testing
Unit tests and coverage are maintained by Claude (AI), acting as the project tester.
- **Writes** the unit tests (`unit_*` files in each module's `test` folder) and the `unit_test` folder
- **Does not edit** the handwritten source code
- **Proposes** fixes with file, line and explanation; the owner decides and applies them

Run all unit tests and print the coverage report:
```bash
unit_test/run_coverage.sh
```
The script builds in `/tmp`. It needs `cmake`, `pkg-config`, `python3` and the libsystemd development files.
A failed test can point to a known bug in the source: see `unit_test/proposed_fixes.patch` for the proposed fixes.

## Note
This product code is written by hand, handmade..