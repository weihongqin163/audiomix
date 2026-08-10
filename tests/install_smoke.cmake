foreach(required_variable
    PROJECT_BINARY_DIR
    CONSUMER_SOURCE_DIR
    SMOKE_ROOT)
  if(NOT DEFINED ${required_variable} OR "${${required_variable}}" STREQUAL "")
    message(FATAL_ERROR "${required_variable} must be provided")
  endif()
endforeach()
if(NOT IS_ABSOLUTE "${SMOKE_ROOT}" OR "${SMOKE_ROOT}" STREQUAL "/")
  message(FATAL_ERROR "SMOKE_ROOT must be a non-root absolute path")
endif()

set(CONSUMER_BUILD_DIR "${SMOKE_ROOT}/build")
set(INSTALL_PREFIX "${SMOKE_ROOT}/prefix")
file(REMOVE_RECURSE "${CONSUMER_BUILD_DIR}" "${INSTALL_PREFIX}")

execute_process(
  COMMAND "${CMAKE_COMMAND}" --install "${PROJECT_BINARY_DIR}"
    --prefix "${INSTALL_PREFIX}"
  RESULT_VARIABLE install_result
  OUTPUT_VARIABLE install_output
  ERROR_VARIABLE install_error)
if(NOT "${install_result}" STREQUAL "0")
  message(FATAL_ERROR
    "install failed (${install_result})\n${install_output}\n${install_error}")
endif()

execute_process(
  COMMAND "${CMAKE_COMMAND}"
    -S "${CONSUMER_SOURCE_DIR}"
    -B "${CONSUMER_BUILD_DIR}"
    "-DCMAKE_PREFIX_PATH=${INSTALL_PREFIX}"
  RESULT_VARIABLE configure_result
  OUTPUT_VARIABLE configure_output
  ERROR_VARIABLE configure_error)
if(NOT "${configure_result}" STREQUAL "0")
  message(FATAL_ERROR
    "consumer configure failed (${configure_result})\n"
    "${configure_output}\n${configure_error}")
endif()

execute_process(
  COMMAND "${CMAKE_COMMAND}" --build "${CONSUMER_BUILD_DIR}"
  RESULT_VARIABLE build_result
  OUTPUT_VARIABLE build_output
  ERROR_VARIABLE build_error)
if(NOT "${build_result}" STREQUAL "0")
  message(FATAL_ERROR
    "consumer build failed (${build_result})\n${build_output}\n${build_error}")
endif()

execute_process(
  COMMAND "${CONSUMER_BUILD_DIR}/install_consumer${CMAKE_EXECUTABLE_SUFFIX}"
  RESULT_VARIABLE run_result
  OUTPUT_VARIABLE run_output
  ERROR_VARIABLE run_error)
if(NOT "${run_result}" STREQUAL "0")
  message(FATAL_ERROR
    "installed consumer failed (${run_result})\n${run_output}\n${run_error}")
endif()
