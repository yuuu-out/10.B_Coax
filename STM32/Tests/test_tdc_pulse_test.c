#include "../User/tdc_pulse_test.h"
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

/* Virtual TDC-GP22 + dual-pulse hardware bridge */
typedef struct {
    uint32_t regs[7];
    uint16_t stat;
    uint32_t res0;
    uint8_t intn_level;
    uint8_t en_start;
    uint8_t rstn;
    uint8_t armed;
    int spi_fail;
    int fire_count;
    int reinit_count;
    uint32_t tick_ms;
    uint32_t tick_step_per_poll;
    uint32_t total_delay_us;
    TdcPulsePlan last_plan;
    int64_t wire_offset_ps;
    int64_t jitter_seq_ps[8];
    int drop_start;
    int drop_stop1;
} VirtualBench;

static int vbench_spi_frame(void *ctx, const uint8_t *tx, uint8_t *rx, uint16_t len)
{
    VirtualBench *v = (VirtualBench *)ctx;
    uint8_t op;

    if (v->spi_fail) {
        return -1;
    }
    memset(rx, 0, len);
    if (len == 0U) {
        return 0;
    }
    op = tx[0];
    if (op == TDC_GP22_OP_POWER_ON_RESET && len == 1U) {
        memset(v->regs, 0, sizeof(v->regs));
        v->intn_level = 1U;
        v->armed = 0U;
    } else if (op == TDC_GP22_OP_INIT && len == 1U) {
        v->intn_level = 1U;
        v->armed = 1U;
    } else if ((op & 0xF8U) == TDC_GP22_OP_WRITE_REG0 && len == 5U) {
        uint8_t idx = (uint8_t)(op & 0x07U);
        if (idx <= 6U) {
            v->regs[idx] = ((uint32_t)tx[1] << 24) | ((uint32_t)tx[2] << 16)
                         | ((uint32_t)tx[3] << 8)  | (uint32_t)tx[4];
        }
    } else if (op == TDC_GP22_OP_READ_REG1_HI && len == 2U) {
        rx[1] = (uint8_t)((v->regs[1] >> 24) & 0xFFU);
    } else if (op == TDC_GP22_OP_READ_STAT && len == 3U) {
        rx[1] = (uint8_t)((v->stat >> 8) & 0xFFU);
        rx[2] = (uint8_t)(v->stat & 0xFFU);
        v->intn_level = 1U;
    } else if (op == TDC_GP22_OP_READ_RES0 && len == 5U) {
        rx[1] = (uint8_t)((v->res0 >> 24) & 0xFFU);
        rx[2] = (uint8_t)((v->res0 >> 16) & 0xFFU);
        rx[3] = (uint8_t)((v->res0 >> 8) & 0xFFU);
        rx[4] = (uint8_t)(v->res0 & 0xFFU);
    }
    return 0;
}

static void vbench_set_rstn(void *ctx, uint8_t high)
{
    ((VirtualBench *)ctx)->rstn = high;
}

static void vbench_set_en_start(void *ctx, uint8_t high)
{
    ((VirtualBench *)ctx)->en_start = high;
}

static uint8_t vbench_read_intn(void *ctx)
{
    VirtualBench *v = (VirtualBench *)ctx;
    if (v->intn_level != 0U && v->tick_step_per_poll > 0U) {
        v->tick_ms += v->tick_step_per_poll;
    }
    return v->intn_level;
}

static uint32_t vbench_get_tick_ms(void *ctx)
{
    return ((VirtualBench *)ctx)->tick_ms;
}

static void vbench_delay_us(void *ctx, uint32_t us)
{
    ((VirtualBench *)ctx)->total_delay_us += us;
}

static void make_bus(VirtualBench *v, TdcGp22Bus *bus)
{
    bus->ctx = v;
    bus->spi_frame = vbench_spi_frame;
    bus->set_rstn = vbench_set_rstn;
    bus->set_en_start = vbench_set_en_start;
    bus->read_intn = vbench_read_intn;
    bus->get_tick_ms = vbench_get_tick_ms;
    bus->delay_us = vbench_delay_us;
}

static int vbench_reinit(void *ctx, TdcGp22 *dev)
{
    VirtualBench *v = (VirtualBench *)ctx;
    TdcGp22Bus bus;
    v->reinit_count++;
    make_bus(v, &bus);
    return tdc_gp22_init(dev, &bus, NULL);
}

