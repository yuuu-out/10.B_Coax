#include "../User/tdc_gp22.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int checks;
#define CHECK(cond) do { \
    ++checks; \
    if (!(cond)) { \
        fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #cond); \
        exit(1); \
    } \
} while (0)

/* Virtual TDC-GP22 chip for host-side verification */
typedef struct {
    uint32_t regs[7];
    uint16_t stat;
    uint32_t res0;
    uint8_t intn_level;        /* 0 = active LOW, 1 = idle HIGH */
    uint8_t en_start;
    uint8_t rstn;
    int rstn_low_seen;
    int por_count;
    int init_count;
    int spi_fail;
    int force_miso_mode;       /* 0=normal, 1=stuck 0x00, 2=stuck 0xFF, 3=corrupt */
    uint32_t tick_ms;
    uint32_t tick_step_per_poll;
    uint32_t polls_until_intn;
    uint32_t total_delay_us;
} MockGp22;

static int mock_spi_frame(void *ctx, const uint8_t *tx, uint8_t *rx, uint16_t len)
{
    MockGp22 *m = (MockGp22 *)ctx;
    uint8_t op;

    if (m->spi_fail) {
        return -1;
    }
    memset(rx, 0, len);
    if (len == 0U) {
        return 0;
    }
    op = tx[0];
    if (op == TDC_GP22_OP_POWER_ON_RESET && len == 1U) {
        ++m->por_count;
        memset(m->regs, 0, sizeof(m->regs));
        m->intn_level = 1U;
    } else if (op == TDC_GP22_OP_INIT && len == 1U) {
        ++m->init_count;
        m->intn_level = 1U;
    } else if ((op & 0xF8U) == TDC_GP22_OP_WRITE_REG0 && len == 5U) {
        uint8_t idx = (uint8_t)(op & 0x07U);
        if (idx <= 6U) {
            m->regs[idx] = ((uint32_t)tx[1] << 24) | ((uint32_t)tx[2] << 16)
                         | ((uint32_t)tx[3] << 8)  | (uint32_t)tx[4];
        }
    } else if (op == TDC_GP22_OP_READ_REG1_HI && len == 2U) {
        if (m->force_miso_mode == 1) {
            rx[1] = 0x00U;
        } else if (m->force_miso_mode == 2) {
            rx[1] = 0xFFU;
        } else if (m->force_miso_mode == 3) {
            rx[1] = (uint8_t)(((m->regs[1] >> 24) & 0xFFU) ^ 0x01U);
        } else {
            rx[1] = (uint8_t)((m->regs[1] >> 24) & 0xFFU);
        }
    } else if (op == TDC_GP22_OP_READ_STAT && len == 3U) {
        rx[1] = (uint8_t)((m->stat >> 8) & 0xFFU);
        rx[2] = (uint8_t)(m->stat & 0xFFU);
        m->intn_level = 1U; /* First SCK edge resets INTN per p.3-19 */
    } else if (op == TDC_GP22_OP_READ_RES0 && len == 5U) {
        rx[1] = (uint8_t)((m->res0 >> 24) & 0xFFU);
        rx[2] = (uint8_t)((m->res0 >> 16) & 0xFFU);
        rx[3] = (uint8_t)((m->res0 >> 8) & 0xFFU);
        rx[4] = (uint8_t)(m->res0 & 0xFFU);
    }
    return 0;
}

static void mock_set_rstn(void *ctx, uint8_t high)
{
    MockGp22 *m = (MockGp22 *)ctx;
    m->rstn = high;
    if (!high) {
        m->rstn_low_seen = 1;
    }
}

static void mock_set_en_start(void *ctx, uint8_t high)
{
    MockGp22 *m = (MockGp22 *)ctx;
    m->en_start = high;
}

static uint8_t mock_read_intn(void *ctx)
{
    MockGp22 *m = (MockGp22 *)ctx;
    if (m->polls_until_intn > 0U) {
        --m->polls_until_intn;
        if (m->polls_until_intn == 0U) {
            m->intn_level = 0U;
        }
    }
    if (m->intn_level != 0U && m->tick_step_per_poll > 0U) {
        m->tick_ms += m->tick_step_per_poll;
    }
    return m->intn_level;
}

static uint32_t mock_get_tick_ms(void *ctx)
{
    return ((MockGp22 *)ctx)->tick_ms;
}

static void mock_delay_us(void *ctx, uint32_t us)
{
    ((MockGp22 *)ctx)->total_delay_us += us;
}

