/* Based on Waiken-Smart H743 CB V1.5 HAL LED example.
 * USART2 PA2=TX, PA3=RX; TJC screen 115200 8N1, TTL mode.
 */
#include "./SYSTEM/sys/sys.h"
#include "./SYSTEM/delay/delay.h"
#include "./SYSTEM/usart/usart.h"
#include "./BSP/LED/led.h"
#include "hmi_app.h"
#include "cap_console.h"
#include "cable_meter.h"
#include "coax_hw.h"

int main(void)
{
    sys_cache_enable();
    HAL_Init();
    if (sys_stm32_clock_init(192, 5, 2, 4) != 0) {
        while (1) { }
    }
    delay_init(480);
    led_init();
    LED0(1);
    LED1(1);
    usart_init(115200);
    printf("\r\nCoaxCable LM393 CAP LENGTH | PA15 TIM2 | C=96.47 pF/m | USART1/2 115200\r\n");
    {
        int hw_rc = coax_hw_init();
        printf("[HW] %s rc=%d | K1=PD4 K2=PD5 ADC=PA5/PA7 FREQ=PA15 | VREF=P1-3<->P1-5\r\n",
               hw_rc == 0 ? "OK" : "PARTIAL", hw_rc);
    }
    meter_init();
    cap_console_init();
    hmi_app_init();
    while (1) {
        hmi_app_task();
        cap_console_task();
    }
}