static int vbench_stage_and_fire(void *ctx, const TdcPulsePlan *plan)
{
    VirtualBench *v = (VirtualBench *)ctx;
    uint8_t reg_div;
    uint64_t tref_intern_ps;
    int64_t meas_ps;
    int64_t q16;
    int idx;

    v->last_plan = *plan;
    idx = v->fire_count++;

    if (!v->armed || !v->en_start || v->drop_start) {
        /* START never arrived -> INTN stays HIGH */
        v->intn_level = 1U;
        return 0;
    }
    v->armed = 0U;

    if (v->drop_stop1) {
        /* START arrived, STOP1 missing -> TDC internal timeout bit9 + INTN LOW */
        v->stat = (uint16_t)(TDC_GP22_STAT_TIMEOUT_TDC | 0x0001U);
        v->res0 = TDC_GP22_ALU_OVERFLOW_RAW;
        v->intn_level = 0U;
        return 0;
    }

    reg_div = (uint8_t)((v->regs[0] >> 20) & 0x03U);
    tref_intern_ps = (1000000000000ULL * (1ULL << reg_div)) / 4000000ULL;

    /* Simulate real timer pulse interval (CCR2 - CCR1) * (1e12 / 240 MHz) + offset + jitter */
    meas_ps = (int64_t)(((uint64_t)(plan->ccr2 - plan->ccr1) * 1000000000000ULL + 120000000ULL) / 240000000ULL);
    meas_ps += v->wire_offset_ps + v->jitter_seq_ps[idx & 7];

    if (meas_ps >= (int64_t)(2ULL * tref_intern_ps)) {
        v->stat = 0x0009U;
        v->res0 = TDC_GP22_ALU_OVERFLOW_RAW;
        v->intn_level = 0U;
        return 0;
    }

    q16 = (meas_ps * 65536LL + (int64_t)(tref_intern_ps / 2ULL)) / (int64_t)tref_intern_ps;
    v->stat = (1U << TDC_GP22_STAT_HITS_CH1_SH) | 0x0001U; /* 0x0009 */
    v->res0 = (uint32_t)(int32_t)q16;
    v->intn_level = 0U;
    return 0;
}

static int feed_str(TdcCmdLine *line, const char *s, uint32_t now_ms, char *out, uint16_t cap)
{
    int got = 0;
    while (*s != '\0') {
        int r = tdc_cmd_line_push_byte(line, (uint8_t)*s, now_ms, out, cap);
        if (r != 0) {
            got = r;
        }
        ++s;
    }
    return got;
}

static void test_line_framing(void)
{
    TdcCmdLine line;
    char out[64];
    int r;
    unsigned i;

    tdc_cmd_line_init(&line);

    /* 1. CRLF (\r\n) emits exactly once on \r and skips following \n */
    CHECK(tdc_cmd_line_push_byte(&line, '1', 10U, out, sizeof(out)) == 0);
    CHECK(tdc_cmd_line_push_byte(&line, '0', 11U, out, sizeof(out)) == 0);
    CHECK(tdc_cmd_line_push_byte(&line, '0', 12U, out, sizeof(out)) == 0);
    CHECK(tdc_cmd_line_push_byte(&line, '\r', 13U, out, sizeof(out)) == 1);
    CHECK(strcmp(out, "100") == 0);
    CHECK(tdc_cmd_line_push_byte(&line, '\n', 13U, out, sizeof(out)) == 0);

    /* 2. LF-only (\n) and CR-only (\r, e.g. PuTTY) */
    CHECK(feed_str(&line, "250ns\n", 20U, out, sizeof(out)) == 1);
    CHECK(strcmp(out, "250ns") == 0);
    CHECK(feed_str(&line, "SELF\r", 30U, out, sizeof(out)) == 1);
    CHECK(strcmp(out, "SELF") == 0);

    /* 3. No-newline mode (SSCOM/XCOM without "Send Newline") + wraparound tick */
    CHECK(feed_str(&line, "500", 0xFFFFFFF0UL, out, sizeof(out)) == 0);
    CHECK(tdc_cmd_line_poll_timeout(&line, 0xFFFFFFFFUL, out, sizeof(out)) == 0); /* 15 ms < 35 ms */
    CHECK(tdc_cmd_line_poll_timeout(&line, 0x00000014UL, out, sizeof(out)) == 1); /* 36 ms >= 35 ms */
    CHECK(strcmp(out, "500") == 0);

    /* 4. Interactive backspace */
    CHECK(feed_str(&line, "109\b0\r\n", 100U, out, sizeof(out)) == 1);
    CHECK(strcmp(out, "100") == 0);

    /* 5. Oversized garbage line returns -1 and recovers cleanly for next command */
    for (i = 0; i < 80U; ++i) {
        (void)tdc_cmd_line_push_byte(&line, '9', 200U, out, sizeof(out));
    }
    r = tdc_cmd_line_push_byte(&line, '\n', 201U, out, sizeof(out));
    CHECK(r == -1);
    CHECK(feed_str(&line, "125\n", 210U, out, sizeof(out)) == 1);
    CHECK(strcmp(out, "125") == 0);
}