static TdcGp22Bus make_bus(MockGp22 *m)
{
    TdcGp22Bus b;
    b.ctx = m;
    b.spi_frame = mock_spi_frame;
    b.set_rstn = mock_set_rstn;
    b.set_en_start = mock_set_en_start;
    b.read_intn = mock_read_intn;
    b.get_tick_ms = mock_get_tick_ms;
    b.delay_us = mock_delay_us;
    return b;
}

static void test_reg_builder(void)
{
    TdcGp22Config cfg;
    uint32_t regs[7];

    /* 1. Default Mode 1 DOUBLE_RES=1 @ 4 MHz, DIV_CLKHS=1 (range up to 1000 ns) */
    tdc_gp22_config_default(&cfg);
    CHECK(cfg.ref_clk_hz == 4000000UL);
    CHECK(cfg.div_clkhs == 1U);
    CHECK(cfg.double_res == 1U);
    CHECK(cfg.dual_stop_diff == 0U);
    CHECK(tdc_gp22_build_regs(&cfg, regs) == TDC_GP22_OK);
    CHECK(regs[0] == 0x02166000UL); /* Mode1, CAL=1, AutoCal, 4MHz ON, DIV_CLKHS=1, ANZ_FIRE=0 */
    CHECK(regs[1] == 0x01410000UL); /* HIT2=0(Start), HIT1=1(Stop1), k.d. bit22=1, HITIN1=1 */
    CHECK(regs[2] == 0xA0000000UL); /* Timeout + ALU IRQ enabled, DELVAL1=0 */
    CHECK(regs[3] == 0x38000000UL); /* EN_ERR_VAL=1, SEL_TIMO_MB2=3, DELVAL2=0 */
    CHECK(regs[4] == 0x20000000UL); /* k.d. bit29=1, DELVAL3=0 */
    CHECK(regs[5] == 0x00000000UL); /* FIRE outputs disabled */
    CHECK(regs[6] == 0x00001000UL); /* EN_ANALOG=0, DOUBLE_RES=1 */

    /* 2. Dual-stop zero-dead-zone mode (STOP2 - STOP1, DOUBLE_RES=0, DIV_CLKHS=2) */
    cfg.double_res = 0U;
    cfg.dual_stop_diff = 1U;
    cfg.div_clkhs = 2U; /* 2*250ns*4 = 2000 ns < 2400 ns -> valid */
    CHECK(tdc_gp22_build_regs(&cfg, regs) == TDC_GP22_OK);
    CHECK(regs[0] == 0x02266000UL);
    CHECK(regs[1] == 0x19490000UL); /* HIT2=1(Stop1), HIT1=9(Stop2), HITIN1=1, HITIN2=1 */
    CHECK(regs[6] == 0x00000000UL); /* EN_ANALOG=0, DOUBLE_RES=0 */

    /* 3. Falling edge selection bits */
    cfg.neg_start = 1U;
    cfg.neg_stop1 = 1U;
    cfg.neg_stop2 = 1U;
    CHECK(tdc_gp22_build_regs(&cfg, regs) == TDC_GP22_OK);
    CHECK((regs[0] & 0x00000700UL) == 0x00000700UL);

    /* 4. Invalid parameter rejections */
    tdc_gp22_config_default(&cfg);
    cfg.dual_stop_diff = 1U; /* Conflicts with double_res=1 */
    CHECK(tdc_gp22_build_regs(&cfg, regs) == TDC_GP22_ERR_PARAM);

    tdc_gp22_config_default(&cfg);
    cfg.ref_clk_hz = 2000000UL;
    cfg.div_clkhs = 2U; /* 2 * 500ns * 4 = 4000 ns >= 2400 ns -> calibration timeout! */
    CHECK(tdc_gp22_build_regs(&cfg, regs) == TDC_GP22_ERR_PARAM);

    tdc_gp22_config_default(&cfg);
    cfg.ref_clk_hz = 1000000UL; /* Below 2 MHz min */
    CHECK(tdc_gp22_build_regs(&cfg, regs) == TDC_GP22_ERR_PARAM);

    tdc_gp22_config_default(&cfg);
    cfg.div_clkhs = 3U; /* > 2 invalid */
    CHECK(tdc_gp22_build_regs(&cfg, regs) == TDC_GP22_ERR_PARAM);
}

