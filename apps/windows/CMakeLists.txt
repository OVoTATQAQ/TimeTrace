cmake_minimum_required(VERSION 3.20)
project(TimeTraceWindowsCollector LANGUAGES CXX)

if(NOT WIN32)
  message(FATAL_ERROR "TimeTrace Windows collector must be built on Windows with MSVC or MinGW.")
endif()

set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
add_library(timetrace-core INTERFACE)
target_compile_features(timetrace-core INTERFACE cxx_std_20)
target_include_directories(timetrace-core INTERFACE src)
target_compile_definitions(timetrace-core INTERFACE
  WINVER=0x0A00 _WIN32_WINNT=0x0A00 UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
if(MSVC)
  target_compile_options(timetrace-core INTERFACE /W4 /utf-8)
elseif(MINGW)
  target_compile_options(timetrace-core INTERFACE -Wall -Wextra -fexec-charset=UTF-8)
  target_link_options(timetrace-core INTERFACE -static)
endif()

add_executable(timetrace-collector src/main.cpp)
target_link_libraries(timetrace-collector PRIVATE timetrace-core user32 ole32)

include(CTest)
if(BUILD_TESTING)
  add_executable(collector-test tests/collector_test.cpp)
  target_link_libraries(collector-test PRIVATE timetrace-core)
  add_test(NAME collector COMMAND collector-test)
  add_test(NAME startup-invalid-identity COMMAND ${CMAKE_COMMAND}
    "-DCOLLECTOR=$<TARGET_FILE:timetrace-collector>" -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/startup.cmake")
endif()