static void test_command_parser(void)
{
    TdcPulseCmd cmd;

    CHECK(tdc_pulse_parse_cmd("", &cmd) == TDC_CMD_NONE);
    CHECK(tdc_pulse_parse_cmd("   \t  ", &cmd) == TDC_CMD_NONE);

    CHECK(tdc_pulse_parse_cmd("help", &cmd) == TDC_CMD_HELP);
    CHECK(tdc_pulse_parse_cmd("  ? ", &cmd) == TDC_CMD_HELP);
    CHECK(tdc_pulse_parse_cmd("SELF", &cmd) == TDC_CMD_SELF_TEST);
    CHECK(tdc_pulse_parse_cmd("init", &cmd) == TDC_CMD_SELF_TEST);
    CHECK(tdc_pulse_parse_cmd("stat", &cmd) == TDC_CMD_SELF_TEST);

    CHECK(tdc_pulse_parse_cmd("100", &cmd) == TDC_CMD_MEASURE);
    CHECK(cmd.interval_ps == 100000UL && cmd.repeat_count == 1U);

    CHECK(tdc_pulse_parse_cmd("  250ns ", &cmd) == TDC_CMD_MEASURE);
    CHECK(cmd.interval_ps == 250000UL && cmd.repeat_count == 1U);

    CHECK(tdc_pulse_parse_cmd("12.5", &cmd) == TDC_CMD_MEASURE);
    CHECK(cmd.interval_ps == 12500UL && cmd.repeat_count == 1U);

    CHECK(tdc_pulse_parse_cmd("250000 ps", &cmd) == TDC_CMD_MEASURE);
    CHECK(cmd.interval_ps == 250000UL);

    CHECK(tdc_pulse_parse_cmd("1.5us", &cmd) == TDC_CMD_MEASURE);
    CHECK(cmd.interval_ps == 1500000UL);

    CHECK(tdc_pulse_parse_cmd("TDC 100 10", &cmd) == TDC_CMD_MEASURE);
    CHECK(cmd.interval_ps == 100000UL && cmd.repeat_count == 10U);

    CHECK(tdc_pulse_parse_cmd("T=240ns, 8", &cmd) == TDC_CMD_MEASURE);
    CHECK(cmd.interval_ps == 240000UL && cmd.repeat_count == 8U);

    CHECK(tdc_pulse_parse_cmd("pulse: 50 x16", &cmd) == TDC_CMD_MEASURE);
    CHECK(cmd.interval_ps == 50000UL && cmd.repeat_count == 16U);

    CHECK(tdc_pulse_parse_cmd("400 n=5", &cmd) == TDC_CMD_MEASURE);
    CHECK(cmd.interval_ps == 400000UL && cmd.repeat_count == 5U);

    /* Boundary checks: 4 ns .. 1900 ns, repeat 1 .. 64 */
    CHECK(tdc_pulse_parse_cmd("4", &cmd) == TDC_CMD_MEASURE && cmd.interval_ps == 4000UL);
    CHECK(tdc_pulse_parse_cmd("1900", &cmd) == TDC_CMD_MEASURE && cmd.interval_ps == 1900000UL);
    CHECK(tdc_pulse_parse_cmd("3.9", &cmd) == TDC_CMD_ERR_RANGE);
    CHECK(tdc_pulse_parse_cmd("0", &cmd) == TDC_CMD_ERR_RANGE);
    CHECK(tdc_pulse_parse_cmd("-50", &cmd) == TDC_CMD_ERR_RANGE);
    CHECK(tdc_pulse_parse_cmd("1901", &cmd) == TDC_CMD_ERR_RANGE);
    CHECK(tdc_pulse_parse_cmd("100 0", &cmd) == TDC_CMD_ERR_RANGE);
    CHECK(tdc_pulse_parse_cmd("100 65", &cmd) == TDC_CMD_ERR_RANGE);

    /* Syntax errors */
    CHECK(tdc_pulse_parse_cmd("abc", &cmd) == TDC_CMD_ERR_SYNTAX);
    CHECK(tdc_pulse_parse_cmd("100ms", &cmd) == TDC_CMD_ERR_SYNTAX);
    CHECK(tdc_pulse_parse_cmd("100 10 extra", &cmd) == TDC_CMD_ERR_SYNTAX);
}

