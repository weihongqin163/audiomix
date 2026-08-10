cmake_minimum_required(VERSION 3.15)
project(audiomix VERSION 1.0.0 LANGUAGES C CXX)

find_package(Threads REQUIRED)

option(AUDIOMIX_BUILD_TESTS "Build audiomix tests" ON)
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
  $<INSTALL_INTERFACE:include>)
target_include_directories(audiomix PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(audiomix PRIVATE Threads::Threads)
set_target_properties(audiomix PROPERTIES
  CXX_VISIBILITY_PRESET hidden
  VISIBILITY_INLINES_HIDDEN YES
  VERSION ${PROJECT_VERSION}
  SOVERSION 1)

if(AUDIOMIX_BUILD_TESTS)
  enable_testing()
  function(audiomix_add_cpp_test name)
    add_executable(${name} tests/${name}.cc)
    target_link_libraries(${name} PRIVATE audiomix Threads::Threads)
    target_include_directories(${name} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    add_test(NAME ${name} COMMAND ${name})
  endfunction()

  add_executable(public_header_c_test tests/public_header_c_test.c)
  target_link_libraries(public_header_c_test PRIVATE audiomix)
  add_test(NAME public_header_c_test COMMAND public_header_c_test)

  audiomix_add_cpp_test(source_queue_test)
  target_sources(source_queue_test PRIVATE src/source_queue.cc)
  audiomix_add_cpp_test(mixer_api_test)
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
