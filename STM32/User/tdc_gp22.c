/* TDC-GP22 pure-C driver implementation (DB_GP22_en V0.9). */
#include "tdc_gp22.h"
#include <stddef.h>
#include <string.h>

static int send_opcode(TdcGp22 *dev, uint8_t opcode)
{
    uint8_t rx = 0;
    if (!dev || !dev->bus.spi_frame) {
        return TDC_GP22_ERR_PARAM;
    }
    if (dev->bus.spi_frame(dev->bus.ctx, &opcode, &rx, 1U) != 0) {
        return TDC_GP22_ERR_SPI;
    }
    return TDC_GP22_OK;
}

void tdc_gp22_config_default(TdcGp22Config *cfg)
{
    if (!cfg) {
        return;
    }
    memset(cfg, 0, sizeof(*cfg));
    cfg->ref_clk_hz = 4000000UL; /* 4 MHz onboard crystal, Tref = 250 ns */
    cfg->div_clkhs = 1U;         /* /2 -> calibrated range up to 1000 ns (~100 m) */
    cfg->double_res = 1U;        /* 45 ps LSB on STOP1 (35 ps RMS @ 200 ns) */
    cfg->dual_stop_diff = 0U;    /* 1st STOP1 - START */
}

int tdc_gp22_build_regs(const TdcGp22Config *cfg, uint32_t regs[7])
{
    uint64_t two_tref_ns;
    uint32_t reg0, reg1, reg2, reg3, reg4, reg5, reg6;
    uint32_t div_factor;

    if (!cfg || !regs) {
        return TDC_GP22_ERR_PARAM;
    }
    /* Datasheet 2.3 & 5.1.1: ClkHS must be 2..8 MHz; DIV_CLKHS is 0, 1 or 2. */
    if (cfg->ref_clk_hz < 2000000UL || cfg->ref_clk_hz > 8000000UL) {
        return TDC_GP22_ERR_PARAM;
    }
    if (cfg->div_clkhs > 2U) {
        return TDC_GP22_ERR_PARAM;
    }
    /* DOUBLE_RES=1 in Mode 1 limits inputs to STOP1 only (p.3-13, 4-3). */
    if (cfg->double_res && cfg->dual_stop_diff) {
        return TDC_GP22_ERR_PARAM;
    }
    /* Datasheet 4.1.2.b (p.4-3): 2 * Tref(intern) must be < 2.4 us (2400 ns). */
    div_factor = 1UL << cfg->div_clkhs;
    two_tref_ns = (2000000000ULL * (uint64_t)div_factor) / (uint64_t)cfg->ref_clk_hz;
    if (two_tref_ns >= 2400ULL) {
        return TDC_GP22_ERR_PARAM;
    }

    /* Reg 0 (0x80): Mode 1 (MESSB2=0), CALIBRATE=1, NO_CAL_AUTO=0,
     * START_CLKHS=1 (4 MHz continuously on), ANZ_FIRE=0, DIV_FIRE=2 (valid default). */
    reg0 = (2UL << 24)                              /* DIV_FIRE = 2 (0 not permitted) */
         | ((uint32_t)cfg->div_clkhs << 20)         /* DIV_CLKHS */
         | (1UL << 18)                              /* START_CLKHS[1:0] = 1 (continuous) */
         | (1UL << 17)                              /* ANZ_PORT = 1 (default) */
         | (1UL << 14)                              /* SEL_ECLK_TMP = 1 (default) */
         | (1UL << 13);                             /* CALIBRATE = 1, NO_CAL_AUTO = 0, MESSB2 = 0 */
    if (cfg->neg_stop2) {
        reg0 |= (1UL << 10);
    }
    if (cfg->neg_stop1) {
        reg0 |= (1UL << 9);
    }
    if (cfg->neg_start) {
        reg0 |= (1UL << 8);
    }

    /* Reg 1 (0x81): ALU computes HIT1 - HIT2 in Mode 1; bit 22 k.d.=1 (p.3-6).
     * Single-stop: HIT2=0 (Start), HIT1=1 (1st Stop Ch1), HITIN1=1, HITIN2=0.
     * Dual-stop:   HIT2=1 (1st Stop Ch1), HIT1=9 (1st Stop Ch2), HITIN1=1, HITIN2=1. */
    if (cfg->dual_stop_diff) {
        reg1 = (1UL << 28) | (9UL << 24) | (1UL << 22) | (1UL << 19) | (1UL << 16);
    } else {
        reg1 = (0UL << 28) | (1UL << 24) | (1UL << 22) | (0UL << 19) | (1UL << 16);
    }

    /* Reg 2 (0x82): EN_INT bit31 (Timeout) + bit29 (ALU ready); DELVAL1=0 mandatory. */
    reg2 = (1UL << 31) | (1UL << 29);

    /* Reg 3 (0x83): EN_ERR_VAL=1 (timeout writes 0xFFFFFFFF), SEL_TIMO_MB2=3, DELVAL2=0. */
    reg3 = (1UL << 29) | (3UL << 27);

    /* Reg 4 (0x84): bit 29 k.d.=1 (p.3-10), DELVAL3=0 mandatory when EN_ANALOG=0. */
    reg4 = (1UL << 29);

    /* Reg 5 (0x85): CONF_FIRE=0 (fire buffers disabled), REPEAT_FIRE=0, PHFIRE=0. */
    reg5 = 0x00000000UL;

    /* Reg 6 (0x86): EN_ANALOG=0 (digital STOP1/STOP2), DOUBLE_RES per cfg. */
    reg6 = cfg->double_res ? (1UL << 12) : 0UL;

    regs[0] = reg0;
    regs[1] = reg1;
    regs[2] = reg2;
    regs[3] = reg3;
    regs[4] = reg4;
    regs[5] = reg5;
    regs[6] = reg6;
    return TDC_GP22_OK;
}

