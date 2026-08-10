foreach(required_variable
    PROJECT_BINARY_DIR
    CONSUMER_SOURCE_DIR
    SMOKE_ROOT)
  if(NOT DEFINED ${required_variable} OR "${${required_variable}}" STREQUAL "")
    message(FATAL_ERROR "${required_variable} must be provided")
  endif()
endforeach()

if(NOT IS_ABSOLUTE "${PROJECT_BINARY_DIR}" OR
   NOT IS_DIRECTORY "${PROJECT_BINARY_DIR}")
  message(FATAL_ERROR "PROJECT_BINARY_DIR must be an existing absolute directory")
endif()
get_filename_component(PROJECT_BINARY_REAL "${PROJECT_BINARY_DIR}" REALPATH)

if(NOT IS_ABSOLUTE "${SMOKE_ROOT}")
  message(FATAL_ERROR "SMOKE_ROOT must be an absolute path")
endif()
get_filename_component(SMOKE_ROOT_NORMALIZED "${SMOKE_ROOT}" ABSOLUTE)
get_filename_component(SMOKE_ROOT_PARENT "${SMOKE_ROOT_NORMALIZED}" DIRECTORY)
get_filename_component(SMOKE_ROOT_NAME "${SMOKE_ROOT_NORMALIZED}" NAME)
if("${SMOKE_ROOT_NAME}" STREQUAL "" OR
   "${SMOKE_ROOT_NAME}" STREQUAL "." OR
   "${SMOKE_ROOT_NAME}" STREQUAL ".." OR
   NOT IS_DIRECTORY "${SMOKE_ROOT_PARENT}")
  message(FATAL_ERROR "SMOKE_ROOT must have an existing directory parent")
endif()
if(IS_SYMLINK "${SMOKE_ROOT_NORMALIZED}")
  message(FATAL_ERROR "SMOKE_ROOT must not be a symlink")
endif()
get_filename_component(SMOKE_ROOT_PARENT_REAL "${SMOKE_ROOT_PARENT}" REALPATH)
set(SMOKE_ROOT_REAL "${SMOKE_ROOT_PARENT_REAL}/${SMOKE_ROOT_NAME}")
set(PROJECT_BINARY_PREFIX "${PROJECT_BINARY_REAL}/")
string(FIND "${SMOKE_ROOT_REAL}" "${PROJECT_BINARY_PREFIX}"
  SMOKE_ROOT_PREFIX_INDEX)
if(NOT SMOKE_ROOT_PREFIX_INDEX EQUAL 0)
  message(FATAL_ERROR
    "SMOKE_ROOT must be a strict child of PROJECT_BINARY_DIR\n"
    "PROJECT_BINARY_DIR=${PROJECT_BINARY_REAL}\nSMOKE_ROOT=${SMOKE_ROOT_REAL}")
endif()
if(EXISTS "${SMOKE_ROOT_NORMALIZED}")
  if(NOT IS_DIRECTORY "${SMOKE_ROOT_NORMALIZED}")
    message(FATAL_ERROR "SMOKE_ROOT must be a directory")
  endif()
  get_filename_component(SMOKE_ROOT_EXISTING_REAL
    "${SMOKE_ROOT_NORMALIZED}" REALPATH)
  if(NOT "${SMOKE_ROOT_EXISTING_REAL}" STREQUAL "${SMOKE_ROOT_REAL}")
    message(FATAL_ERROR "SMOKE_ROOT realpath changed during validation")
  endif()
endif()

file(MAKE_DIRECTORY "${SMOKE_ROOT_REAL}")
get_filename_component(SMOKE_ROOT_CREATED_REAL "${SMOKE_ROOT_REAL}" REALPATH)
if(NOT "${SMOKE_ROOT_CREATED_REAL}" STREQUAL "${SMOKE_ROOT_REAL}" OR
   IS_SYMLINK "${SMOKE_ROOT_REAL}")
  message(FATAL_ERROR "SMOKE_ROOT changed while it was being created")
endif()

function(remove_smoke_target target)
  get_filename_component(target_normalized "${target}" ABSOLUTE)
  get_filename_component(target_parent "${target_normalized}" DIRECTORY)
  get_filename_component(target_parent_real "${target_parent}" REALPATH)
  if(NOT "${target_parent_real}" STREQUAL "${SMOKE_ROOT_REAL}")
    message(FATAL_ERROR "refusing to remove path outside SMOKE_ROOT: ${target}")
  endif()

  if(IS_SYMLINK "${target_normalized}")
    file(REMOVE "${target_normalized}")
  elseif(EXISTS "${target_normalized}")
    get_filename_component(target_real "${target_normalized}" REALPATH)
    set(smoke_prefix "${SMOKE_ROOT_REAL}/")
    string(FIND "${target_real}" "${smoke_prefix}" target_prefix_index)
    if(NOT target_prefix_index EQUAL 0)
      message(FATAL_ERROR
        "refusing to recursively remove path outside SMOKE_ROOT: ${target_real}")
    endif()
    file(REMOVE_RECURSE "${target_normalized}")
  endif()