static void test_q16_conversion(void)
{
    int64_t ps = 0;

    /* Exact 1.0 internal cycle (0x00010000) @ 4 MHz */
    CHECK(tdc_gp22_q16_to_ps(0x00010000UL, 4000000UL, 0U, &ps) == TDC_GP22_OK);
    CHECK(ps == 250000LL);
    CHECK(tdc_gp22_q16_to_ps(0x00010000UL, 4000000UL, 1U, &ps) == TDC_GP22_OK);
    CHECK(ps == 500000LL);
    CHECK(tdc_gp22_q16_to_ps(0x00010000UL, 4000000UL, 2U, &ps) == TDC_GP22_OK);
    CHECK(ps == 1000000LL);

    /* 20 m coax (~200 ns) with DIV_CLKHS=1: 0.4 * 65536 = 26214 (0x00006666) */
    CHECK(tdc_gp22_q16_to_ps(0x00006666UL, 4000000UL, 1U, &ps) == TDC_GP22_OK);
    CHECK(ps >= 199990LL && ps <= 200010LL);

    /* 50 cm coax (~5 ns) with DIV_CLKHS=1: 0.01 * 65536 = 655 (0x0000028F) */
    CHECK(tdc_gp22_q16_to_ps(0x0000028FUL, 4000000UL, 1U, &ps) == TDC_GP22_OK);
    CHECK(ps >= 4990LL && ps <= 5010LL);

    /* Negative two's complement (-1.0 = 0xFFFF0000) in Mode 1 */
    CHECK(tdc_gp22_q16_to_ps(0xFFFF0000UL, 4000000UL, 1U, &ps) == TDC_GP22_OK);
    CHECK(ps == -500000LL);

    /* ALU overflow sentinel 0xFFFFFFFF MUST NOT decode as -8 ps! */
    CHECK(tdc_gp22_q16_to_ps(0xFFFFFFFFUL, 4000000UL, 1U, &ps) == TDC_GP22_ERR_OVERFLOW);

    /* Invalid args */
    CHECK(tdc_gp22_q16_to_ps(0x00010000UL, 4000000UL, 1U, NULL) == TDC_GP22_ERR_PARAM);
    CHECK(tdc_gp22_q16_to_ps(0x00010000UL, 9000000UL, 1U, &ps) == TDC_GP22_ERR_PARAM);
}

static void test_init_and_self_test(void)
{
    MockGp22 m;
    TdcGp22Bus bus;
    TdcGp22 dev;
    uint8_t hi = 0;

    memset(&m, 0, sizeof(m));
    m.intn_level = 1U;
    bus = make_bus(&m);

    /* Successful init */
    CHECK(tdc_gp22_init(&dev, &bus, NULL) == TDC_GP22_OK);
    CHECK(dev.initialized == 1U);
    CHECK(m.rstn_low_seen == 1);
    CHECK(m.rstn == 1U);
    CHECK(m.en_start == 1U);
    CHECK(m.por_count == 1);
    CHECK(m.init_count == 1);
    CHECK(m.total_delay_us >= 5600UL);
    CHECK(m.regs[0] == 0x02166000UL);
    CHECK(m.regs[1] == 0x01410000UL);
    CHECK(m.regs[6] == 0x00001000UL);

    /* Standalone self-test restores Reg 1 after 0x55/0xAA probe */
    CHECK(tdc_gp22_self_test(&dev) == TDC_GP22_OK);
    CHECK(m.regs[1] == 0x01410000UL);
    CHECK(tdc_gp22_read_reg1_hi(&dev, &hi) == TDC_GP22_OK);
    CHECK(hi == 0x01U);

    /* Stuck-at-0 MISO fails self-test */
    m.force_miso_mode = 1;
    CHECK(tdc_gp22_init(&dev, &bus, NULL) == TDC_GP22_ERR_SELF_TEST);
    CHECK(dev.initialized == 0U);

    /* Stuck-at-1 MISO fails self-test */
    m.force_miso_mode = 2;
    CHECK(tdc_gp22_init(&dev, &bus, NULL) == TDC_GP22_ERR_SELF_TEST);

    /* Bit-flip corruption fails self-test */
    m.force_miso_mode = 3;
    CHECK(tdc_gp22_init(&dev, &bus, NULL) == TDC_GP22_ERR_SELF_TEST);

    /* SPI transport error propagates */
    m.force_miso_mode = 0;
    m.spi_fail = 1;
    CHECK(tdc_gp22_init(&dev, &bus, NULL) == TDC_GP22_ERR_SPI);
}