static void test_timer_plan_quantization(void)
{
    TdcPulsePlan p;

    /* 4.00 ns -> 1 tick = 4167 ps (4.17 ns), DIV_CLKHS=1 */
    CHECK(tdc_pulse_calc_plan(4000UL, TDC_PULSE_TIM_HZ, &p) == TDC_GP22_OK);
    CHECK(p.delta_ticks == 1UL && p.actual_ps == 4167UL && p.div_clkhs == 1U);
    CHECK(p.ccr1 == 24UL && p.ccr2 == 25UL && p.arr == 25UL + 96UL - 1UL);

    /* 10.00 ns -> nearest 240 MHz tick is 2 ticks = 8333 ps (8.33 ns) */
    CHECK(tdc_pulse_calc_plan(10000UL, TDC_PULSE_TIM_HZ, &p) == TDC_GP22_OK);
    CHECK(p.delta_ticks == 2UL && p.actual_ps == 8333UL && p.div_clkhs == 1U);

    /* 12.50 ns -> exact 3 ticks = 12500 ps */
    CHECK(tdc_pulse_calc_plan(12500UL, TDC_PULSE_TIM_HZ, &p) == TDC_GP22_OK);
    CHECK(p.delta_ticks == 3UL && p.actual_ps == 12500UL);

    /* 100.00 ns -> exact 24 ticks = 100000 ps */
    CHECK(tdc_pulse_calc_plan(100000UL, TDC_PULSE_TIM_HZ, &p) == TDC_GP22_OK);
    CHECK(p.delta_ticks == 24UL && p.actual_ps == 100000UL && p.div_clkhs == 1U);
    CHECK(p.ccr1 == 24UL && p.ccr2 == 48UL && p.arr == 143UL);

    /* 1200.00 ns -> exact 288 ticks = 1200000 ps, auto-selects DIV_CLKHS=2 */
    CHECK(tdc_pulse_calc_plan(1200000UL, TDC_PULSE_TIM_HZ, &p) == TDC_GP22_OK);
    CHECK(p.delta_ticks == 288UL && p.actual_ps == 1200000UL && p.div_clkhs == 2U);

    /* Invalid arguments rejected */
    CHECK(tdc_pulse_calc_plan(3000UL, TDC_PULSE_TIM_HZ, &p) == TDC_GP22_ERR_PARAM);
    CHECK(tdc_pulse_calc_plan(2000000UL, TDC_PULSE_TIM_HZ, &p) == TDC_GP22_ERR_PARAM);
}

