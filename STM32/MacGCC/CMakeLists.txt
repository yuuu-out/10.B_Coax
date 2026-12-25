cmake_minimum_required(VERSION 3.22)
project(Coax_10B_LM393_MacGCC LANGUAGES C ASM)
set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(COAX_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/..")
include(sources.cmake)
add_executable(Coax_10B_LM393 ${COAX_SOURCES} startup_stm32h743xx.S syscalls.c)
set_target_properties(Coax_10B_LM393 PROPERTIES SUFFIX ".elf")
target_compile_definitions(Coax_10B_LM393 PRIVATE STM32H743xx USE_HAL_DRIVER USE_PWR_EXTERNAL_SOURCE_SUPPLY)
target_include_directories(Coax_10B_LM393 PRIVATE
  "${CMAKE_CURRENT_SOURCE_DIR}/cmsis-compat"
  "${COAX_ROOT}/Drivers/CMSIS/Device/ST/STM32H7xx/Include"
  "${COAX_ROOT}/Drivers/CMSIS/Include"
  "${COAX_ROOT}/Drivers/STM32H7xx_HAL_Driver/Inc"
  "${COAX_ROOT}/Drivers" "${COAX_ROOT}/User")
set(CPU_FLAGS -mcpu=cortex-m7 -mthumb -mfpu=fpv5-d16 -mfloat-abi=hard)
target_compile_options(Coax_10B_LM393 PRIVATE ${CPU_FLAGS}
  -ffunction-sections -fdata-sections
  $<$<COMPILE_LANGUAGE:C>:-Wall;-Wextra>
  $<$<CONFIG:Debug>:-Og;-g3>
  $<$<CONFIG:Release>:-O2;-g3>)
# 保留完整 newlib，支持现有格式化调用；自定义 syscalls，无半主机库。
target_link_options(Coax_10B_LM393 PRIVATE ${CPU_FLAGS} -nostartfiles
  "-T${CMAKE_CURRENT_SOURCE_DIR}/STM32H743II_FLASH.ld"
  -Wl,--gc-sections,--print-memory-usage,-z,noexecstack
  "-Wl,-Map=${CMAKE_CURRENT_BINARY_DIR}/Coax_10B_LM393.map")
set_property(TARGET Coax_10B_LM393 APPEND PROPERTY LINK_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/STM32H743II_FLASH.ld")
target_link_libraries(Coax_10B_LM393 PRIVATE m)
add_custom_command(TARGET Coax_10B_LM393 POST_BUILD
  BYPRODUCTS Coax_10B_LM393.hex Coax_10B_LM393.bin
  COMMAND ${CMAKE_OBJCOPY} -O ihex $<TARGET_FILE:Coax_10B_LM393> Coax_10B_LM393.hex
  COMMAND ${CMAKE_OBJCOPY} -O binary $<TARGET_FILE:Coax_10B_LM393> Coax_10B_LM393.bin
  COMMAND ${CMAKE_SIZE} $<TARGET_FILE:Coax_10B_LM393> VERBATIM)
