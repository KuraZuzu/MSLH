cmake_minimum_required(VERSION 3.22)

project(mslh VERSION 0.1.0 LANGUAGES CXX)

include(CMakePackageConfigHelpers)
include(GNUInstallDirs)

set(MSLH_STM32_DEVICE "STM32F446xx" CACHE STRING "STM32 device define required by the HAL headers.")
set(MSLH_STM32_DRIVERS_ROOT "" CACHE PATH "Path to a STM32Cube Drivers directory containing CMSIS and STM32F4xx_HAL_Driver.")
option(MSLH_PRINTF_FLOAT "Enable floating-point printf formatting with GNU newlib-nano." ON)
option(MSLH_BUILD_TESTS "Compile hardware-independent mslh regression tests." OFF)

if(NOT MSLH_STM32_DRIVERS_ROOT)
    set(_mslh_default_drivers_root "${CMAKE_CURRENT_SOURCE_DIR}/../../../Drivers")
    if(EXISTS "${_mslh_default_drivers_root}/STM32F4xx_HAL_Driver/Inc/stm32f4xx_hal_gpio.h")
        set(MSLH_STM32_DRIVERS_ROOT "${_mslh_default_drivers_root}")
    endif()
endif()

if(NOT EXISTS "${MSLH_STM32_DRIVERS_ROOT}/STM32F4xx_HAL_Driver/Inc/stm32f4xx_hal_gpio.h")
    message(FATAL_ERROR
        "MSLH_STM32_DRIVERS_ROOT must point to a Drivers directory containing "
        "STM32F4xx_HAL_Driver and CMSIS."
    )
endif()

set(MSLH_PUBLIC_HEADERS
    analog_in.h
    analog_in_dma_stream.h
    battery.h
    block.h
    button.h
    buzzer.h
    defines.h
    digital_bus_out.h
    digital_out.h
    distance_sensor_stream.h
    encoder.h
    flash_file_store.h
    imu_icm42688p.h
    map.h
    motor.h
    mslh.h
    mslh_stm32_hal.h
    mslh_types.h
    parameter_validation.h
    periodic_timer.h
    point.h
    pwm_out.h
    stm32f4_flash.h
    timer.h
    vector.h
    wheel_controller.h
    wheel_velocity_control.h
)

set(MSLH_SOURCES
    analog_in.cpp
    analog_in_dma_stream.cpp
    battery.cpp
    block.cpp
    button.cpp
    buzzer.cpp
    defines.cpp
    digital_bus_out.cpp
    digital_out.cpp
    distance_sensor_stream.cpp
    encoder.cpp
    imu_icm42688p.cpp
    map.cpp
    motor.cpp
    periodic_timer.cpp
    point.cpp
    pwm_out.cpp
    stm32f4_flash.cpp
    timer.cpp
    wheel_controller.cpp
)

add_library(stm32_headers INTERFACE)
add_library(mslh::stm32_headers ALIAS stm32_headers)

target_compile_definitions(stm32_headers INTERFACE
    ${MSLH_STM32_DEVICE}
)

target_include_directories(stm32_headers INTERFACE
    $<BUILD_INTERFACE:${MSLH_STM32_DRIVERS_ROOT}/STM32F4xx_HAL_Driver/Inc>
    $<BUILD_INTERFACE:${MSLH_STM32_DRIVERS_ROOT}/STM32F4xx_HAL_Driver/Inc/Legacy>
    $<BUILD_INTERFACE:${MSLH_STM32_DRIVERS_ROOT}/CMSIS/Device/ST/STM32F4xx/Include>
    $<BUILD_INTERFACE:${MSLH_STM32_DRIVERS_ROOT}/CMSIS/Include>
)

add_library(mslh STATIC)
add_library(mslh::mslh ALIAS mslh)

target_compile_features(mslh PUBLIC cxx_std_17)

target_sources(mslh PRIVATE ${MSLH_SOURCES})

