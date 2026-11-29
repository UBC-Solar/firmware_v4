cmake_minimum_required(VERSION 3.22)

#
# This file is generated only once,
# and is not re-generated if converter is called multiple times.
#
# User is free to modify the file as much as necessary
#

# Setup compiler settings
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS ON)


# Define the build type
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE "Debug")
endif()

# Set the project name
set(CMAKE_PROJECT_NAME hvc)

# Enable compile command to ease indexing with e.g. clangd
set(CMAKE_EXPORT_COMPILE_COMMANDS TRUE)

# Core project settings
project(${CMAKE_PROJECT_NAME})
message("Build type: " ${CMAKE_BUILD_TYPE})

# Enable CMake support for ASM and C languages
enable_language(C ASM)

# Create an executable object type
add_executable(${CMAKE_PROJECT_NAME})

# Add STM32CubeMX generated sources
add_subdirectory(cube/cmake/stm32cubemx)

# Link directories setup
target_link_directories(${CMAKE_PROJECT_NAME} PRIVATE
    # Add user defined library search paths
)

# Add sources to executable
target_sources(${CMAKE_PROJECT_NAME} PRIVATE
    # Add user sources here
    ${CMAKE_CURRENT_SOURCE_DIR}/app/hvc_main.c
    ${CMAKE_CURRENT_SOURCE_DIR}/app/fsm.c
    ${CMAKE_CURRENT_SOURCE_DIR}/app/can_messages.c
    ${CMAKE_CURRENT_SOURCE_DIR}/app/debug_output.c
    ${CMAKE_CURRENT_SOURCE_DIR}/app/tests.c

    ${CMAKE_CURRENT_SOURCE_DIR}/runtime/adc_runtime.c
    ${CMAKE_CURRENT_SOURCE_DIR}/runtime/gpio_runtime.c
    ${CMAKE_CURRENT_SOURCE_DIR}/runtime/shunt_runtime.c

    ${CMAKE_CURRENT_SOURCE_DIR}/driver/uart_driver.c
    ${CMAKE_CURRENT_SOURCE_DIR}/driver/adc_driver.c
    ${CMAKE_CURRENT_SOURCE_DIR}/driver/gpio_driver.c
    ${CMAKE_CURRENT_SOURCE_DIR}/driver/i2c_driver.c
    ${CMAKE_CURRENT_SOURCE_DIR}/driver/can_driver.c
    ${CMAKE_CURRENT_SOURCE_DIR}/driver/reset_record.c

    ${CMAKE_CURRENT_SOURCE_DIR}/../../common/debug_io/debug_io.c
)

# Add include paths
target_include_directories(${CMAKE_PROJECT_NAME} PRIVATE
    # Add user defined include paths
    ${CMAKE_CURRENT_SOURCE_DIR}/app
    ${CMAKE_CURRENT_SOURCE_DIR}/driver
    ${CMAKE_CURRENT_SOURCE_DIR}/runtime
    ${CMAKE_CURRENT_SOURCE_DIR}/../../common/debug_io
    ${CMAKE_CURRENT_SOURCE_DIR}/../../common/car_configs
)

# Add project symbols (macros)
target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE
    # Add user defined symbols
)

# Commit hash sent over CAN (generates git_version_generated.h each build)
include(${CMAKE_CURRENT_SOURCE_DIR}/../../common/git_version/git_version.cmake)

# Remove wrong libob.a library dependency when using cpp files
list(REMOVE_ITEM CMAKE_C_IMPLICIT_LINK_LIBRARIES ob)

# Add linked libraries
target_link_libraries(${CMAKE_PROJECT_NAME}
    stm32cubemx

    # Add user defined libraries
)
