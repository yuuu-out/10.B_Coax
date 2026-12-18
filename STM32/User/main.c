/* Based on Waiken-Smart H743 CB V1.5 HAL LED example.
 * USART2 PA2=TX, PA3=RX; TJC screen 115200 8N1, TTL mode.
 */
#include "./SYSTEM/sys/sys.h"
#include "./SYSTEM/delay/delay.h"
#include "./SYSTEM/usart/usart.h"
#include "./BSP/LED/led.h"
#include "hmi_app.h"
#include "tdc_gp22_port.h"
#include "tdc_pulse_port.h"
#include "cable_meter.h"
#include "coax_hw.h"

#if COAX_TIM5_BENCH
static TdcGp22 g_tdc;
#endif

int main(void)      
{
    sys_cache_enable();
    HAL_Init();
    if (sys_stm32_clock_init(192, 5, 2, 4) != 0) {
        while (1) { }
    }
    delay_init(480); /* Initialize g_fac_us=480 for delay.c HAL_Delay()/delay_ms()/delay_us() */
    led_init();
    LED0(1);
    LED1(1);
    usart_init(115200); /* Board COM: PC command & debug channel (USART1). */
#if COAX_TIM5_BENCH
    /* STM32 synchronous dual-pin single-pulse (400 ns) + TDC-GP22 time readback (no FPGA SPI4). */
    {
        int tdc_rc;
        uint8_t reg1_hi = 0U;
        uint16_t tdc_stat = 0U;

        printf("\r\nCoaxCable STM32 1-SHOT TDC | P1-31(PH10)->STA, P1-32(PH11)->Cable->SP1 | 400ns | USART1 115200\r\n");
        tdc_rc = tdc_gp22_port_init(&g_tdc, NULL);
        (void)tdc_gp22_read_reg1_hi(&g_tdc, &reg1_hi);
        if (tdc_rc == TDC_GP22_OK) {
            (void)tdc_gp22_read_stat(&g_tdc, &tdc_stat);
            printf("TDC-GP22 SPI2 self-test PASS (0x81/0xB5 OK, reg1_hi=0x%02X, stat=0x%04X)\r\n",
                   (unsigned)reg1_hi, (unsigned)tdc_stat);
        } else {
            printf("TDC-GP22 SPI2 init FAIL rc=%d reg1_hi=0x%02X (check 3.3V/GND & P1-34..40, then send SELF)\r\n",
                   tdc_rc, (unsigned)reg1_hi);
        }
        (void)tdc_pulse_port_init(&g_tdc);
        while (1) tdc_pulse_port_task();
    }
#else
    printf("\r\nCoaxCable REAL | Screen USART2 + PC Cmd/Log USART1 115200 | TIM5 400ns + GP22 SPI2 (SP1 FALL)\r\n");
    {
        int hw_rc = coax_hw_init();
        printf("[HW] Init %s (rc=%d) | K1=PD4(P2-37) K2=PD5(P2-36) | ADC1=PA5(P1-18) ADC2=PA7(P1-20) | FREQ=PA15(P2-43 TIM2) | VREF=P1-3<->P1-5\r\n",
               (hw_rc == 0) ? "OK" : "PARTIAL", hw_rc);
    }
    meter_init();
    (void)tdc_pulse_port_init(meter_get_tdc());
    hmi_app_init();
    while (1) {
        hmi_app_task();
        tdc_pulse_port_task();
    }
#endif
}