if(MSLH_BUILD_TESTS)
    # Compile the startup regression against a stub HAL even in firmware builds.
    # Run it on a host with tests/configuration's standalone CMake project.
    add_library(mslh_configuration_compile_check OBJECT
        tests/configuration/startup_test.cpp wheel_controller.cpp motor.cpp encoder.cpp)
    target_compile_features(mslh_configuration_compile_check PRIVATE cxx_std_17)
    target_include_directories(mslh_configuration_compile_check PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    if(MSVC)
        target_compile_options(mslh_configuration_compile_check PRIVATE
            /FI${CMAKE_CURRENT_SOURCE_DIR}/tests/configuration/hal_stub.h)
    else()
        target_compile_options(mslh_configuration_compile_check PRIVATE
            -include "${CMAKE_CURRENT_SOURCE_DIR}/tests/configuration/hal_stub.h" -Wall -Wextra -Werror)
    endif()
    add_dependencies(mslh mslh_configuration_compile_check)
    add_library(mslh_wheel_control_compile_check OBJECT tests/wheel_velocity_control_test.cpp)
    target_compile_features(mslh_wheel_control_compile_check PRIVATE cxx_std_17)
    target_include_directories(mslh_wheel_control_compile_check PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    add_dependencies(mslh mslh_wheel_control_compile_check)
    add_library(mslh_flash_file_compile_check OBJECT tests/flash_file_store_test.cpp)
    target_compile_features(mslh_flash_file_compile_check PRIVATE cxx_std_17)
    target_include_directories(mslh_flash_file_compile_check PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    add_dependencies(mslh mslh_flash_file_compile_check)
endif()

target_include_directories(mslh
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}/mslh>
)

target_link_libraries(mslh
    PUBLIC
        stm32_headers
)

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_link_libraries(mslh PUBLIC m)
endif()

# Compile the retarget directly into the application. A static archive member
# may not be extracted for CubeMX syscalls.c's weak __io_putchar reference.
add_library(mslh_printf INTERFACE)
add_library(mslh::printf ALIAS mslh_printf)
set_target_properties(mslh_printf PROPERTIES EXPORT_NAME printf)
target_link_libraries(mslh_printf INTERFACE mslh)
target_sources(mslh_printf INTERFACE
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/printf_uart.cpp>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_DATADIR}/mslh/printf_uart.cpp>
)

if(MSLH_PRINTF_FLOAT AND CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_link_options(mslh_printf INTERFACE "LINKER:-u,_printf_float")
endif()

if(NOT DEFINED CMAKE_TOOLCHAIN_FILE AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(mslh PRIVATE
        -mcpu=cortex-m4
        -mthumb
        -mfpu=fpv4-sp-d16
        -mfloat-abi=hard
        -ffunction-sections
        -fdata-sections
        -fno-rtti
        -fno-exceptions
        -fno-threadsafe-statics
    )
endif()

set(MSLH_PACKAGE_DIR "${CMAKE_INSTALL_LIBDIR}/cmake/mslh")

configure_package_config_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/mslhConfig.cmake.in"
    "${CMAKE_CURRENT_BINARY_DIR}/mslhConfig.cmake"
    INSTALL_DESTINATION "${MSLH_PACKAGE_DIR}"
)

write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/mslhConfigVersion.cmake"
    VERSION "${PROJECT_VERSION}"
    COMPATIBILITY SameMajorVersion
)

install(
    TARGETS mslh stm32_headers mslh_printf
    EXPORT mslhTargets
    ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}"
    LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}"
    RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}"
)

export(
    EXPORT mslhTargets
    FILE "${CMAKE_CURRENT_BINARY_DIR}/mslhTargets.cmake"
    NAMESPACE mslh::
)

install(
    FILES ${MSLH_PUBLIC_HEADERS}
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/mslh"
)

install(
    FILES printf_uart.cpp
    DESTINATION "${CMAKE_INSTALL_DATADIR}/mslh"
)

install(
    EXPORT mslhTargets
    FILE mslhTargets.cmake
    NAMESPACE mslh::
    DESTINATION "${MSLH_PACKAGE_DIR}"
)

install(
    FILES
        "${CMAKE_CURRENT_BINARY_DIR}/mslhConfig.cmake"
        "${CMAKE_CURRENT_BINARY_DIR}/mslhConfigVersion.cmake"
    DESTINATION "${MSLH_PACKAGE_DIR}"
)
