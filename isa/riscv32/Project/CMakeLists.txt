cmake_minimum_required(VERSION 3.13)

# RISC-V toolchain lookup (three-tier fallback, highest priority first):
#   1. Cache variable:  cmake -DRISCV_TOOLCHAIN_DIR=<path> ...
#   2. Environment var: RISCV_TOOLCHAIN_DIR  (setx RISCV_TOOLCHAIN_DIR "<path>")
#   3. Default:         <this dir>/../Compiler/riscv-none-elf-gcc
# <path> must point to the toolchain ROOT (the folder that contains bin/).
if (NOT DEFINED RISCV_TOOLCHAIN_DIR)
    if (DEFINED ENV{RISCV_TOOLCHAIN_DIR})
        set(RISCV_TOOLCHAIN_DIR "$ENV{RISCV_TOOLCHAIN_DIR}")
    else ()
        set(RISCV_TOOLCHAIN_DIR "${CMAKE_CURRENT_LIST_DIR}/../Compiler/riscv-none-elf-gcc")
    endif ()
endif ()
set(RISCV_TOOLCHAIN_DIR "${RISCV_TOOLCHAIN_DIR}" CACHE PATH "RISC-V toolchain root")
set(TOOLCHAIN_BIN "${RISCV_TOOLCHAIN_DIR}/bin")

if (CMAKE_HOST_WIN32)
    set(TOOLCHAIN_EXE_SUFFIX ".exe")
else ()
    set(TOOLCHAIN_EXE_SUFFIX "")
endif ()

set(CMAKE_SYSTEM_NAME Generic)
set(CMAKE_C_COMPILER "${TOOLCHAIN_BIN}/riscv-none-elf-gcc${TOOLCHAIN_EXE_SUFFIX}")
set(CMAKE_ASM_COMPILER "${TOOLCHAIN_BIN}/riscv-none-elf-gcc${TOOLCHAIN_EXE_SUFFIX}")
set(CMAKE_OBJCOPY "${TOOLCHAIN_BIN}/riscv-none-elf-objcopy${TOOLCHAIN_EXE_SUFFIX}")
set(CMAKE_SIZE "${TOOLCHAIN_BIN}/riscv-none-elf-size${TOOLCHAIN_EXE_SUFFIX}")

# Get project name
get_filename_component(PROJECT_TOP_NAME "${CMAKE_CURRENT_LIST_DIR}" ABSOLUTE)
get_filename_component(PROJECT_NAME "${PROJECT_TOP_NAME}" NAME)
project(${PROJECT_NAME} LANGUAGES C ASM)

# Project paths
set(PROJECT_DIR "${CMAKE_SOURCE_DIR}")
set(MAP_FILE "${CMAKE_BINARY_DIR}/${PROJECT_NAME}.map")
set(STARTUP_SOURCE "${PROJECT_DIR}/Startup/startup.s")
set(LINKER_SCRIPT "${PROJECT_DIR}/Ld/linker.ld")
set(FIRMWARE_DIR "${PROJECT_DIR}/Firmware")

# Platform options (rv32im or rv32imc when MR_USE_COMPONENT_XVM_RISCV32_C is enabled)
set(RISCV_MARCH "rv32im" CACHE STRING "RISC-V -march (selects newlib-nano multilib)")
set(RISCV_FLAGS -march=${RISCV_MARCH} -mabi=ilp32)

# Third party libraries
set(NEWLIBC_NANO_SPEC --specs=nano.specs)

# Collect source files
file(GLOB PERIPHERAL_SOURCES CONFIGURE_DEPENDS "${PROJECT_DIR}/Peripheral/*.c")
file(GLOB SOURCES CONFIGURE_DEPENDS "${PROJECT_DIR}/User/*.c")
file(GLOB CALL_SOURCES CONFIGURE_DEPENDS "${PROJECT_DIR}/User/Call/*.c")

# Define executable
add_executable(${PROJECT_NAME}
        ${STARTUP_SOURCE}
        ${PERIPHERAL_SOURCES}
        ${SOURCES}
        ${CALL_SOURCES}
)
set_target_properties(${PROJECT_NAME} PROPERTIES
        SUFFIX ".elf"
        C_STANDARD 99
        C_STANDARD_REQUIRED ON
        LINK_DEPENDS "${LINKER_SCRIPT}"
        LINKER_LANGUAGE C
)

# Include directories
target_include_directories(${PROJECT_NAME} PRIVATE
        "${PROJECT_DIR}/Include"
)

# Compile options
target_compile_options(${PROJECT_NAME} PRIVATE
        ${RISCV_FLAGS}
        ${NEWLIBC_NANO_SPEC}
        -ffreestanding -fno-builtin
        -ffunction-sections -fdata-sections
        -Wall -Wextra -Wshadow -Wuninitialized
)

# Link options
target_link_options(${PROJECT_NAME} PRIVATE
        ${RISCV_FLAGS}
        ${NEWLIBC_NANO_SPEC}
        -nostartfiles
        -Wl,--gc-sections
        "-T${LINKER_SCRIPT}"
        "-Wl,-Map,${MAP_FILE}"
)

# Generate binary firmware and report section sizes
add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory ${FIRMWARE_DIR}
        COMMAND ${CMAKE_OBJCOPY} -O binary
        $<TARGET_FILE:${PROJECT_NAME}>
        ${FIRMWARE_DIR}/${PROJECT_NAME}.bin
        COMMAND ${CMAKE_SIZE} $<TARGET_FILE:${PROJECT_NAME}>
        VERBATIM
)
