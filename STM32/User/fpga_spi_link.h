/* STM32H743 (Master) <-> AC4115L FPGA (Slave) SPI link protocol driver.
 * Pure C (HAL-independent) for host unit testing and STM32 reuse.
 *
 * Physical contract:
 *   - SPI Mode 0 (CPOL=0, CPHA=0), 8-bit, MSB first
 *   - Fixed 6-byte transaction per CS_N low frame:
 *       Byte 0: CMD   (bit7: 1=Write, 0=Read; bit6:0: 7-bit register address)
 *       Byte 1: DUMMY (0x00 turnaround byte so FPGA can preload 32-bit read data)
 *       Byte 2..5: 32-bit big-endian payload (TX data on write, RX data on read)
 */
#ifndef FPGA_SPI_LINK_H
#define FPGA_SPI_LINK_H

#include <stdint.h>

#define FPGA_SPI_FRAME_LEN          6U
#define FPGA_SPI_CMD_WRITE_BIT      0x80U
#define FPGA_SPI_ADDR_MASK          0x7FU

/* Expected constant in REG_WHO_AM_I (ASCII "FPGA") */
#define FPGA_SPI_WHO_AM_I_VAL       0x46504741UL

/* Standard register addresses */
#define FPGA_SPI_REG_WHO_AM_I       0x00U /* RO: 0x46504741 */
#define FPGA_SPI_REG_TEST           0x01U /* RW: loopback scratch (low 4b -> LEDs) */
#define FPGA_SPI_REG_STATUS         0x02U /* RO: lock/active/rx_cnt */
#define FPGA_SPI_REG_CTRL           0x03U /* RW: pulse enable, mode, width, count */
#define FPGA_SPI_REG_DATA0          0x04U /* RO: reserved measurement data 0 */
#define FPGA_SPI_REG_DATA1          0x05U /* RO: reserved measurement data 1 */
#define FPGA_SPI_REG_DATA2          0x06U /* RO: reserved measurement data 2 */
#define FPGA_SPI_REG_DATA3          0x07U /* RO: reserved measurement data 3 */

/* REG_CTRL (0x03) bitfields */
#define FPGA_SPI_CTRL_PULSE_EN      (1UL << 0)
#define FPGA_SPI_CTRL_BURST_MODE    (1UL << 1)
#define FPGA_SPI_CTRL_WIDTH_SHIFT   8U
#define FPGA_SPI_CTRL_COUNT_SHIFT   16U

/* REG_STATUS (0x02) bitfields */
#define FPGA_SPI_STAT_PLL_LOCK      (1UL << 0)
#define FPGA_SPI_STAT_PULSE_ACTIVE  (1UL << 1)
#define FPGA_SPI_STAT_DATA_READY    (1UL << 2)

typedef enum {
    FPGA_SPI_OK = 0,
    FPGA_SPI_ERR_PARAM = -1,
    FPGA_SPI_ERR_BUS = -2,
    FPGA_SPI_ERR_WHOAMI = -3,
    FPGA_SPI_ERR_LOOPBACK = -4
} FpgaSpiStatus;

typedef struct {
    void *ctx;
    /* Assert CS_N LOW, full-duplex transfer len bytes (Mode 0, MSB), deassert CS_N HIGH.
     * Return 0 on success, non-zero on error.
     */
    int (*spi_frame)(void *ctx, const uint8_t *tx, uint8_t *rx, uint16_t len);
    /* Optional ready/IRQ input from FPGA (returns 1 if asserted, 0 otherwise). */
    uint8_t (*read_rdy)(void *ctx);
} FpgaSpiBus;

typedef struct {
    FpgaSpiBus bus;
    uint8_t initialized;
    uint8_t last_tx[FPGA_SPI_FRAME_LEN];
    uint8_t last_rx[FPGA_SPI_FRAME_LEN];
} FpgaSpiLink;

uint32_t fpga_spi_pack_ctrl(uint8_t pulse_en, uint8_t burst_mode,
                            uint8_t width_cnt, uint16_t pulse_count);
int fpga_spi_build_frame(uint8_t is_write, uint8_t reg_addr, uint32_t tx_data,
                         uint8_t out_frame[FPGA_SPI_FRAME_LEN]);
uint32_t fpga_spi_parse_u32_be(const uint8_t rx_frame[FPGA_SPI_FRAME_LEN]);

int fpga_spi_init(FpgaSpiLink *dev, const FpgaSpiBus *bus);
int fpga_spi_read_reg(FpgaSpiLink *dev, uint8_t reg_addr, uint32_t *out_val);
int fpga_spi_write_reg(FpgaSpiLink *dev, uint8_t reg_addr, uint32_t val);
int fpga_spi_check_link(FpgaSpiLink *dev, uint32_t *out_who);
int fpga_spi_self_test(FpgaSpiLink *dev, uint32_t *out_who, uint32_t *out_echo);
int fpga_spi_set_pulse(FpgaSpiLink *dev, uint8_t enable,
                       uint8_t width_cnt, uint16_t pulse_count);
uint8_t fpga_spi_read_rdy(const FpgaSpiLink *dev);

#endif