static void test_measure_and_timeouts(void)
{
    MockGp22 m;
    TdcGp22Bus bus;
    TdcGp22 dev;
    TdcGp22Result res;
    TdcGp22Config cfg;

    memset(&m, 0, sizeof(m));
    m.intn_level = 1U;
    bus = make_bus(&m);
    CHECK(tdc_gp22_init(&dev, &bus, NULL) == TDC_GP22_OK);

    /* 1. Normal measurement: 150 ns (~15 m coax) -> 0.3 * 65536 = 19661 (0x00004CCD) */
    m.polls_until_intn = 3U;
    m.tick_step_per_poll = 1U;
    m.stat = (uint16_t)((1U << TDC_GP22_STAT_HITS_CH1_SH) | 1U);
    m.res0 = 0x00004CCDUL;
    CHECK(tdc_gp22_arm(&dev) == TDC_GP22_OK);
    CHECK(tdc_gp22_wait_and_read(&dev, 50U, &res) == TDC_GP22_OK);
    CHECK(res.hits_ch1 == 1U);
    CHECK(res.hits_ch2 == 0U);
    CHECK(res.raw_res0 == 0x00004CCDUL);
    CHECK(res.tof_ps >= 149995LL && res.tof_ps <= 150005LL);

    /* 2. Host polling timeout across 32-bit tick wraparound + Bug 7.1.3 auto-Init */
    m.tick_ms = 0xFFFFFFF0UL;
    m.polls_until_intn = 0U; /* INTN stays HIGH forever */
    m.intn_level = 1U;
    m.tick_step_per_poll = 5U;
    {
        int prev_init = m.init_count;
        CHECK(tdc_gp22_wait_and_read(&dev, 50U, &res) == TDC_GP22_ERR_TIMEOUT);
        CHECK(m.init_count == prev_init + 1);
        CHECK((uint32_t)(m.tick_ms - 0xFFFFFFF0UL) >= 50U);
    }

    /* 3. TDC hardware timeout bit in STAT (bit 9) + auto-Init */
    m.polls_until_intn = 1U;
    m.stat = (uint16_t)TDC_GP22_STAT_TIMEOUT_TDC;
    m.res0 = 0xFFFFFFFFUL;
    {
        int prev_init = m.init_count;
        CHECK(tdc_gp22_wait_and_read(&dev, 50U, &res) == TDC_GP22_ERR_TDC_TIMEOUT);
        CHECK(m.init_count == prev_init + 1);
    }

    /* 4. Zero hits on Ch1 -> TDC_GP22_ERR_NO_HIT + auto-Init */
    m.polls_until_intn = 1U;
    m.stat = 0x0001U; /* hits_ch1 = 0 */
    m.res0 = 0x00001000UL;
    {
        int prev_init = m.init_count;
        CHECK(tdc_gp22_wait_and_read(&dev, 50U, &res) == TDC_GP22_ERR_NO_HIT);
        CHECK(m.init_count == prev_init + 1);
    }

    /* 5. ALU overflow 0xFFFFFFFF without timeout flag -> TDC_GP22_ERR_OVERFLOW + auto-Init */
    m.polls_until_intn = 1U;
    m.stat = (uint16_t)((1U << TDC_GP22_STAT_HITS_CH1_SH) | 1U);
    m.res0 = 0xFFFFFFFFUL;
    {
        int prev_init = m.init_count;
        CHECK(tdc_gp22_wait_and_read(&dev, 50U, &res) == TDC_GP22_ERR_OVERFLOW);
        CHECK(m.init_count == prev_init + 1);
    }

    /* 6. Dual-stop mode checks both Ch1 and Ch2 hits */
    tdc_gp22_config_default(&cfg);
    cfg.double_res = 0U;
    cfg.dual_stop_diff = 1U;
    CHECK(tdc_gp22_init(&dev, &bus, &cfg) == TDC_GP22_OK);
    m.polls_until_intn = 1U;
    m.stat = (uint16_t)((1U << TDC_GP22_STAT_HITS_CH1_SH) | 1U); /* Ch2 hit missing */
    m.res0 = 0x00000100UL;
    CHECK(tdc_gp22_wait_and_read(&dev, 50U, &res) == TDC_GP22_ERR_NO_HIT);

    m.polls_until_intn = 1U;
    m.stat = (uint16_t)((1U << TDC_GP22_STAT_HITS_CH1_SH)
                      | (1U << TDC_GP22_STAT_HITS_CH2_SH) | 1U);
    m.res0 = 0x0000028FUL; /* ~5 ns */
    CHECK(tdc_gp22_wait_and_read(&dev, 50U, &res) == TDC_GP22_OK);
    CHECK(res.hits_ch1 == 1U && res.hits_ch2 == 1U);
    CHECK(res.tof_ps >= 4990LL && res.tof_ps <= 5010LL);
}

int main(void)
{
    test_reg_builder();
    test_q16_conversion();
    test_init_and_self_test();
    test_measure_and_timeouts();
    printf("PASS: %d TDC-GP22 checks; regs, 0x81/0xB5 self-test, Q16.16->ps, overflow and wrap-safe timeout.\n", checks);
    return 0;
}
