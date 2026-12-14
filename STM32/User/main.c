/* Based on Waiken-Smart H743 CB V1.5 HAL LED example.
 * USART2 PA2=TX, PA3=RX; TJC screen 115200 8N1, TTL mode.
 */
#include "./SYSTEM/sys/sys.h"
#include "./SYSTEM/usart/usart.h"
#include "./BSP/LED/led.h"
#include "hmi_app.h"
#include "tdc_pulse_port.h"
#include "cable_meter.h"

int main(void)
{
    sys_cache_enable();
    HAL_Init();
    if (sys_stm32_clock_init(192, 5, 2, 4) != 0) {
        while (1) { }
    }
    led_init();
    LED0(1);
    LED1(1);
    usart_init(115200); /* Board COM: PC command & debug channel (USART1). */
#if COAX_TIM5_BENCH
    /* STM32 synchronous dual-pin continuous 400 ns pulse generator (no FPGA SPI4). */
    printf("\r\nCoaxCable STM32 SYNC PULSE | P1-31(PH10) & P1-32(PH11) 400ns 1kHz | USART1 115200\r\n");
    (void)tdc_pulse_port_init();
    while (1) tdc_pulse_port_task();
#else
    printf("\r\nCoaxCable REAL | FPGA SPI4 + GP22 SPI2 | USART2 115200\r\n");
    meter_init();
    hmi_app_init();
    while (1) hmi_app_task();
#endif
}
