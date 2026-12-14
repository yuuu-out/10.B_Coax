/* STM32H743IIT6 CB V1.5 TIM5 dual-pin synchronous single-pulse (400 ns) TDR
 * driver, TDC-GP22 readback & USART1 CLI bridge.
 *
 * Verified conflict-free pins on Header P1:
 *   PH10 (P1-31) : TIM5_CH1 (AF2, 240 MHz) -> TDC-GP22 STA (START)
 *   PH11 (P1-32) : TIM5_CH2 (AF2, 240 MHz) -> Cable & Comparator -> TDC-GP22 SP1 (STOP1)
 *
 * Control channel:
 *   USART1 (PA9/PA10, onboard USB-C COM CH340X, 115200 8N1)
 */
#ifndef TDC_PULSE_PORT_H
#define TDC_PULSE_PORT_H

/* Separate bench / pulse-source firmware switch. */
#ifndef COAX_TIM5_BENCH
#define COAX_TIM5_BENCH 0
#endif

#include <stdint.h>
#include "tdc_gp22.h"

#define TDC_PULSE_TIM_INSTANCE      TIM5
#define TDC_PULSE_START_GPIO_PORT   GPIOH
#define TDC_PULSE_START_GPIO_PIN    GPIO_PIN_10   /* Header P1-31 -> STA */
#define TDC_PULSE_STOP_GPIO_PORT    GPIOH
#define TDC_PULSE_STOP_GPIO_PIN     GPIO_PIN_11   /* Header P1-32 -> Cable -> SP1 */

int tdc_pulse_port_init(TdcGp22 *tdc_dev);
void tdc_pulse_port_uart_rx_byte(uint8_t byte);
void tdc_pulse_port_task(void);

#endif
