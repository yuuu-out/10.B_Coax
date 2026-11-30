#ifndef HAL_STUB_H
#define HAL_STUB_H
#include <stdint.h>
#include <stddef.h>
typedef struct {uint32_t BaudRate,WordLength,StopBits,Parity,Mode,HwFlowCtl,OverSampling,OneBitSampling,ClockPrescaler;} UART_InitTypeDef;
typedef struct {void *Instance; UART_InitTypeDef Init;} UART_HandleTypeDef;
typedef struct {uint32_t Pin,Mode,Pull,Speed,Alternate;} GPIO_InitTypeDef;
typedef int HAL_StatusTypeDef;
typedef int GPIO_PinState;
#define HAL_OK 0
#define GPIOA ((void*)1)
#define GPIOB ((void*)2)
#define USART2 ((void*)3)
#define USART2_IRQn 38
#define GPIO_PIN_0 1
#define GPIO_PIN_1 2
#define GPIO_PIN_2 4
#define GPIO_PIN_3 8
#define GPIO_PIN_RESET 0
#define GPIO_PIN_SET 1
#define GPIO_MODE_AF_PP 2
#define GPIO_NOPULL 0
#define GPIO_PULLUP 1
#define GPIO_SPEED_FREQ_HIGH 2
#define GPIO_AF7_USART2 7
#define UART_WORDLENGTH_8B 8
#define UART_STOPBITS_1 1
#define UART_PARITY_NONE 0
#define UART_MODE_TX_RX 3
#define UART_HWCONTROL_NONE 0
#define UART_OVERSAMPLING_16 16
#define UART_ONE_BIT_SAMPLE_DISABLE 0
#define UART_PRESCALER_DIV1 1
#define __HAL_RCC_GPIOA_CLK_ENABLE() ((void)0)
#define __HAL_RCC_USART2_CLK_ENABLE() ((void)0)
#define __HAL_UART_CLEAR_OREFLAG(x) ((void)(x))
#define __DMB() __sync_synchronize()
uint32_t HAL_GetTick(void);
void HAL_GPIO_WritePin(void*,uint32_t,GPIO_PinState);
void HAL_GPIO_Init(void*,GPIO_InitTypeDef*);
int HAL_UART_Init(UART_HandleTypeDef*);
int HAL_UART_Receive_IT(UART_HandleTypeDef*,uint8_t*,uint16_t);
int HAL_UART_Transmit(UART_HandleTypeDef*,uint8_t*,uint16_t,uint32_t);
void HAL_NVIC_SetPriority(int,int,int);
void HAL_NVIC_EnableIRQ(int);
void HAL_NVIC_DisableIRQ(int);
void HAL_UART_IRQHandler(UART_HandleTypeDef*);
void HAL_UART_AbortReceive(UART_HandleTypeDef*);
#endif
