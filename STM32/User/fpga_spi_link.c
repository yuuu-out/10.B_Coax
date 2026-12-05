/* STM32H743 <-> AC4115L FPGA SPI register-mapped link driver (pure C). */
#include "fpga_spi_link.h"
#include <string.h>

uint32_t fpga_spi_pack_ctrl(uint8_t pulse_en, uint8_t burst_mode,
                            uint8_t width_cnt, uint16_t pulse_count)
{
    uint32_t v = 0UL;

    if (pulse_en != 0U) {
        v |= FPGA_SPI_CTRL_PULSE_EN;
    }
    if (burst_mode != 0U) {
        v |= FPGA_SPI_CTRL_BURST_MODE;
    }
    v |= ((uint32_t)width_cnt << FPGA_SPI_CTRL_WIDTH_SHIFT);
    v |= ((uint32_t)pulse_count << FPGA_SPI_CTRL_COUNT_SHIFT);
    return v;
}

int fpga_spi_build_frame(uint8_t is_write, uint8_t reg_addr, uint32_t tx_data,
                         uint8_t out_frame[FPGA_SPI_FRAME_LEN])
{
    if (!out_frame || (reg_addr > FPGA_SPI_ADDR_MASK)) {
        return FPGA_SPI_ERR_PARAM;
    }

    out_frame[0] = (uint8_t)((is_write ? FPGA_SPI_CMD_WRITE_BIT : 0x00U) |
                             (reg_addr & FPGA_SPI_ADDR_MASK));
    out_frame[1] = 0x00U; /* Turnaround dummy byte */
    out_frame[2] = (uint8_t)((tx_data >> 24) & 0xFFU);
    out_frame[3] = (uint8_t)((tx_data >> 16) & 0xFFU);
    out_frame[4] = (uint8_t)((tx_data >> 8) & 0xFFU);
    out_frame[5] = (uint8_t)(tx_data & 0xFFU);
    return FPGA_SPI_OK;
}

uint32_t fpga_spi_parse_u32_be(const uint8_t rx_frame[FPGA_SPI_FRAME_LEN])
{
    if (!rx_frame) {
        return 0UL;
    }
    return ((uint32_t)rx_frame[2] << 24) |
           ((uint32_t)rx_frame[3] << 16) |
           ((uint32_t)rx_frame[4] << 8)  |
           ((uint32_t)rx_frame[5]);
}

int fpga_spi_init(FpgaSpiLink *dev, const FpgaSpiBus *bus)
{
    if (!dev || !bus || !bus->spi_frame) {
        return FPGA_SPI_ERR_PARAM;
    }

    memset(dev, 0, sizeof(*dev));
    dev->bus = *bus;
    dev->initialized = 1U;
    return FPGA_SPI_OK;
}

static int fpga_spi_xfer(FpgaSpiLink *dev, uint8_t is_write, uint8_t reg_addr,
                         uint32_t tx_data, uint32_t *out_rx)
{
    uint8_t tx[FPGA_SPI_FRAME_LEN];
    uint8_t rx[FPGA_SPI_FRAME_LEN];
    int rc;

    if (!dev || !dev->initialized || !dev->bus.spi_frame) {
        return FPGA_SPI_ERR_PARAM;
    }
    rc = fpga_spi_build_frame(is_write, reg_addr, tx_data, tx);
    if (rc != FPGA_SPI_OK) {
        return rc;
    }

    memset(rx, 0, sizeof(rx));
    memcpy(dev->last_tx, tx, sizeof(tx));
    if (dev->bus.spi_frame(dev->bus.ctx, tx, rx, FPGA_SPI_FRAME_LEN) != 0) {
        return FPGA_SPI_ERR_BUS;
    }
    memcpy(dev->last_rx, rx, sizeof(rx));

    if (out_rx) {
        *out_rx = fpga_spi_parse_u32_be(rx);
    }
    return FPGA_SPI_OK;
}

int fpga_spi_read_reg(FpgaSpiLink *dev, uint8_t reg_addr, uint32_t *out_val)
{
    if (!out_val) {
        return FPGA_SPI_ERR_PARAM;
    }
    return fpga_spi_xfer(dev, 0U, reg_addr, 0UL, out_val);
}

int fpga_spi_write_reg(FpgaSpiLink *dev, uint8_t reg_addr, uint32_t val)
{
    return fpga_spi_xfer(dev, 1U, reg_addr, val, NULL);
}

int fpga_spi_check_link(FpgaSpiLink *dev, uint32_t *out_who)
{
    uint32_t who = 0UL;
    int rc;

    rc = fpga_spi_read_reg(dev, FPGA_SPI_REG_WHO_AM_I, &who);
    if (out_who) {
        *out_who = who;
    }
    if (rc != FPGA_SPI_OK) {
        return rc;
    }
    return (who == FPGA_SPI_WHO_AM_I_VAL) ? FPGA_SPI_OK : FPGA_SPI_ERR_WHOAMI;
}

int fpga_spi_self_test(FpgaSpiLink *dev, uint32_t *out_who, uint32_t *out_echo)
{
    static const uint32_t patterns[2] = { 0xA55A1235UL, 0x5AA5432AUL };
    uint32_t echo = 0UL;
    int rc;
    unsigned i;

    if (out_echo) {
        *out_echo = 0UL;
    }

    rc = fpga_spi_check_link(dev, out_who);
    if (rc != FPGA_SPI_OK) {
        return rc;
    }

    for (i = 0U; i < 2U; ++i) {
        rc = fpga_spi_write_reg(dev, FPGA_SPI_REG_TEST, patterns[i]);
        if (rc != FPGA_SPI_OK) {
            return rc;
        }
        rc = fpga_spi_read_reg(dev, FPGA_SPI_REG_TEST, &echo);
        if (out_echo) {
            *out_echo = echo;
        }
        if (rc != FPGA_SPI_OK) {
            return rc;
        }
        if (echo != patterns[i]) {
            return FPGA_SPI_ERR_LOOPBACK;
        }
    }

    return FPGA_SPI_OK;
}

int fpga_spi_set_pulse(FpgaSpiLink *dev, uint8_t enable,
                       uint8_t width_cnt, uint16_t pulse_count)
{
    uint8_t burst = (enable != 0U && pulse_count > 0U) ? 1U : 0U;
    uint32_t ctrl = fpga_spi_pack_ctrl(enable, burst, width_cnt, pulse_count);

    return fpga_spi_write_reg(dev, FPGA_SPI_REG_CTRL, ctrl);
}

uint8_t fpga_spi_read_rdy(const FpgaSpiLink *dev)
{
    if (!dev || !dev->initialized || !dev->bus.read_rdy) {
        return 0U;
    }
    return dev->bus.read_rdy(dev->bus.ctx) ? 1U : 0U;
}
