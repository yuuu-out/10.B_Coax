# 与原 Keil 项目逐项对应，只列出 C 文件。启动入口由 GNU 文件单独提供。
set(COAX_SOURCES
  "${COAX_ROOT}/User/main.c"
  "${COAX_ROOT}/User/stm32h7xx_it.c"
  "${COAX_ROOT}/Drivers/CMSIS/Device/ST/STM32H7xx/Source/Templates/system_stm32h7xx.c"
  "${COAX_ROOT}/User/hmi_app.c"
  "${COAX_ROOT}/User/fpga_spi_link.c"
  "${COAX_ROOT}/User/fpga_spi_port.c"
  "${COAX_ROOT}/User/cable_meter.c"
  "${COAX_ROOT}/User/tdc_gp22.c"
  "${COAX_ROOT}/User/tdc_pulse_test.c"
  "${COAX_ROOT}/User/cap_console.c"
  "${COAX_ROOT}/User/cable_cal.c"
  "${COAX_ROOT}/User/coax_hw.c"
  "${COAX_ROOT}/Drivers/SYSTEM/delay/delay.c"
  "${COAX_ROOT}/Drivers/SYSTEM/sys/sys.c"
  "${CMAKE_CURRENT_BINARY_DIR}/usart.c"
  "${COAX_ROOT}/Drivers/STM32H7xx_HAL_Driver/Src/stm32h7xx_hal.c"
  "${COAX_ROOT}/Drivers/STM32H7xx_HAL_Driver/Src/stm32h7xx_hal_adc.c"
  "${COAX_ROOT}/Drivers/STM32H7xx_HAL_Driver/Src/stm32h7xx_hal_adc_ex.c"
  "${COAX_ROOT}/Drivers/STM32H7xx_HAL_Driver/Src/stm32h7xx_hal_cortex.c"
  "${COAX_ROOT}/Drivers/STM32H7xx_HAL_Driver/Src/stm32h7xx_hal_dma.c"
  "${COAX_ROOT}/Drivers/STM32H7xx_HAL_Driver/Src/stm32h7xx_hal_dma_ex.c"
  "${COAX_ROOT}/Drivers/STM32H7xx_HAL_Driver/Src/stm32h7xx_hal_gpio.c"
  "${COAX_ROOT}/Drivers/STM32H7xx_HAL_Driver/Src/stm32h7xx_hal_pwr.c"
  "${COAX_ROOT}/Drivers/STM32H7xx_HAL_Driver/Src/stm32h7xx_hal_pwr_ex.c"
  "${COAX_ROOT}/Drivers/STM32H7xx_HAL_Driver/Src/stm32h7xx_hal_rcc.c"
  "${COAX_ROOT}/Drivers/STM32H7xx_HAL_Driver/Src/stm32h7xx_hal_rcc_ex.c"
  "${COAX_ROOT}/Drivers/STM32H7xx_HAL_Driver/Src/stm32h7xx_hal_spi.c"
  "${COAX_ROOT}/Drivers/STM32H7xx_HAL_Driver/Src/stm32h7xx_hal_spi_ex.c"
  "${COAX_ROOT}/Drivers/STM32H7xx_HAL_Driver/Src/stm32h7xx_hal_tim.c"
  "${COAX_ROOT}/Drivers/STM32H7xx_HAL_Driver/Src/stm32h7xx_hal_tim_ex.c"
  "${COAX_ROOT}/Drivers/STM32H7xx_HAL_Driver/Src/stm32h7xx_hal_uart.c"
  "${COAX_ROOT}/Drivers/STM32H7xx_HAL_Driver/Src/stm32h7xx_hal_uart_ex.c"
  "${COAX_ROOT}/Drivers/STM32H7xx_HAL_Driver/Src/stm32h7xx_hal_usart.c"
  "${COAX_ROOT}/Drivers/STM32H7xx_HAL_Driver/Src/stm32h7xx_hal_usart_ex.c"
  "${COAX_ROOT}/Drivers/BSP/LED/led.c"
)

# ARMCC 的 FILE / fputc 适配由 GNU 的 syscalls.c 替代。仅处理构建目录副本。
set(UART_SOURCE "${COAX_ROOT}/Drivers/SYSTEM/usart/usart.c")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${UART_SOURCE}")
file(READ "${UART_SOURCE}" UART_TEXT)
string(REPLACE "#if 1\n#if (__ARMCC_VERSION" "#if 0\n#if (__ARMCC_VERSION" UART_GNU "${UART_TEXT}")
if(UART_GNU STREQUAL UART_TEXT)
  message(FATAL_ERROR "USART ARMCC retarget guard changed; review MacGCC/sources.cmake")
endif()
file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/usart.c"
  CONTENT "#line 1 \"${UART_SOURCE}\"\n${UART_GNU}" @ONLY)
