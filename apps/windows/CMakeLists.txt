cmake_minimum_required(VERSION 3.20)
project(TimeTraceWindows LANGUAGES C CXX)

if(NOT WIN32)
  message(FATAL_ERROR "TimeTrace Windows collector must be built on Windows with MSVC or MinGW.")
endif()

option(TIMETRACE_DESKTOP "Build the native Qt Widgets desktop dashboard" OFF)
if(NOT TIMETRACE_DESKTOP)
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()
include(FetchContent)
if(POLICY CMP0135)
  cmake_policy(SET CMP0135 NEW)
endif()
FetchContent_Declare(sqlite_source
  URL https://www.sqlite.org/2026/sqlite-amalgamation-3550000.zip
      https://sqlite.org/2026/sqlite-amalgamation-3550000.zip
  TIMEOUT 120
  INACTIVITY_TIMEOUT 30
  URL_HASH SHA256=c3408626159420e3096ff78825648787eb92e3e1250ecbae1ea096cfeb1fd782)
FetchContent_Declare(json_source
  URL https://github.com/nlohmann/json/releases/download/v3.12.0/json.tar.xz
  TIMEOUT 120
  INACTIVITY_TIMEOUT 30
  URL_HASH SHA256=42f6e95cad6ec532fd372391373363b62a14af6d771056dbfc86160e6dfff7aa
  SOURCE_SUBDIR include)
FetchContent_MakeAvailable(sqlite_source json_source)
add_library(timetrace-sqlite STATIC "${sqlite_source_SOURCE_DIR}/sqlite3.c")
target_include_directories(timetrace-sqlite PUBLIC "${sqlite_source_SOURCE_DIR}")
target_compile_definitions(timetrace-sqlite PRIVATE
  SQLITE_OMIT_LOAD_EXTENSION SQLITE_DQS=0 SQLITE_TEMP_STORE=2)
configure_file("${json_source_SOURCE_DIR}/LICENSE.MIT" "${CMAKE_BINARY_DIR}/LICENSE.nlohmann-json.txt" COPYONLY)

add_library(timetrace-core INTERFACE)
target_compile_features(timetrace-core INTERFACE cxx_std_20)
target_include_directories(timetrace-core INTERFACE src)
target_compile_definitions(timetrace-core INTERFACE
  WINVER=0x0A00 _WIN32_WINNT=0x0A00 UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
if(MSVC)
  target_compile_options(timetrace-core INTERFACE /W4 /utf-8)
elseif(MINGW)
  target_compile_options(timetrace-core INTERFACE -Wall -Wextra -fexec-charset=UTF-8)
endif()

add_library(timetrace-storage STATIC src/storage.cpp src/exchange.cpp src/analytics.cpp
  src/capture.cpp src/windows_platform.cpp)
target_include_directories(timetrace-storage SYSTEM PRIVATE "${json_source_SOURCE_DIR}/include")
target_link_libraries(timetrace-storage PUBLIC timetrace-core PRIVATE timetrace-sqlite user32 ole32 wtsapi32)

add_executable(timetrace-collector src/main.cpp)
target_link_libraries(timetrace-collector PRIVATE timetrace-storage)
if(MINGW)
  target_link_options(timetrace-collector PRIVATE -municode -static)
endif()

include(CTest)
if(BUILD_TESTING)
  add_executable(collector-test tests/collector_test.cpp)
  target_link_libraries(collector-test PRIVATE timetrace-core)
  add_test(NAME collector COMMAND collector-test)
  add_executable(storage-test tests/storage_test.cpp)
  target_link_libraries(storage-test PRIVATE timetrace-storage timetrace-sqlite)
  add_test(NAME storage COMMAND storage-test)
  set_tests_properties(storage PROPERTIES RESOURCE_LOCK collector)
  add_test(NAME startup-invalid-identity COMMAND ${CMAKE_COMMAND}
    "-DCOLLECTOR=$<TARGET_FILE:timetrace-collector>" -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/startup.cmake")
  set_tests_properties(startup-invalid-identity PROPERTIES RESOURCE_LOCK collector)
  find_package(Python3 3.10 QUIET COMPONENTS Interpreter)
  if(Python3_Interpreter_FOUND)
    add_test(NAME cli-roundtrip COMMAND "${Python3_EXECUTABLE}"
      "${CMAKE_CURRENT_SOURCE_DIR}/tests/cli_roundtrip.py"
      "$<TARGET_FILE:timetrace-collector>" "$<TARGET_FILE:storage-test>")
    set_tests_properties(cli-roundtrip PROPERTIES RESOURCE_LOCK collector TIMEOUT 90)
  endif()
endif()

if(TIMETRACE_DESKTOP)
  find_package(Qt6 6.5 REQUIRED COMPONENTS Widgets Concurrent)
  add_library(timetrace-ui STATIC
    src/ui/visuals.cpp src/ui/charts.cpp src/ui/dashboard.cpp src/ui/pages.cpp src/ui/data.cpp)
  target_link_libraries(timetrace-ui PUBLIC timetrace-storage Qt6::Widgets Qt6::Concurrent)
  qt_add_resources(timetrace-ui controls PREFIX "/controls" BASE src/ui
    FILES src/ui/up.xpm src/ui/down.xpm)
  qt_add_executable(TimeTrace WIN32 src/ui/main.cpp src/ui/windows.rc)
  target_include_directories(TimeTrace PRIVATE src/ui)
  set_source_files_properties(src/ui/windows.rc PROPERTIES
    OBJECT_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/ui/timetrace.ico")
  target_link_libraries(TimeTrace PRIVATE timetrace-ui)
  if(BUILD_TESTING)
    find_package(Qt6 REQUIRED COMPONENTS Test)
    add_executable(desktop-test tests/desktop_test.cpp)
    target_link_libraries(desktop-test PRIVATE timetrace-ui Qt6::Test)
    add_test(NAME desktop COMMAND desktop-test)
    set_tests_properties(desktop PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
      RESOURCE_LOCK collector TIMEOUT 60)
  endif()
endif()
