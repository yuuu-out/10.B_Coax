/* Based on Waiken-Smart H743 CB V1.5 HAL LED example.
 * USART2 PA2=TX, PA3=RX; TJC screen 115200 8N1, TTL mode.
 */
#include "./SYSTEM/sys/sys.h"
#include "./SYSTEM/usart/usart.h"
#include "./BSP/LED/led.h"
#include "hmi_app.h"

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
    usart_init(115200); /* Board COM: optional debug, independent of screen. */
    hmi_app_init();
    printf("\r\nCoaxCable SIMULATION ready. NO REAL MEASUREMENTS. USART2 PA2/PA3 115200 8N1\r\n");
    while (1) {
        hmi_app_task();
    }
}
