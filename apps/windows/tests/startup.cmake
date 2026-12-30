# Exercise the real executable in an isolated profile. It must fail before
# inspecting any foreground app when an existing installation ID is corrupt.
set(profile "${CMAKE_CURRENT_BINARY_DIR}/test-profile")
file(MAKE_DIRECTORY "${profile}/TimeTrace")
set(device "${profile}/TimeTrace/device_id.txt")
file(WRITE "${device}" "invalid-test-id\n")
execute_process(
  COMMAND "${CMAKE_COMMAND}" -E env "LOCALAPPDATA=${profile}" "${COLLECTOR}"
  RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE errors TIMEOUT 10)
if(NOT result EQUAL 1 OR NOT errors MATCHES "device ID")
  message(FATAL_ERROR "Unexpected startup result: ${result}: ${errors}")
endif()
file(READ "${device}" after)
if(NOT after STREQUAL "invalid-test-id\n" OR EXISTS "${profile}/TimeTrace/segments.jsonl")
  message(FATAL_ERROR "Collector wrote data under an invalid identity")
endif()
