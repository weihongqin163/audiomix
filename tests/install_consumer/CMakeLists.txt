cmake_minimum_required(VERSION 3.15)
project(audiomix_install_consumer LANGUAGES C)

find_package(audiomix CONFIG REQUIRED)

add_executable(install_consumer main.c)
target_link_libraries(install_consumer PRIVATE audiomix::audiomix)

add_executable(installed_mix_minus_example
  "${CMAKE_CURRENT_LIST_DIR}/../../examples/mix_minus_example.c")
target_link_libraries(installed_mix_minus_example PRIVATE audiomix::audiomix)