int tdc_gp22_q16_to_ps(uint32_t raw_res0, uint32_t ref_clk_hz,
                       uint8_t div_clkhs, int64_t *tof_ps)
{
    int32_t signed_q16;
    int64_t scale_ps;
    int64_t num;

    if (!tof_ps || ref_clk_hz < 2000000UL || ref_clk_hz > 8000000UL || div_clkhs > 2U) {
        return TDC_GP22_ERR_PARAM;
    }
    if (raw_res0 == TDC_GP22_ALU_OVERFLOW_RAW) {
        return TDC_GP22_ERR_OVERFLOW;
    }

    signed_q16 = (int32_t)raw_res0;
    /* Internal reference period in ps: (1e12 * 2^div_clkhs) / ref_clk_hz */
    scale_ps = (int64_t)((1000000000000ULL * (1ULL << div_clkhs)) / (uint64_t)ref_clk_hz);
    num = (int64_t)signed_q16 * scale_ps;
    if (num >= 0) {
        *tof_ps = (num + 32768LL) / 65536LL;
    } else {
        *tof_ps = (num - 32768LL) / 65536LL;
    }
    return TDC_GP22_OK;
}

int tdc_gp22_write_reg(TdcGp22 *dev, uint8_t reg_idx, uint32_t value)
{
    uint8_t tx[5];
    uint8_t rx[5];

    if (!dev || !dev->bus.spi_frame || reg_idx > 6U) {
        return TDC_GP22_ERR_PARAM;
    }
    tx[0] = (uint8_t)(TDC_GP22_OP_WRITE_REG0 | reg_idx);
    tx[1] = (uint8_t)((value >> 24) & 0xFFU);
    tx[2] = (uint8_t)((value >> 16) & 0xFFU);
    tx[3] = (uint8_t)((value >> 8) & 0xFFU);
    tx[4] = (uint8_t)(value & 0xFFU);
    memset(rx, 0, sizeof(rx));
    if (dev->bus.spi_frame(dev->bus.ctx, tx, rx, 5U) != 0) {
        return TDC_GP22_ERR_SPI;
    }
    return TDC_GP22_OK;
}

int tdc_gp22_read_reg1_hi(TdcGp22 *dev, uint8_t *out_hi)
{
    uint8_t tx[2];
    uint8_t rx[2];

    if (!dev || !dev->bus.spi_frame || !out_hi) {
        return TDC_GP22_ERR_PARAM;
    }
    tx[0] = TDC_GP22_OP_READ_REG1_HI;
    tx[1] = 0x00U;
    rx[0] = 0x00U;
    rx[1] = 0x00U;
    if (dev->bus.spi_frame(dev->bus.ctx, tx, rx, 2U) != 0) {
        return TDC_GP22_ERR_SPI;
    }
    *out_hi = rx[1];
    return TDC_GP22_OK;
}

