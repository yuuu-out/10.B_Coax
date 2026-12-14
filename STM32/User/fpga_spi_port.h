/* STM32H743IIT6 CB V1.5 HAL SPI4 port for FPGA dual-board link.
 *
 * Verified conflict-free consecutive pins on Header P2 (P2-12 .. P2-16):
 *   PE2 (P2-16) : FPGA_SPI_SCK   (SPI4_SCK,  AF5, Mode 0 CPOL=0/CPHA=0)
 *   PE3 (P2-15) : FPGA_SPI_RDY   (GPIO Input Pull-Down, optional ready/IRQ)
 *   PE4 (P2-14) : FPGA_SPI_CSN   (GPIO Output PP, software CS, active LOW)
 *   PE5 (P2-13) : FPGA_SPI_MISO  (SPI4_MISO, AF5)
 *   PE6 (P2-12) : FPGA_SPI_MOSI  (SPI4_MOSI, AF5)
 *
 * Ground: Connect P2-1/P2-3 GND to AC4115L GND. Do NOT short 3.3V/5V rails!
 */
#ifndef FPGA_SPI_PORT_H
#define FPGA_SPI_PORT_H

#include "fpga_spi_link.h"

#define FPGA_SPI_INSTANCE       SPI4
#define FPGA_SPI_GPIO_PORT      GPIOE
#define FPGA_SPI_SCK_PIN        GPIO_PIN_2
#define FPGA_SPI_RDY_PIN        GPIO_PIN_3
#define FPGA_SPI_CSN_PIN        GPIO_PIN_4
#define FPGA_SPI_MISO_PIN       GPIO_PIN_5
#define FPGA_SPI_MOSI_PIN       GPIO_PIN_6

int fpga_spi_port_init(FpgaSpiLink *dev);

#endif
