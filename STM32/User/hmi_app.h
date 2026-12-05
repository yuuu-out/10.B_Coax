#ifndef HMI_APP_H
#define HMI_APP_H
#include "stm32h7xx_hal.h"
void hmi_app_init(void);
void hmi_app_task(void);
uint8_t hmi_app_is_pulse_active(void);
void hmi_app_rx_complete(UART_HandleTypeDef *uart);
void hmi_app_uart_error(UART_HandleTypeDef *uart);
#endif
