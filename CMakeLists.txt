cmake_minimum_required(VERSION 3.15)
project(audiomix VERSION 1.0.0 LANGUAGES C CXX)

find_package(Threads REQUIRED)
include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

option(AUDIOMIX_BUILD_TESTS "Build audiomix tests" ON)
option(AUDIOMIX_STATIC_CXX_RUNTIME
  "Embed GCC C++ and compiler runtimes in the Linux shared library" OFF)
if(AUDIOMIX_STATIC_CXX_RUNTIME AND
   (NOT CMAKE_SYSTEM_NAME STREQUAL "Linux" OR
    NOT CMAKE_CXX_COMPILER_ID STREQUAL "GNU"))
  message(FATAL_ERROR "AUDIOMIX_STATIC_CXX_RUNTIME requires GCC on Linux")
endif()
set(AUDIOMIX_SANITIZER "" CACHE STRING "address, undefined, or thread")
set_property(CACHE AUDIOMIX_SANITIZER PROPERTY STRINGS
  "" address undefined thread)
if(NOT AUDIOMIX_SANITIZER STREQUAL "" AND
   NOT AUDIOMIX_SANITIZER STREQUAL "address" AND
   NOT AUDIOMIX_SANITIZER STREQUAL "undefined" AND
   NOT AUDIOMIX_SANITIZER STREQUAL "thread")
  message(FATAL_ERROR
    "AUDIOMIX_SANITIZER must be empty, address, undefined, or thread")
endif()

function(audiomix_enable_sanitizer target)
  if(AUDIOMIX_SANITIZER STREQUAL "")
    return()
  endif()

  target_compile_options(${target} PRIVATE
    -fsanitize=${AUDIOMIX_SANITIZER}
    -fno-omit-frame-pointer)
  target_link_options(${target} PRIVATE
    -fsanitize=${AUDIOMIX_SANITIZER})
  if(AUDIOMIX_SANITIZER STREQUAL "undefined")
    target_compile_options(${target} PRIVATE
      -fno-sanitize-recover=undefined)
  endif()
endfunction()

set(CMAKE_CXX_STANDARD 11)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(audiomix SHARED src/c_api.cc)
target_sources(audiomix PRIVATE
  src/mix_engine.cc
  src/mixer_core.cc
  src/source_queue.cc
  third_party/webrtc_limiter/compute_interpolated_gain_curve.cc
  third_party/webrtc_limiter/fixed_digital_level_estimator.cc
  third_party/webrtc_limiter/interpolated_gain_curve.cc
  third_party/webrtc_limiter/limiter.cc)
target_include_directories(audiomix PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
  $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
target_include_directories(audiomix PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(audiomix PRIVATE Threads::Threads)
if(AUDIOMIX_STATIC_CXX_RUNTIME)
  target_link_options(audiomix PRIVATE
    -static-libstdc++ -static-libgcc
    -Wl,--exclude-libs,ALL -Wl,-z,defs)
endif()
set_target_properties(audiomix PROPERTIES
  CXX_VISIBILITY_PRESET hidden
  VISIBILITY_INLINES_HIDDEN YES)
audiomix_enable_sanitizer(audiomix)

add_executable(mix_minus_example examples/mix_minus_example.c)
target_link_libraries(mix_minus_example PRIVATE audiomix)
audiomix_enable_sanitizer(mix_minus_example)

install(TARGETS audiomix EXPORT audiomixTargets
  LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
  RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
  INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(FILES LICENSE.webrtc NOTICE
  DESTINATION ${CMAKE_INSTALL_DATADIR}/audiomix)
install(EXPORT audiomixTargets NAMESPACE audiomix::
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/audiomix)
configure_package_config_file(cmake/audiomixConfig.cmake.in
  ${CMAKE_CURRENT_BINARY_DIR}/audiomixConfig.cmake
  INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/audiomix)
write_basic_package_version_file(
  ${CMAKE_CURRENT_BINARY_DIR}/audiomixConfigVersion.cmake
  VERSION ${PROJECT_VERSION}
  COMPATIBILITY SameMajorVersion)
install(FILES
  ${CMAKE_CURRENT_BINARY_DIR}/audiomixConfig.cmake
  ${CMAKE_CURRENT_BINARY_DIR}/audiomixConfigVersion.cmake
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/audiomix)

if(AUDIOMIX_BUILD_TESTS)
  enable_testing()

  add_test(NAME install_smoke
    COMMAND "${CMAKE_COMMAND}"
      "-DPROJECT_BINARY_DIR=${CMAKE_BINARY_DIR}"
      "-DCONSUMER_SOURCE_DIR=${CMAKE_SOURCE_DIR}/tests/install_consumer"
      "-DSMOKE_ROOT=${CMAKE_BINARY_DIR}/install-smoke"
      "-DTEST_CONFIG=$<CONFIG>"
      "-DTEST_GENERATOR=${CMAKE_GENERATOR}"
      -P "${CMAKE_SOURCE_DIR}/tests/install_smoke.cmake")

  function(audiomix_add_cpp_test name)
    add_executable(${name} tests/${name}.cc)
    target_link_libraries(${name} PRIVATE audiomix Threads::Threads)
    target_include_directories(${name} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    audiomix_enable_sanitizer(${name})
    add_test(NAME ${name} COMMAND ${name})
  endfunction()

  add_executable(public_header_c_test tests/public_header_c_test.c)
  target_link_libraries(public_header_c_test PRIVATE audiomix)
  audiomix_enable_sanitizer(public_header_c_test)
  add_test(NAME public_header_c_test COMMAND public_header_c_test)

  add_executable(abi_smoke_test tests/abi_smoke_test.c)
  target_link_libraries(abi_smoke_test PRIVATE audiomix)
  audiomix_enable_sanitizer(abi_smoke_test)
  add_test(NAME abi_smoke_test COMMAND abi_smoke_test)

  audiomix_add_cpp_test(source_queue_test)
  target_sources(source_queue_test PRIVATE src/source_queue.cc)
  audiomix_add_cpp_test(mixer_api_test)
  audiomix_add_cpp_test(mixer_concurrency_test)
  target_compile_definitions(mixer_concurrency_test PRIVATE
    AUDIOMIX_ENABLE_TEST_HOOKS)
  target_sources(mixer_concurrency_test PRIVATE
    src/mix_engine.cc
    src/mixer_core.cc
    src/source_queue.cc
    third_party/webrtc_limiter/compute_interpolated_gain_curve.cc
    third_party/webrtc_limiter/fixed_digital_level_estimator.cc
    third_party/webrtc_limiter/interpolated_gain_curve.cc
    third_party/webrtc_limiter/limiter.cc)
  set_tests_properties(mixer_concurrency_test PROPERTIES TIMEOUT 30)
  audiomix_add_cpp_test(webrtc_gain_curve_test)
  target_sources(webrtc_gain_curve_test PRIVATE
    third_party/webrtc_limiter/compute_interpolated_gain_curve.cc
    third_party/webrtc_limiter/interpolated_gain_curve.cc)
  audiomix_add_cpp_test(webrtc_limiter_test)
  target_sources(webrtc_limiter_test PRIVATE
    third_party/webrtc_limiter/compute_interpolated_gain_curve.cc
    third_party/webrtc_limiter/fixed_digital_level_estimator.cc
    third_party/webrtc_limiter/interpolated_gain_curve.cc
    third_party/webrtc_limiter/limiter.cc)
endif()