endfunction()

set(CONSUMER_BUILD_DIR "${SMOKE_ROOT_REAL}/build")
set(INSTALL_PREFIX "${SMOKE_ROOT_REAL}/prefix")
remove_smoke_target("${CONSUMER_BUILD_DIR}")
remove_smoke_target("${INSTALL_PREFIX}")

set(INSTALL_CONFIG_ARGS)
set(BUILD_CONFIG_ARGS)
if(DEFINED TEST_CONFIG AND NOT "${TEST_CONFIG}" STREQUAL "")
  list(APPEND INSTALL_CONFIG_ARGS --config "${TEST_CONFIG}")
  list(APPEND BUILD_CONFIG_ARGS --config "${TEST_CONFIG}")
endif()

execute_process(
  COMMAND "${CMAKE_COMMAND}" --install "${PROJECT_BINARY_REAL}"
    ${INSTALL_CONFIG_ARGS}
    --prefix "${INSTALL_PREFIX}"
  RESULT_VARIABLE install_result
  OUTPUT_VARIABLE install_output
  ERROR_VARIABLE install_error)
if(NOT "${install_result}" STREQUAL "0")
  message(FATAL_ERROR
    "install failed (${install_result})\n${install_output}\n${install_error}")
endif()

file(GLOB_RECURSE installed_files LIST_DIRECTORIES FALSE "${INSTALL_PREFIX}/*")
set(audiomix_config_files)
foreach(installed_file IN LISTS installed_files)
  get_filename_component(installed_name "${installed_file}" NAME)
  if("${installed_name}" STREQUAL "audiomixConfig.cmake")
    list(APPEND audiomix_config_files "${installed_file}")
  endif()
endforeach()
list(LENGTH audiomix_config_files audiomix_config_count)
if(NOT audiomix_config_count EQUAL 1)
  message(FATAL_ERROR
    "expected exactly one installed audiomixConfig.cmake, found "
    "${audiomix_config_count}: ${audiomix_config_files}")
endif()
list(GET audiomix_config_files 0 audiomix_config_file)
get_filename_component(audiomix_config_dir "${audiomix_config_file}" DIRECTORY)

set(CONSUMER_GENERATOR_ARGS)
if(DEFINED TEST_GENERATOR AND NOT "${TEST_GENERATOR}" STREQUAL "")
  list(APPEND CONSUMER_GENERATOR_ARGS -G "${TEST_GENERATOR}")
endif()
execute_process(
  COMMAND "${CMAKE_COMMAND}"
    ${CONSUMER_GENERATOR_ARGS}
    -S "${CONSUMER_SOURCE_DIR}"
    -B "${CONSUMER_BUILD_DIR}"
    "-DCMAKE_PREFIX_PATH=${INSTALL_PREFIX}"
    "-Daudiomix_DIR=${audiomix_config_dir}"
    -DCMAKE_FIND_PACKAGE_NO_PACKAGE_REGISTRY=TRUE
    -DCMAKE_FIND_PACKAGE_NO_SYSTEM_PACKAGE_REGISTRY=TRUE
    -DCMAKE_FIND_USE_PACKAGE_REGISTRY=FALSE
    -DCMAKE_FIND_USE_SYSTEM_PACKAGE_REGISTRY=FALSE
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
    ${BUILD_CONFIG_ARGS}
  RESULT_VARIABLE build_result
  OUTPUT_VARIABLE build_output
  ERROR_VARIABLE build_error)
if(NOT "${build_result}" STREQUAL "0")
  message(FATAL_ERROR
    "consumer build failed (${build_result})\n${build_output}\n${build_error}")
endif()

set(consumer_candidates
  "${CONSUMER_BUILD_DIR}/install_consumer${CMAKE_EXECUTABLE_SUFFIX}")
if(DEFINED TEST_CONFIG AND NOT "${TEST_CONFIG}" STREQUAL "")
  list(APPEND consumer_candidates
    "${CONSUMER_BUILD_DIR}/${TEST_CONFIG}/install_consumer${CMAKE_EXECUTABLE_SUFFIX}")
endif()
set(consumer_executables)
foreach(consumer_candidate IN LISTS consumer_candidates)
  if(EXISTS "${consumer_candidate}" AND NOT IS_DIRECTORY "${consumer_candidate}")
    list(APPEND consumer_executables "${consumer_candidate}")
  endif()
endforeach()
list(LENGTH consumer_executables consumer_executable_count)
if(NOT consumer_executable_count EQUAL 1)
  message(FATAL_ERROR
    "expected exactly one consumer executable, found "
    "${consumer_executable_count}: ${consumer_executables}")
endif()
list(GET consumer_executables 0 consumer_executable)
execute_process(
  COMMAND "${consumer_executable}"
  RESULT_VARIABLE run_result
  OUTPUT_VARIABLE run_output
  ERROR_VARIABLE run_error)
if(NOT "${run_result}" STREQUAL "0")
  message(FATAL_ERROR
    "installed consumer failed (${run_result})\n${run_output}\n${run_error}")
endif()