int tdc_gp22_read_stat(TdcGp22 *dev, uint16_t *out_stat)
{
    uint8_t tx[3];
    uint8_t rx[3];

    if (!dev || !dev->bus.spi_frame || !out_stat) {
        return TDC_GP22_ERR_PARAM;
    }
    tx[0] = TDC_GP22_OP_READ_STAT;
    tx[1] = 0x00U;
    tx[2] = 0x00U;
    memset(rx, 0, sizeof(rx));
    if (dev->bus.spi_frame(dev->bus.ctx, tx, rx, 3U) != 0) {
        return TDC_GP22_ERR_SPI;
    }
    *out_stat = (uint16_t)(((uint16_t)rx[1] << 8) | rx[2]);
    return TDC_GP22_OK;
}

int tdc_gp22_read_res0(TdcGp22 *dev, uint32_t *out_res0)
{
    uint8_t tx[5];
    uint8_t rx[5];

    if (!dev || !dev->bus.spi_frame || !out_res0) {
        return TDC_GP22_ERR_PARAM;
    }
    memset(tx, 0, sizeof(tx));
    memset(rx, 0, sizeof(rx));
    tx[0] = TDC_GP22_OP_READ_RES0;
    if (dev->bus.spi_frame(dev->bus.ctx, tx, rx, 5U) != 0) {
        return TDC_GP22_ERR_SPI;
    }
    *out_res0 = ((uint32_t)rx[1] << 24)
              | ((uint32_t)rx[2] << 16)
              | ((uint32_t)rx[3] << 8)
              | (uint32_t)rx[4];
    return TDC_GP22_OK;
}

int tdc_gp22_self_test(TdcGp22 *dev)
{
    static const uint8_t patterns[2] = { 0x55U, 0xAAU };
    unsigned i;
    uint8_t readback = 0;
    int rc;

    if (!dev || !dev->bus.spi_frame) {
        return TDC_GP22_ERR_PARAM;
    }
    /* Official SPI communication check (DB_GP22_en V0.9 p.3-1, 3-14):
     * Write Reg 1 (0x81) and read back highest 8 bits via address 5 (0xB5).
     * Test both 0x55 and 0xAA to catch stuck-low / stuck-high MISO faults. */
    for (i = 0; i < 2U; ++i) {
        uint32_t word = ((uint32_t)patterns[i] << 24) | 0x00400000UL;
        rc = tdc_gp22_write_reg(dev, 1U, word);
        if (rc != TDC_GP22_OK) {
            return rc;
        }
        rc = tdc_gp22_read_reg1_hi(dev, &readback);
        if (rc != TDC_GP22_OK) {
            return rc;
        }
        if (readback != patterns[i]) {
            return TDC_GP22_ERR_SELF_TEST;
        }
    }
    if (dev->initialized) {
        rc = tdc_gp22_write_reg(dev, 1U, dev->regs[1]);
        if (rc != TDC_GP22_OK) {
            return rc;
        }
    }
    return TDC_GP22_OK;
}

int tdc_gp22_arm(TdcGp22 *dev)
{
    return send_opcode(dev, TDC_GP22_OP_INIT);
}

