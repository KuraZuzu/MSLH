cmake_minimum_required(VERSION 3.22)
project(mslh_configuration_tests LANGUAGES CXX)
enable_testing()

set(MSLH_ROOT "${CMAKE_CURRENT_LIST_DIR}/../..")
add_executable(configuration_startup_test
    startup_test.cpp
    "${MSLH_ROOT}/wheel_controller.cpp"
    "${MSLH_ROOT}/motor.cpp"
    "${MSLH_ROOT}/encoder.cpp"
)
target_compile_features(configuration_startup_test PRIVATE cxx_std_17)
target_include_directories(configuration_startup_test PRIVATE "${MSLH_ROOT}")
if(MSVC)
    target_compile_options(configuration_startup_test PRIVATE /FI${CMAKE_CURRENT_LIST_DIR}/hal_stub.h /W4 /WX)
else()
    target_compile_options(configuration_startup_test PRIVATE
        -include "${CMAKE_CURRENT_LIST_DIR}/hal_stub.h" -Wall -Wextra -Werror)
endif()
add_test(NAME configuration_startup COMMAND configuration_startup_test)