static void test_closed_loop_execution(void)
{
    VirtualBench vb;
    TdcGp22 dev;
    TdcPulseHw hw;
    TdcPulseShot shot;
    TdcPulseShot shots[16];
    TdcPulseBatchStats stats;
    int rc;

    memset(&vb, 0, sizeof(vb));
    memset(&dev, 0, sizeof(dev));
    vb.intn_level = 1U;
    vb.wire_offset_ps = 350LL; /* Simulated +350 ps trace skew */

    hw.ctx = &vb;
    hw.stage_and_fire = vbench_stage_and_fire;
    hw.reinit_tdc = vbench_reinit;
    hw.delay_us = vbench_delay_us;

    /* 1. Uninitialized dev auto-reinits via callback and measures 100 ns cleanly */
    rc = tdc_pulse_run_single(&dev, &hw, 100000UL, TDC_PULSE_TIM_HZ, &shot);
    CHECK(rc == TDC_GP22_OK && shot.rc == TDC_GP22_OK);
    CHECK(vb.reinit_count == 1 && dev.initialized == 1U);
    CHECK(dev.cfg.div_clkhs == 1U);
    CHECK(shot.plan.delta_ticks == 24UL);
    /* Q16.16 at DIV_CLKHS=1 has 7.63 ps granularity -> within +-8 ps of 100350 ps */
    CHECK(shot.tdc.tof_ps >= 100342LL && shot.tdc.tof_ps <= 100358LL);
    CHECK(shot.diff_ps >= 342LL && shot.diff_ps <= 358LL);

    /* 2. Measuring 1500 ns (> 900 ns) auto-switches Reg0 DIV_CLKHS from 1 -> 2 without overflow */
    rc = tdc_pulse_run_single(&dev, &hw, 1500000UL, TDC_PULSE_TIM_HZ, &shot);
    CHECK(rc == TDC_GP22_OK);
    CHECK(dev.cfg.div_clkhs == 2U);
    CHECK(((vb.regs[0] >> 20) & 0x03U) == 2U);
    CHECK(shot.tdc.tof_ps >= 1500334LL && shot.tdc.tof_ps <= 1500366LL);

    /* 3. Measuring 250 ns switches DIV_CLKHS back from 2 -> 1 */
    rc = tdc_pulse_run_single(&dev, &hw, 250000UL, TDC_PULSE_TIM_HZ, &shot);
    CHECK(rc == TDC_GP22_OK && dev.cfg.div_clkhs == 1U);
    CHECK(((vb.regs[0] >> 20) & 0x03U) == 1U);
    CHECK(shot.tdc.tof_ps >= 250342LL && shot.tdc.tof_ps <= 250358LL);

    /* 4. Multi-shot batch (8 shots @ 200 ns) with simulated jitter sequence */
    vb.jitter_seq_ps[0] = -60;
    vb.jitter_seq_ps[1] = -20;
    vb.jitter_seq_ps[2] = 0;
    vb.jitter_seq_ps[3] = 20;
    vb.jitter_seq_ps[4] = 60;
    vb.jitter_seq_ps[5] = -30;
    vb.jitter_seq_ps[6] = 30;
    vb.jitter_seq_ps[7] = 0;
    vb.fire_count = 0;
    vb.total_delay_us = 0UL;

    rc = tdc_pulse_run_batch(&dev, &hw, 200000UL, 8U, TDC_PULSE_TIM_HZ, shots, 16U, &stats);
    CHECK(rc == TDC_GP22_OK);
    CHECK(stats.total_count == 8U && stats.ok_count == 8U);
    CHECK(stats.avg_tof_ps >= 200342LL && stats.avg_tof_ps <= 200358LL);
    CHECK(stats.span_ps >= 110LL && stats.span_ps <= 135LL); /* ~120 ps p2p */
    CHECK(vb.total_delay_us >= 7000UL); /* >= 7 * 1000 us inter-shot cap settle */

    /* 5. Missing STOP1 wire -> TDC internal timeout (-5, stat=0x0201) */
    vb.drop_stop1 = 1;
    rc = tdc_pulse_run_single(&dev, &hw, 100000UL, TDC_PULSE_TIM_HZ, &shot);
    CHECK(rc == TDC_GP22_ERR_TDC_TIMEOUT && shot.rc == TDC_GP22_ERR_TDC_TIMEOUT);
    CHECK((shot.tdc.status & TDC_GP22_STAT_TIMEOUT_TDC) != 0U);
    vb.drop_stop1 = 0;

    /* 6. Missing START wire -> INTN host timeout (-4) */
    vb.drop_start = 1;
    vb.tick_step_per_poll = 5U;
    rc = tdc_pulse_run_single(&dev, &hw, 100000UL, TDC_PULSE_TIM_HZ, &shot);
    CHECK(rc == TDC_GP22_ERR_TIMEOUT && shot.rc == TDC_GP22_ERR_TIMEOUT);
    vb.drop_start = 0;
    vb.tick_step_per_poll = 0U;

    /* 7. SPI2 failure during batch aborts early without spinning 10 times */
    vb.spi_fail = 1;
    vb.fire_count = 0;
    rc = tdc_pulse_run_batch(&dev, &hw, 100000UL, 10U, TDC_PULSE_TIM_HZ, shots, 16U, &stats);
    CHECK(rc == TDC_GP22_ERR_SPI && stats.ok_count == 0U && vb.fire_count == 0);
}

int main(void)
{
    test_line_framing();
    test_command_parser();
    test_timer_plan_quantization();
    test_closed_loop_execution();
    printf("PASS: %d TDC dual-pulse & UART CLI closed-loop checks.\n", checks);
    return 0;
}
