/* STM32H743IIT6 CB V1.5 HAL SPI2 port for TDC-GP22 (Decision D14).
 *
 * Verified conflict-free pins on Header P1 (P1-34 .. P1-40):
 *   PB12 (P1-34) : TDC_SSN      (GPIO Output PP, active LOW, idle HIGH)
 *   PB13 (P1-35) : TDC_SCK      (SPI2_SCK,  AF5, CPOL=0, CPHA=1)
 *   PB14 (P1-36) : TDC_SO       (SPI2_MISO, AF5)
 *   PB15 (P1-37) : TDC_SI       (SPI2_MOSI, AF5)
 *   PD11 (P1-38) : TDC_INTN     (GPIO Input Pull-Up, active LOW)
 *   PD12 (P1-39) : TDC_RSTN     (GPIO Output PP, active LOW, idle HIGH)
 *   PD13 (P1-40) : TDC_EN_START (GPIO Output PP, active HIGH)
 *
 * Power: STRICTLY 3.3 V (P1-1/P1-3) + GND (P1-2/P1-4). Never feed 5 V!
 */
#ifndef TDC_GP22_PORT_H
#define TDC_GP22_PORT_H

#include "tdc_gp22.h"

#define TDC_GP22_SPI_INSTANCE       SPI2
#define TDC_GP22_SSN_PORT           GPIOB
#define TDC_GP22_SSN_PIN            GPIO_PIN_12
#define TDC_GP22_SCK_PORT           GPIOB
#define TDC_GP22_SCK_PIN            GPIO_PIN_13
#define TDC_GP22_MISO_PORT          GPIOB
#define TDC_GP22_MISO_PIN           GPIO_PIN_14
#define TDC_GP22_MOSI_PORT          GPIOB
#define TDC_GP22_MOSI_PIN           GPIO_PIN_15
#define TDC_GP22_INTN_PORT          GPIOD
#define TDC_GP22_INTN_PIN           GPIO_PIN_11
#define TDC_GP22_RSTN_PORT          GPIOD
#define TDC_GP22_RSTN_PIN           GPIO_PIN_12
#define TDC_GP22_EN_START_PORT      GPIOD
#define TDC_GP22_EN_START_PIN       GPIO_PIN_13

int tdc_gp22_port_init(TdcGp22 *dev, const TdcGp22Config *cfg);
int tdc_gp22_port_configure(TdcGp22 *dev, const TdcGp22Config *cfg);

#endif
