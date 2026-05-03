set(CMAKE_SYSTEM_NAME Generic)
set(CMAKE_SYSTEM_VERSION 1)
cmake_minimum_required(VERSION 3.25)

set(CMAKE_C_COMPILER arm-none-eabi-gcc)
set(CMAKE_CXX_COMPILER arm-none-eabi-g++)
set(CMAKE_ASM_COMPILER arm-none-eabi-gcc)
set(CMAKE_AR arm-none-eabi-ar)
set(CMAKE_OBJCOPY arm-none-eabi-objcopy)
set(CMAKE_OBJDUMP arm-none-eabi-objdump)
set(SIZE arm-none-eabi-size)
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)

project(firmware C CXX ASM)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_C_STANDARD 11)

# STM32L053R8: Cortex-M0+, soft float, 32 MHz
add_compile_options(-mcpu=cortex-m0plus -mthumb -mthumb-interwork)
add_compile_options(-mfloat-abi=soft)
add_compile_options(-ffunction-sections -fdata-sections -fno-common -fmessage-length=0)

add_compile_options($<$<COMPILE_LANGUAGE:ASM>:-x$<SEMICOLON>assembler-with-cpp>)

if ("${CMAKE_BUILD_TYPE}" STREQUAL "Release")
    add_compile_options(-Ofast)
elseif ("${CMAKE_BUILD_TYPE}" STREQUAL "RelWithDebInfo")
    add_compile_options(-Ofast -g)
elseif ("${CMAKE_BUILD_TYPE}" STREQUAL "MinSizeRel")
    add_compile_options(-Os)
else ()
    add_compile_options(-O0 -g)
endif ()

add_definitions(
    -DDEBUG
    -DUSE_FULL_LL_DRIVER
    -DSTM32L053xx
    -DHSE_VALUE=8000000
    -DHSI_VALUE=16000000
    -DLSE_VALUE=32768
    -DLSI_VALUE=37000
    -DVDD_VALUE=3300
)

include_directories(
    Core/Inc
    Drivers/STM32L0xx_LL_Driver/Inc
    Drivers/CMSIS/Device/ST/STM32L0xx/Include
    Drivers/CMSIS/Include
)

list(APPEND LL_SOURCES
    Drivers/STM32L0xx_LL_Driver/Src/stm32l0xx_ll_gpio.c
    Drivers/STM32L0xx_LL_Driver/Src/stm32l0xx_ll_usart.c
    Drivers/STM32L0xx_LL_Driver/Src/stm32l0xx_ll_rcc.c
    Drivers/STM32L0xx_LL_Driver/Src/stm32l0xx_ll_utils.c
    Drivers/STM32L0xx_LL_Driver/Src/stm32l0xx_ll_exti.c
    Drivers/STM32L0xx_LL_Driver/Src/stm32l0xx_ll_pwr.c
    Drivers/STM32L0xx_LL_Driver/Src/stm32l0xx_ll_dma.c
    Drivers/STM32L0xx_LL_Driver/Src/stm32l0xx_ll_adc.c
    Drivers/STM32L0xx_LL_Driver/Src/stm32l0xx_ll_comp.c
    Drivers/STM32L0xx_LL_Driver/Src/stm32l0xx_ll_crc.c
    Drivers/STM32L0xx_LL_Driver/Src/stm32l0xx_ll_crs.c
    Drivers/STM32L0xx_LL_Driver/Src/stm32l0xx_ll_dac.c
    Drivers/STM32L0xx_LL_Driver/Src/stm32l0xx_ll_i2c.c
    Drivers/STM32L0xx_LL_Driver/Src/stm32l0xx_ll_lptim.c
    Drivers/STM32L0xx_LL_Driver/Src/stm32l0xx_ll_lpuart.c
    Drivers/STM32L0xx_LL_Driver/Src/stm32l0xx_ll_rng.c
    Drivers/STM32L0xx_LL_Driver/Src/stm32l0xx_ll_rtc.c
    Drivers/STM32L0xx_LL_Driver/Src/stm32l0xx_ll_spi.c
    Drivers/STM32L0xx_LL_Driver/Src/stm32l0xx_ll_tim.c
)

list(APPEND SOURCES
    Core/Src/main.c
    Core/Src/init.c
    Core/Src/swd.c
    Core/Src/dap_bridge.c
    Core/Src/stm32l0xx_it.c
    Core/Src/syscalls.c
    Core/Src/sysmem.c
    Core/Src/system_stm32l0xx.c
    startup_stm32l053xx.s
    ${LL_SOURCES}
)

set(LINKER_SCRIPT ${CMAKE_SOURCE_DIR}/STM32L053R8Tx_FLASH.ld)

add_link_options(-Wl,-gc-sections,--print-memory-usage,-Map=${PROJECT_BINARY_DIR}/${PROJECT_NAME}.map)
add_link_options(-mcpu=cortex-m0plus -mthumb -mthumb-interwork)
add_link_options(-mfloat-abi=soft)
add_link_options(-T ${LINKER_SCRIPT})

add_executable(${PROJECT_NAME}.elf ${SOURCES} ${LINKER_SCRIPT})

set(HEX_FILE ${PROJECT_BINARY_DIR}/${PROJECT_NAME}.hex)
set(BIN_FILE ${PROJECT_BINARY_DIR}/${PROJECT_NAME}.bin)

add_custom_command(TARGET ${PROJECT_NAME}.elf POST_BUILD
    COMMAND ${CMAKE_OBJCOPY} -Oihex $<TARGET_FILE:${PROJECT_NAME}.elf> ${HEX_FILE}
    COMMAND ${CMAKE_OBJCOPY} -Obinary $<TARGET_FILE:${PROJECT_NAME}.elf> ${BIN_FILE}
    COMMAND ${SIZE} $<TARGET_FILE:${PROJECT_NAME}.elf>
    COMMENT "Building ${HEX_FILE}\nBuilding ${BIN_FILE}"
)
