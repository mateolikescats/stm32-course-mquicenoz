# Set the minimum version of CMake that can be used
cmake_minimum_required(VERSION 3.20)

# Enable compile command to ease indexing with e.g. clangd
set(CMAKE_EXPORT_COMPILE_COMMANDS TRUE)
set(CMAKE_C_COMPILER_FORCED TRUE)
set(CMAKE_CXX_COMPILER_FORCED TRUE)

# Set target definition variables required by the toolchain file
include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/target.cmake)

# Set the toolchain file for cross-compilation
include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/gcc-arm-none-eabi.cmake)

# Project definition
project(Parcial)

# Enable CMake support for ASM and C/CPP languages
enable_language(C CXX ASM)

set(PROJECT_NAME Parcial)

# Create an executable object type
add_executable(${PROJECT_NAME})

# Include additional CMake files for flags, components, and files
include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/flags.cmake)
include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/components.cmake)
include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/files.cmake)

# Add sources to executable/library
target_sources(${PROJECT_NAME} PRIVATE
  # User defined sources
)

# Add include directories
target_include_directories(${PROJECT_NAME} PRIVATE
  # User defined include directories
)

# Compiler options
target_compile_options(${PROJECT_NAME} PRIVATE
  # User defined compiler options
)

# Add additional defined symbols
target_compile_definitions(${PROJECT_NAME} PRIVATE
  # Add additional defined symbols here
)

# Linker options
target_link_options(${PROJECT_NAME} PRIVATE 
  # User defined linker options
)

# Add additional linker search directories
target_link_directories(${PROJECT_NAME} PRIVATE
  # Add additional linker search directories here
)

# Add additional linker libraries
target_link_libraries(${PROJECT_NAME} PRIVATE
  # Add additional linker libraries here
)

# Path to the STM32Cube firmware package (adjust it if the version changes)
set(CMSIS_ROOT "/home/mateo/STM32Cube/Repository/stm32cube_fw_f4_v1283/STM32Cube_FW_F4_V1.28.0")

# CMSIS headers (core_cm4.h, stm32f4xx.h...), linked instead of copied
target_include_directories(${PROJECT_NAME} PRIVATE
    ${CMSIS_ROOT}/Drivers/CMSIS/Core/Include
    ${CMSIS_ROOT}/Drivers/CMSIS/Device/ST/STM32F4xx/Include
)

# Selects the device header inside stm32f4xx.h
target_compile_definitions(${PROJECT_NAME} PRIVATE
    STM32F411xE
)

# SystemInit(), called by the startup file before main()
target_sources(${PROJECT_NAME} PRIVATE
    ${CMSIS_ROOT}/Drivers/CMSIS/Device/ST/STM32F4xx/Source/Templates/system_stm32f4xx.c
)


# ---- HAL (linked from the STM32Cube package, like CMSIS) -----------------
# Each new peripheral adds its stm32f4xx_hal_<name>.c here AND enables
# HAL_<NAME>_MODULE_ENABLED in Core/Inc/stm32f4xx_hal_conf.h.
set(HAL_SRC ${CMSIS_ROOT}/Drivers/STM32F4xx_HAL_Driver/Src)

target_include_directories(${PROJECT_NAME} PRIVATE
    ${CMAKE_SOURCE_DIR}/Core/Inc                             # stm32f4xx_hal_conf.h and our headers
    ${CMSIS_ROOT}/Drivers/STM32F4xx_HAL_Driver/Inc           # HAL headers
)

target_sources(${PROJECT_NAME} PRIVATE
    # HAL drivers
    ${HAL_SRC}/stm32f4xx_hal.c
    ${HAL_SRC}/stm32f4xx_hal_cortex.c
    ${HAL_SRC}/stm32f4xx_hal_rcc.c
    ${HAL_SRC}/stm32f4xx_hal_rcc_ex.c
    ${HAL_SRC}/stm32f4xx_hal_flash.c
    ${HAL_SRC}/stm32f4xx_hal_pwr.c
    ${HAL_SRC}/stm32f4xx_hal_pwr_ex.c
    ${HAL_SRC}/stm32f4xx_hal_gpio.c
    ${HAL_SRC}/stm32f4xx_hal_dma.c
    ${HAL_SRC}/stm32f4xx_hal_tim.c
    ${HAL_SRC}/stm32f4xx_hal_tim_ex.c
    ${HAL_SRC}/stm32f4xx_hal_i2c.c
    ${HAL_SRC}/stm32f4xx_hal_spi.c
    ${HAL_SRC}/stm32f4xx_hal_uart.c

    # Project modules (main.c, startup, syscall.c, sysmem.c are in cmake/files.cmake)
    ${CMAKE_SOURCE_DIR}/Core/Src/stm32f4xx_it.c
    ${CMAKE_SOURCE_DIR}/Core/Src/system.c
    ${CMAKE_SOURCE_DIR}/Core/Src/blinky.c
    ${CMAKE_SOURCE_DIR}/Core/Src/i2c2.c
    ${CMAKE_SOURCE_DIR}/Core/Src/font5x7.c
    ${CMAKE_SOURCE_DIR}/Core/Src/oled.c
    ${CMAKE_SOURCE_DIR}/Core/Src/ds1307.c
    ${CMAKE_SOURCE_DIR}/Core/Src/i2c1.c
    ${CMAKE_SOURCE_DIR}/Core/Src/adxl345.c
    ${CMAKE_SOURCE_DIR}/Core/Src/ws2812.c
    ${CMAKE_SOURCE_DIR}/Core/Src/strip.c
    ${CMAKE_SOURCE_DIR}/Core/Src/uart2.c
    ${CMAKE_SOURCE_DIR}/Core/Src/cmd_parser.c
    ${CMAKE_SOURCE_DIR}/Core/Src/commands.c
    ${CMAKE_SOURCE_DIR}/Core/Src/mco.c
    ${CMAKE_SOURCE_DIR}/Core/Src/accel.c
    ${CMAKE_SOURCE_DIR}/Core/Src/vib.c
)
