cmake_minimum_required(VERSION 3.22)
project(mslh_wheel_api_consumer LANGUAGES CXX)

# Configure against an installed mslh prefix, with no application include paths.
# The consuming board supplies its HAL implementation at final firmware link.
find_package(mslh CONFIG REQUIRED)
add_library(mslh_wheel_api_consumer OBJECT wheel_api.cpp)
target_link_libraries(mslh_wheel_api_consumer PRIVATE mslh::mslh)
add_library(mslh_flash_api_consumer OBJECT flash_api.cpp)
target_link_libraries(mslh_flash_api_consumer PRIVATE mslh::mslh)