int tdc_gp22_init(TdcGp22 *dev, const TdcGp22Bus *bus, const TdcGp22Config *cfg)
{
    TdcGp22Config local_cfg;
    uint8_t i;
    int rc;

    if (!dev || !bus || !bus->spi_frame || !bus->read_intn ||
        !bus->get_tick_ms || !bus->delay_us) {
        return TDC_GP22_ERR_PARAM;
    }
    if (cfg) {
        local_cfg = *cfg;
    } else {
        tdc_gp22_config_default(&local_cfg);
    }

    memset(dev, 0, sizeof(*dev));
    dev->bus = *bus;
    dev->cfg = local_cfg;
    rc = tdc_gp22_build_regs(&dev->cfg, dev->regs);
    if (rc != TDC_GP22_OK) {
        return rc;
    }

    /* Hardware reset pulse (>= 50 ns min per Fig. 2-5) if RSTN wired,
     * followed by software Power-On Reset (0x50) and >= 500 us settle. */
    if (dev->bus.set_rstn) {
        dev->bus.set_rstn(dev->bus.ctx, 0U);
        dev->bus.delay_us(dev->bus.ctx, 5U);
        dev->bus.set_rstn(dev->bus.ctx, 1U);
        dev->bus.delay_us(dev->bus.ctx, 600U);
    }
    rc = send_opcode(dev, TDC_GP22_OP_POWER_ON_RESET);
    if (rc != TDC_GP22_OK) {
        return rc;
    }
    dev->bus.delay_us(dev->bus.ctx, 600U);

    /* Enable START pin (HIGH active per Table 2.4 pin 32) if controlled by MCU. */
    if (dev->bus.set_en_start) {
        dev->bus.set_en_start(dev->bus.ctx, 1U);
    }

    /* Verify SPI link via 0x81 / 0xB5 before applying final configuration. */
    rc = tdc_gp22_self_test(dev);
    if (rc != TDC_GP22_OK) {
        return rc;
    }

    for (i = 0; i < 7U; ++i) {
        rc = tdc_gp22_write_reg(dev, i, dev->regs[i]);
        if (rc != TDC_GP22_OK) {
            return rc;
        }
    }

    /* Allow 4 MHz quartz crystal to settle once (up to 3..5 ms per Sec. 2.3/5.1.1). */
    dev->bus.delay_us(dev->bus.ctx, 5000U);

    rc = tdc_gp22_arm(dev);
    if (rc != TDC_GP22_OK) {
        return rc;
    }

    dev->initialized = 1U;
    return TDC_GP22_OK;
}

int tdc_gp22_wait_and_read(TdcGp22 *dev, uint32_t timeout_ms, TdcGp22Result *out)
{
    uint32_t start_ms;
    uint16_t stat = 0;
    uint32_t raw = 0;
    int64_t ps = 0;
    int rc;

    if (!dev || !dev->initialized || !out) {
        return TDC_GP22_ERR_PARAM;
    }
    memset(out, 0, sizeof(*out));

    start_ms = dev->bus.get_tick_ms(dev->bus.ctx);
    while (dev->bus.read_intn(dev->bus.ctx) != 0U) {
        uint32_t now_ms = dev->bus.get_tick_ms(dev->bus.ctx);
        if ((uint32_t)(now_ms - start_ms) >= timeout_ms) {
            /* Per Datasheet Bug 7.1.3, send Init after timeout to reset cleanly. */
            (void)tdc_gp22_arm(dev);
            return TDC_GP22_ERR_TIMEOUT;
        }
    }

    rc = tdc_gp22_read_stat(dev, &stat);
    if (rc != TDC_GP22_OK) {
        return rc;
    }
    out->status = stat;
    out->hits_ch1 = (uint8_t)((stat >> TDC_GP22_STAT_HITS_CH1_SH) & TDC_GP22_STAT_HITS_MASK);
    out->hits_ch2 = (uint8_t)((stat >> TDC_GP22_STAT_HITS_CH2_SH) & TDC_GP22_STAT_HITS_MASK);

    if ((stat & TDC_GP22_STAT_TIMEOUT_TDC) != 0U) {
        (void)tdc_gp22_arm(dev);
        return TDC_GP22_ERR_TDC_TIMEOUT;
    }
    if (out->hits_ch1 == 0U || (dev->cfg.dual_stop_diff && out->hits_ch2 == 0U)) {
        (void)tdc_gp22_arm(dev);
        return TDC_GP22_ERR_NO_HIT;
    }

    rc = tdc_gp22_read_res0(dev, &raw);
    if (rc != TDC_GP22_OK) {
        return rc;
    }
    out->raw_res0 = raw;

    rc = tdc_gp22_q16_to_ps(raw, dev->cfg.ref_clk_hz, dev->cfg.div_clkhs, &ps);
    if (rc != TDC_GP22_OK) {
        (void)tdc_gp22_arm(dev);
        return rc;
    }
    out->tof_ps = ps;
    return TDC_GP22_OK;
}
