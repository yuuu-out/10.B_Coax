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

typedef struct {
    uint32_t regs[7];
    uint16_t stat;
    uint32_t res0;
    uint8_t intn_level;
    uint8_t en_start;
    uint8_t rstn;
    uint8_t armed;
    int spi_fail;
    int single_fire_count;
    int cont_start_count;
    int cont_stop_count;
    int cont_active;
    int reinit_count;
    uint32_t tick_ms;
    uint32_t tick_step_per_poll;
    uint32_t total_delay_us;
    TdcOneShotPlan last_shot_plan;
    TdcContPlan last_cont_plan;
    int64_t cable_dt_ps;
    int64_t jitter_seq_ps[8];
    int drop_start;
    int drop_stop1;
    int wipe_regs_on_fire;
    uint8_t comp_falling_edge;
} VirtualTdrBench;

static int vtdr_spi_frame(void *ctx, const uint8_t *tx, uint8_t *rx, uint16_t len)
{
    VirtualTdrBench *v = (VirtualTdrBench *)ctx;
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

static void vtdr_set_rstn(void *ctx, uint8_t high)
{
    ((VirtualTdrBench *)ctx)->rstn = high;
}

static void vtdr_set_en_start(void *ctx, uint8_t high)
{
    ((VirtualTdrBench *)ctx)->en_start = high;
}

static uint8_t vtdr_read_intn(void *ctx)
{
    VirtualTdrBench *v = (VirtualTdrBench *)ctx;
    if (v->intn_level != 0U && v->tick_step_per_poll > 0U) {
        v->tick_ms += v->tick_step_per_poll;
    }
    return v->intn_level;
}

static uint32_t vtdr_get_tick_ms(void *ctx)
{
    return ((VirtualTdrBench *)ctx)->tick_ms;
}

static void vtdr_delay_us(void *ctx, uint32_t us)
{
    ((VirtualTdrBench *)ctx)->total_delay_us += us;
}

static void make_bus(VirtualTdrBench *v, TdcGp22Bus *bus)
{
    bus->ctx = v;
    bus->spi_frame = vtdr_spi_frame;
    bus->set_rstn = vtdr_set_rstn;
    bus->set_en_start = vtdr_set_en_start;
    bus->read_intn = vtdr_read_intn;
    bus->get_tick_ms = vtdr_get_tick_ms;
    bus->delay_us = vtdr_delay_us;
}

static int vtdr_reinit(void *ctx, TdcGp22 *dev)
{
    VirtualTdrBench *v = (VirtualTdrBench *)ctx;
    TdcGp22Bus bus;
    TdcGp22Config cfg;
    int rc;
    v->reinit_count++;
    make_bus(v, &bus);
    tdc_gp22_config_default(&cfg);
    cfg.neg_stop1 = TDC_SYNC_DEFAULT_NEG_STOP1; /* Board port default: FALL on SP1 */
    rc = tdc_gp22_init(dev, &bus, &cfg);
    v->en_start = 0U;
    return rc;
}

static int vtdr_fire_single(void *ctx, const TdcOneShotPlan *plan)
{
    VirtualTdrBench *v = (VirtualTdrBench *)ctx;
    uint8_t reg_div;
    uint8_t reg_neg_stop1;
    uint64_t tref_intern_ps;
    int64_t meas_ps;
    int64_t q16;
    int idx;

    /* Both channels MUST fire synchronously with identical CCR1 == CCR2 */
    if (plan->ccr1 != plan->ccr2) {
        return -1;
    }
    v->last_shot_plan = *plan;
    idx = v->single_fire_count++;

    /* Simulate transient GP22 POR / RSTN glitch wiping REG0..REG6 (EN_INT=0 -> INTN dead) */
    if (v->wipe_regs_on_fire > 0 && idx == v->wipe_regs_on_fire) {
        v->wipe_regs_on_fire = -1;
        memset(v->regs, 0, sizeof(v->regs));
        v->regs[1] = 0x55400000UL;
        v->intn_level = 1U;
        v->armed = 0U;
        return 0;
    }
    if ((v->regs[2] & 0xA0000000UL) == 0UL) {
        /* Real GP22 behavior: when REG2 EN_INT bits are 0, INTN never goes LOW */
        v->intn_level = 1U;
        return 0;
    }

    if (!v->armed || !v->en_start || v->drop_start) {
        v->intn_level = 1U;
        return 0;
    }
    v->armed = 0U;

    reg_neg_stop1 = (uint8_t)((v->regs[0] >> 9) & 0x01U);
    if (v->drop_stop1 || reg_neg_stop1 != v->comp_falling_edge) {
        v->stat = (uint16_t)(TDC_GP22_STAT_TIMEOUT_TDC | 0x0001U);
        v->res0 = TDC_GP22_ALU_OVERFLOW_RAW;
        v->intn_level = 0U;
        return 0;
    }

    reg_div = (uint8_t)((v->regs[0] >> 20) & 0x03U);
    tref_intern_ps = (1000000000000ULL * (1ULL << reg_div)) / 4000000ULL;

    meas_ps = v->cable_dt_ps + v->jitter_seq_ps[idx & 7];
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

static int vtdr_start_cont(void *ctx, const TdcContPlan *plan)
{
    VirtualTdrBench *v = (VirtualTdrBench *)ctx;
    if (plan->ccr1 != plan->ccr2) {
        return -1;
    }
    v->cont_start_count++;
    v->last_cont_plan = *plan;
    v->cont_active = 1;
    return 0;
}

static int vtdr_stop_cont(void *ctx)
{
    VirtualTdrBench *v = (VirtualTdrBench *)ctx;
    v->cont_stop_count++;
    v->cont_active = 0;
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

    CHECK(tdc_cmd_line_push_byte(&line, '1', 10U, out, sizeof(out)) == 0);
    CHECK(tdc_cmd_line_push_byte(&line, '\r', 11U, out, sizeof(out)) == 1);
    CHECK(strcmp(out, "1") == 0);
    CHECK(tdc_cmd_line_push_byte(&line, '\n', 11U, out, sizeof(out)) == 0);

    CHECK(feed_str(&line, "MEAS\n", 20U, out, sizeof(out)) == 1);
    CHECK(strcmp(out, "MEAS") == 0);
    CHECK(feed_str(&line, "SELF\r", 30U, out, sizeof(out)) == 1);
    CHECK(strcmp(out, "SELF") == 0);

    /* No-newline 35 ms idle auto-flush across 32-bit tick wraparound */
    CHECK(feed_str(&line, "1", 0xFFFFFFF0UL, out, sizeof(out)) == 0);
    CHECK(tdc_cmd_line_poll_timeout(&line, 0xFFFFFFFFUL, out, sizeof(out)) == 0);
    CHECK(tdc_cmd_line_poll_timeout(&line, 0x00000014UL, out, sizeof(out)) == 1);
    CHECK(strcmp(out, "1") == 0);

    /* Backspace & overflow recovery */
    CHECK(feed_str(&line, "MEAX\bS\r\n", 100U, out, sizeof(out)) == 1);
    CHECK(strcmp(out, "MEAS") == 0);

    for (i = 0; i < 80U; ++i) {
        (void)tdc_cmd_line_push_byte(&line, 'Z', 200U, out, sizeof(out));
    }
    r = tdc_cmd_line_push_byte(&line, '\n', 201U, out, sizeof(out));
    CHECK(r == -1);
    CHECK(feed_str(&line, "1\n", 210U, out, sizeof(out)) == 1);
    CHECK(strcmp(out, "1") == 0);
}

static void test_command_parser(void)
{
    TdcSyncCmd cmd;

    CHECK(tdc_sync_parse_cmd("", &cmd) == TDC_CMD_NONE);
    CHECK(tdc_sync_parse_cmd("   \t ", &cmd) == TDC_CMD_NONE);

    /* Single-shot TDC measurement triggers */
    CHECK(tdc_sync_parse_cmd("1", &cmd) == TDC_CMD_MEASURE && cmd.repeat_count == 1U);
    CHECK(tdc_sync_parse_cmd("  1  ", &cmd) == TDC_CMD_MEASURE && cmd.repeat_count == 1U);
    CHECK(tdc_sync_parse_cmd("MEAS", &cmd) == TDC_CMD_MEASURE && cmd.repeat_count == 1U);
    CHECK(tdc_sync_parse_cmd("m", &cmd) == TDC_CMD_MEASURE && cmd.repeat_count == 1U);
    CHECK(tdc_sync_parse_cmd("START", &cmd) == TDC_CMD_MEASURE && cmd.repeat_count == 1U);
    CHECK(tdc_sync_parse_cmd("SINGLE", &cmd) == TDC_CMD_MEASURE && cmd.repeat_count == 1U);
    CHECK(tdc_sync_parse_cmd("shot", &cmd) == TDC_CMD_MEASURE && cmd.repeat_count == 1U);
    CHECK(tdc_sync_parse_cmd("run", &cmd) == TDC_CMD_MEASURE && cmd.repeat_count == 1U);
    CHECK(tdc_sync_parse_cmd("go", &cmd) == TDC_CMD_MEASURE && cmd.repeat_count == 1U);
    CHECK(tdc_sync_parse_cmd("tdc", &cmd) == TDC_CMD_MEASURE && cmd.repeat_count == 1U);

    /* Multi-shot batches of single pulses */
    CHECK(tdc_sync_parse_cmd("1 10", &cmd) == TDC_CMD_MEASURE && cmd.repeat_count == 10U);
    CHECK(tdc_sync_parse_cmd("1,16", &cmd) == TDC_CMD_MEASURE && cmd.repeat_count == 16U);
    CHECK(tdc_sync_parse_cmd("1 x8", &cmd) == TDC_CMD_MEASURE && cmd.repeat_count == 8U);
    CHECK(tdc_sync_parse_cmd("MEAS 32", &cmd) == TDC_CMD_MEASURE && cmd.repeat_count == 32U);
    CHECK(tdc_sync_parse_cmd("START n=5", &cmd) == TDC_CMD_MEASURE && cmd.repeat_count == 5U);

    /* Self-test, edge, range, width, cont, stop, reset, stat, help */
    CHECK(tdc_sync_parse_cmd("SELF", &cmd) == TDC_CMD_SELF_TEST);
    CHECK(tdc_sync_parse_cmd("init", &cmd) == TDC_CMD_SELF_TEST);
    CHECK(tdc_sync_parse_cmd("EDGE RISE", &cmd) == TDC_CMD_SET_EDGE && cmd.neg_stop1 == 0U);
    CHECK(tdc_sync_parse_cmd("edge=fall", &cmd) == TDC_CMD_SET_EDGE && cmd.neg_stop1 == 1U);
    CHECK(tdc_sync_parse_cmd("RANGE 1000", &cmd) == TDC_CMD_SET_RANGE && cmd.div_clkhs == 1U);
    CHECK(tdc_sync_parse_cmd("range=2000ns", &cmd) == TDC_CMD_SET_RANGE && cmd.div_clkhs == 2U);
    CHECK(tdc_sync_parse_cmd("WIDTH 400", &cmd) == TDC_CMD_SET_WIDTH && cmd.width_ps == 400000UL);
    CHECK(tdc_sync_parse_cmd("width=200ns", &cmd) == TDC_CMD_SET_WIDTH && cmd.width_ps == 200000UL);
    CHECK(tdc_sync_parse_cmd("SPEED 192750648", &cmd) == TDC_CMD_SET_SPEED && cmd.speed_m_s == 192750648UL);
    CHECK(tdc_sync_parse_cmd("vp=2.0e8", &cmd) == TDC_CMD_SET_SPEED && cmd.speed_m_s == 200000000UL);
    CHECK(tdc_sync_parse_cmd("SPEED 5000000", &cmd) == TDC_CMD_ERR_RANGE);
    CHECK(tdc_sync_parse_cmd("SPEED 350000000", &cmd) == TDC_CMD_ERR_RANGE);

    CHECK(tdc_sync_parse_cmd("CONT", &cmd) == TDC_CMD_CONT_ON && !cmd.has_freq);
    CHECK(tdc_sync_parse_cmd("CONT ON", &cmd) == TDC_CMD_CONT_ON && !cmd.has_freq);
    CHECK(tdc_sync_parse_cmd("CONT 10kHz", &cmd) == TDC_CMD_CONT_ON && cmd.has_freq && cmd.freq_hz == 10000UL);
    CHECK(tdc_sync_parse_cmd("CONT OFF", &cmd) == TDC_CMD_STOP);
    CHECK(tdc_sync_parse_cmd("0", &cmd) == TDC_CMD_STOP);
    CHECK(tdc_sync_parse_cmd("STOP", &cmd) == TDC_CMD_STOP);

    CHECK(tdc_sync_parse_cmd("RESET", &cmd) == TDC_CMD_RESET);
    CHECK(tdc_sync_parse_cmd("STAT", &cmd) == TDC_CMD_STATUS);
    CHECK(tdc_sync_parse_cmd("HELP", &cmd) == TDC_CMD_HELP);
    CHECK(tdc_sync_parse_cmd("?", &cmd) == TDC_CMD_HELP);

    /* Reject bare numbers != 0/1 and out-of-range arguments */
    CHECK(tdc_sync_parse_cmd("100", &cmd) == TDC_CMD_ERR_SYNTAX);
    CHECK(tdc_sync_parse_cmd("400", &cmd) == TDC_CMD_ERR_SYNTAX);
    CHECK(tdc_sync_parse_cmd("1 0", &cmd) == TDC_CMD_ERR_RANGE);
    CHECK(tdc_sync_parse_cmd("1 65", &cmd) == TDC_CMD_ERR_RANGE);
    CHECK(tdc_sync_parse_cmd("MEAS -2", &cmd) == TDC_CMD_ERR_RANGE);
    CHECK(tdc_sync_parse_cmd("RANGE 500", &cmd) == TDC_CMD_ERR_RANGE);
    CHECK(tdc_sync_parse_cmd("WIDTH 5", &cmd) == TDC_CMD_ERR_RANGE);
}

static void test_one_shot_plan_math(void)
{
    TdcOneShotPlan p;

    /* Default 400.00 ns @ 240 MHz: exact 96 ticks, CCR1 == CCR2 == 24 (0 skew), ARR == 119 */
    CHECK(tdc_sync_calc_one_shot_plan(TDC_SYNC_DEFAULT_WIDTH_PS, TDC_PULSE_TIM_HZ, &p) == TDC_GP22_OK);
    CHECK(p.width_ticks == 96UL);
    CHECK(p.actual_width_ps == 400000UL);
    CHECK(p.ccr1 == 24UL && p.ccr2 == 24UL);
    CHECK(p.arr == 119UL);
    CHECK((p.arr - p.ccr1 + 1UL) == 96UL);

    /* Custom 100.00 ns via WIDTH 100: exact 24 ticks, ARR == 47 */
    CHECK(tdc_sync_calc_one_shot_plan(100000UL, TDC_PULSE_TIM_HZ, &p) == TDC_GP22_OK);
    CHECK(p.width_ticks == 24UL && p.actual_width_ps == 100000UL && p.arr == 47UL);

    CHECK(tdc_sync_calc_one_shot_plan(3000UL, TDC_PULSE_TIM_HZ, &p) == TDC_GP22_ERR_PARAM);
    CHECK(tdc_sync_calc_one_shot_plan(12000000UL, TDC_PULSE_TIM_HZ, &p) == TDC_GP22_ERR_PARAM);

    /* Measured 10.00 m reference @ 103,761 ps -> exact 10,000 mm (1000.0 cm) */
    CHECK(tdc_sync_ps_to_length_mm(103761LL, TDC_SYNC_DEFAULT_SPEED_M_S, 0LL) == 10000UL);
    CHECK(tdc_sync_ps_to_length_mm(103683LL, TDC_SYNC_DEFAULT_SPEED_M_S, 0LL) == 9992UL);
    CHECK(tdc_sync_ps_to_length_mm(103836LL, TDC_SYNC_DEFAULT_SPEED_M_S, 0LL) == 10007UL);
    CHECK(tdc_sync_ps_to_length_mm(0LL, TDC_SYNC_DEFAULT_SPEED_M_S, 0LL) == 0UL);
    CHECK(tdc_sync_ps_to_length_mm(-500LL, TDC_SYNC_DEFAULT_SPEED_M_S, 0LL) == 0UL);
}

static void test_closed_loop_single_pulse_tdc(void)
{
    VirtualTdrBench vb;
    TdcGp22 dev;
    TdcSyncCtrl ctrl;
    TdcSyncHw hw;
    TdcSyncCmd cmd;
    TdcSyncShot shot;
    TdcSyncShot shots[16];
    TdcSyncBatchStats stats;
    int rc;

    memset(&vb, 0, sizeof(vb));
    memset(&dev, 0, sizeof(dev));
    vb.intn_level = 1U;
    vb.comp_falling_edge = 1U; /* Board comparator outputs falling edge on reflection */
    vb.cable_dt_ps = 103761LL; /* Measured 10.00 m coax round-trip + comparator delay */

    hw.ctx = &vb;
    hw.fire_single = vtdr_fire_single;
    hw.start_continuous = vtdr_start_cont;
    hw.stop_continuous = vtdr_stop_cont;
    hw.reinit_tdc = vtdr_reinit;
    hw.delay_us = vtdr_delay_us;

    CHECK(tdc_sync_ctrl_init(&ctrl, TDC_PULSE_TIM_HZ) == TDC_GP22_OK);
    CHECK(ctrl.speed_m_s == 192750648UL && ctrl.neg_stop1 == 1U);

    /* 1. Single command "1": default SP1=FALL immediately captures falling-edge
     *    reflection at 103.761 ns -> 10,000 mm (1000.0 cm), and parks EN_START=0 */
    rc = tdc_sync_run_single(&ctrl, &dev, &hw, &shot);
    CHECK(rc == TDC_GP22_OK && shot.rc == TDC_GP22_OK);
    CHECK(vb.reinit_count == 1 && dev.initialized == 1U);
    CHECK(((vb.regs[0] >> 9) & 0x01U) == 1U && ((vb.regs[0] >> 8) & 0x01U) == 0U);
    CHECK(vb.single_fire_count == 1);
    CHECK(vb.last_shot_plan.ccr1 == 24UL && vb.last_shot_plan.ccr2 == 24UL);
    CHECK(vb.last_shot_plan.width_ticks == 96UL);
    CHECK(shot.tdc.tof_ps >= 103753LL && shot.tdc.tof_ps <= 103769LL);
    CHECK(shot.length_mm >= 9999UL && shot.length_mm <= 10001UL);
    CHECK(shot.tdc.hits_ch1 == 1U && shot.tdc.status == 0x0009U);
    CHECK(vb.en_start == 0U);

    /* 2. Non-inverting comparator + EDGE RISE switches REG0.NEG_STOP1 to 0 cleanly */
    vb.comp_falling_edge = 0U;
    CHECK(tdc_sync_run_single(&ctrl, &dev, &hw, &shot) == TDC_GP22_ERR_TDC_TIMEOUT);
    CHECK(tdc_sync_parse_cmd("EDGE RISE", &cmd) == TDC_CMD_SET_EDGE);
    CHECK(tdc_sync_apply_setting(&ctrl, &dev, &hw, &cmd) == TDC_GP22_OK);
    CHECK(((vb.regs[0] >> 9) & 0x01U) == 0U);
    CHECK(tdc_sync_run_single(&ctrl, &dev, &hw, &shot) == TDC_GP22_OK);
    CHECK(shot.tdc.tof_ps >= 103753LL && shot.tdc.tof_ps <= 103769LL);

    /* 3. Long cable (1500 ns) overflows RANGE 1000, succeeds with RANGE 2000, RESET restores */
    vb.cable_dt_ps = 1500000LL;
    CHECK(tdc_sync_run_single(&ctrl, &dev, &hw, &shot) == TDC_GP22_ERR_OVERFLOW);
    CHECK(tdc_sync_parse_cmd("RANGE 2000", &cmd) == TDC_CMD_SET_RANGE);
    CHECK(tdc_sync_apply_setting(&ctrl, &dev, &hw, &cmd) == TDC_GP22_OK);
    CHECK(((vb.regs[0] >> 20) & 0x03U) == 2U);
    CHECK(tdc_sync_run_single(&ctrl, &dev, &hw, &shot) == TDC_GP22_OK);
    CHECK(shot.tdc.tof_ps >= 1499984LL && shot.tdc.tof_ps <= 1500016LL);

    vb.comp_falling_edge = 1U;
    vb.cable_dt_ps = 103761LL;
    CHECK(tdc_sync_parse_cmd("SPEED 200000000", &cmd) == TDC_CMD_SET_SPEED);
    CHECK(tdc_sync_apply_setting(&ctrl, &dev, &hw, &cmd) == TDC_GP22_OK);
    CHECK(ctrl.speed_m_s == 200000000UL);
    CHECK(tdc_sync_parse_cmd("RESET", &cmd) == TDC_CMD_RESET);
    CHECK(tdc_sync_apply_setting(&ctrl, &dev, &hw, &cmd) == TDC_GP22_OK);
    CHECK(ctrl.neg_stop1 == 1U && ctrl.div_clkhs == 1U && ctrl.speed_m_s == 192750648UL);
    CHECK(((vb.regs[0] >> 9) & 0x01U) == 1U);

    /* 4. CONT ON for scope tuning auto-stops cleanly when single-shot measurement runs */
    CHECK(tdc_sync_parse_cmd("CONT ON", &cmd) == TDC_CMD_CONT_ON);
    CHECK(tdc_sync_apply_setting(&ctrl, &dev, &hw, &cmd) == TDC_GP22_OK);
    CHECK(ctrl.cont_running == 1U && vb.cont_active == 1);
    CHECK(tdc_sync_run_single(&ctrl, &dev, &hw, &shot) == TDC_GP22_OK);
    CHECK(ctrl.cont_running == 0U && vb.cont_active == 0 && vb.cont_stop_count == 1);

    /* 5. Batch of 8 single shots ("1 8") computes avg, min, max, p2p & length_mm */
    vb.jitter_seq_ps[0] = -75;
    vb.jitter_seq_ps[1] = 0;
    vb.jitter_seq_ps[2] = 75;
    vb.jitter_seq_ps[3] = -15;
    vb.jitter_seq_ps[4] = 15;
    vb.jitter_seq_ps[5] = -25;
    vb.jitter_seq_ps[6] = 25;
    vb.jitter_seq_ps[7] = 0;
    vb.total_delay_us = 0UL;
    rc = tdc_sync_run_batch(&ctrl, &dev, &hw, 8U, shots, 16U, &stats);
    CHECK(rc == TDC_GP22_OK && stats.ok_count == 8U && stats.total_count == 8U);
    CHECK(stats.avg_tof_ps >= 103753LL && stats.avg_tof_ps <= 103769LL);
    CHECK(stats.avg_length_mm >= 9999UL && stats.avg_length_mm <= 10001UL);
    CHECK(stats.span_ps >= 140LL && stats.span_ps <= 165LL);
    CHECK(stats.span_length_mm >= 13UL && stats.span_length_mm <= 16UL);
    CHECK(vb.total_delay_us >= 7000UL);

    /* 6. Missing START -> INTN timeout (-4); SPI2 failure aborts batch early */
    vb.drop_start = 1;
    vb.tick_step_per_poll = 5U;
    CHECK(tdc_sync_run_single(&ctrl, &dev, &hw, &shot) == TDC_GP22_ERR_TIMEOUT);
    CHECK(vb.en_start == 0U);
    vb.drop_start = 0;
    vb.tick_step_per_poll = 0U;

    vb.spi_fail = 1;
    vb.single_fire_count = 0;
    rc = tdc_sync_run_batch(&ctrl, &dev, &hw, 10U, shots, 16U, &stats);
    CHECK(rc == TDC_GP22_ERR_SPI && stats.ok_count == 0U && vb.single_fire_count == 0);
    vb.spi_fail = 0;

    /* 7. Mid-batch GP22 register wipe / INTN stall on shot #7 (#7/10 rc=-4 repro)
     *    auto-recovers via POR + register reload without needing manual SELF -> 10/10 ok! */
    vb.single_fire_count = 0;
    vb.reinit_count = 0;
    vb.tick_step_per_poll = 5U;
    vb.wipe_regs_on_fire = 6; /* 0-indexed 6 == Shot #7 of 10 */
    rc = tdc_sync_run_batch(&ctrl, &dev, &hw, 10U, shots, 16U, &stats);
    CHECK(rc == TDC_GP22_OK && stats.ok_count == 10U && vb.reinit_count == 1);
    vb.tick_step_per_poll = 0U;
}

static void test_cal_and_hw_cli_parser(void)
{
    TdcSyncCmd cmd;

    /* Calibration commands (default 10 m) */
    CHECK(tdc_sync_parse_cmd("CAL", &cmd) == TDC_CMD_CAL_SINGLE && cmd.cal_len_mm == 10000UL);
    CHECK(tdc_sync_parse_cmd("cal 10m", &cmd) == TDC_CMD_CAL_SINGLE && cmd.cal_len_mm == 10000UL);
    CHECK(tdc_sync_parse_cmd("CAL 10", &cmd) == TDC_CMD_CAL_SINGLE && cmd.cal_len_mm == 10000UL);
    CHECK(tdc_sync_parse_cmd("CAL 1000cm", &cmd) == TDC_CMD_CAL_SINGLE && cmd.cal_len_mm == 10000UL);
    CHECK(tdc_sync_parse_cmd("CAL 1000", &cmd) == TDC_CMD_CAL_SINGLE && cmd.cal_len_mm == 10000UL);
    CHECK(tdc_sync_parse_cmd("CAL 50cm", &cmd) == TDC_CMD_CAL_SINGLE && cmd.cal_len_mm == 500UL);
    CHECK(tdc_sync_parse_cmd("CALP1 1m", &cmd) == TDC_CMD_CAL_PT1 && cmd.cal_len_mm == 1000UL);
    CHECK(tdc_sync_parse_cmd("CALP2 10m", &cmd) == TDC_CMD_CAL_PT2 && cmd.cal_len_mm == 10000UL);
    CHECK(tdc_sync_parse_cmd("CALZERO", &cmd) == TDC_CMD_CAL_ZERO);
    CHECK(tdc_sync_parse_cmd("CAL ZERO", &cmd) == TDC_CMD_CAL_ZERO);
    CHECK(tdc_sync_parse_cmd("CALINFO", &cmd) == TDC_CMD_CAL_INFO);
    CHECK(tdc_sync_parse_cmd("CAL INFO", &cmd) == TDC_CMD_CAL_INFO);
    CHECK(tdc_sync_parse_cmd("CAL 100m", &cmd) == TDC_CMD_ERR_RANGE);

    /* Manual calibration setters */
    CHECK(tdc_sync_parse_cmd("T0 3760", &cmd) == TDC_CMD_SET_T0 && cmd.t0_ps == 3760LL);
    CHECK(tdc_sync_parse_cmd("T0 3.76ns", &cmd) == TDC_CMD_SET_T0 && cmd.t0_ps == 3760LL);
    CHECK(tdc_sync_parse_cmd("T0 -1.5ns", &cmd) == TDC_CMD_SET_T0 && cmd.t0_ps == -1500LL);
    CHECK(tdc_sync_parse_cmd("T0 500ns", &cmd) == TDC_CMD_ERR_RANGE);
    CHECK(tdc_sync_parse_cmd("C0 101.2", &cmd) == TDC_CMD_SET_C0 && cmd.c0_centi_pf_m == 10120UL);
    CHECK(tdc_sync_parse_cmd("C0=100pF/m", &cmd) == TDC_CMD_SET_C0 && cmd.c0_centi_pf_m == 10000UL);
    CHECK(tdc_sync_parse_cmd("C0 96.47", &cmd) == TDC_CMD_SET_C0 && cmd.c0_centi_pf_m == 9647UL);
    CHECK(tdc_sync_parse_cmd("C0 9.99", &cmd) == TDC_CMD_ERR_RANGE);
    CHECK(tdc_sync_parse_cmd("C0 500.01", &cmd) == TDC_CMD_ERR_RANGE);
    CHECK(tdc_sync_parse_cmd("RS 20", &cmd) == TDC_CMD_SET_RS && cmd.res_mohm == 20000UL);
    CHECK(tdc_sync_parse_cmd("RS=20.05ohm", &cmd) == TDC_CMD_SET_RS && cmd.res_mohm == 20050UL);
    CHECK(tdc_sync_parse_cmd("RZERO 0.35", &cmd) == TDC_CMD_SET_RZERO && cmd.res_mohm == 350UL);
    CHECK(tdc_sync_parse_cmd("RZERO 450mohm", &cmd) == TDC_CMD_SET_RZERO && cmd.res_mohm == 450UL);

    /* Hardware diagnostic & relay commands */
    CHECK(tdc_sync_parse_cmd("ADC", &cmd) == TDC_CMD_READ_ADC && cmd.adc_samples == 16U);
    CHECK(tdc_sync_parse_cmd("ADC 32", &cmd) == TDC_CMD_READ_ADC && cmd.adc_samples == 32U);
    CHECK(tdc_sync_parse_cmd("ADC 100", &cmd) == TDC_CMD_ERR_RANGE);
    CHECK(tdc_sync_parse_cmd("FREQ", &cmd) == TDC_CMD_READ_FREQ && cmd.gate_ms == 50U);
    CHECK(tdc_sync_parse_cmd("FREQ 40ms", &cmd) == TDC_CMD_READ_FREQ && cmd.gate_ms == 40U);
    CHECK(tdc_sync_parse_cmd("FREQ 80ms", &cmd) == TDC_CMD_ERR_RANGE);
    CHECK(tdc_sync_parse_cmd("RELAY", &cmd) == TDC_CMD_RELAY && cmd.relay_act == TDC_RELAY_ACT_QUERY);
    CHECK(tdc_sync_parse_cmd("RELAY TDC", &cmd) == TDC_CMD_RELAY && cmd.relay_act == TDC_RELAY_ACT_TDC);
    CHECK(tdc_sync_parse_cmd("RELAY CAP", &cmd) == TDC_CMD_RELAY && cmd.relay_act == TDC_RELAY_ACT_CAP);
    CHECK(tdc_sync_parse_cmd("RELAY RES", &cmd) == TDC_CMD_RELAY && cmd.relay_act == TDC_RELAY_ACT_RES);
    CHECK(tdc_sync_parse_cmd("RELAY RAW 1 0", &cmd) == TDC_CMD_RELAY &&
          cmd.relay_act == TDC_RELAY_ACT_RAW && cmd.relay_k1 == 1U && cmd.relay_k2 == 0U);
    CHECK(tdc_sync_parse_cmd("RELAY POL LOW", &cmd) == TDC_CMD_RELAY &&
          cmd.relay_act == TDC_RELAY_ACT_POL && cmd.relay_active_high == 0U);
    CHECK(tdc_sync_parse_cmd("RELAY POL HIGH", &cmd) == TDC_CMD_RELAY &&
          cmd.relay_act == TDC_RELAY_ACT_POL && cmd.relay_active_high == 1U);

    /* Terminal load detection commands (LOAD / LOAD BARE / LOAD 0 / LOAD <len>) */
    CHECK(tdc_sync_parse_cmd("LOAD", &cmd) == TDC_CMD_LOAD && cmd.load_mode == 0U);
    CHECK(tdc_sync_parse_cmd("load", &cmd) == TDC_CMD_LOAD && cmd.load_mode == 0U);
    CHECK(tdc_sync_parse_cmd("LD", &cmd) == TDC_CMD_LOAD && cmd.load_mode == 0U);
    CHECK(tdc_sync_parse_cmd("DETECT", &cmd) == TDC_CMD_LOAD && cmd.load_mode == 0U);
    CHECK(tdc_sync_parse_cmd("LOAD BARE", &cmd) == TDC_CMD_LOAD && cmd.load_mode == 1U && cmd.cal_len_mm == 0UL);
    CHECK(tdc_sync_parse_cmd("load bare", &cmd) == TDC_CMD_LOAD && cmd.load_mode == 1U && cmd.cal_len_mm == 0UL);
    CHECK(tdc_sync_parse_cmd("LOAD 0", &cmd) == TDC_CMD_LOAD && cmd.load_mode == 1U && cmd.cal_len_mm == 0UL);
    CHECK(tdc_sync_parse_cmd("LOAD 0m", &cmd) == TDC_CMD_LOAD && cmd.load_mode == 1U && cmd.cal_len_mm == 0UL);
    CHECK(tdc_sync_parse_cmd("LOAD 0cm", &cmd) == TDC_CMD_LOAD && cmd.load_mode == 1U && cmd.cal_len_mm == 0UL);
    CHECK(tdc_sync_parse_cmd("LOAD 0mm", &cmd) == TDC_CMD_LOAD && cmd.load_mode == 1U && cmd.cal_len_mm == 0UL);
    CHECK(tdc_sync_parse_cmd("LOAD 10m", &cmd) == TDC_CMD_LOAD && cmd.load_mode == 2U && cmd.cal_len_mm == 10000UL);
    CHECK(tdc_sync_parse_cmd("LOAD 10", &cmd) == TDC_CMD_LOAD && cmd.load_mode == 2U && cmd.cal_len_mm == 10000UL);
    CHECK(tdc_sync_parse_cmd("LOAD 500cm", &cmd) == TDC_CMD_LOAD && cmd.load_mode == 2U && cmd.cal_len_mm == 5000UL);
    CHECK(tdc_sync_parse_cmd("LOAD 0.5m", &cmd) == TDC_CMD_LOAD && cmd.load_mode == 2U && cmd.cal_len_mm == 500UL);
    CHECK(tdc_sync_parse_cmd("LOAD 0.05m", &cmd) == TDC_CMD_ERR_RANGE);
    CHECK(tdc_sync_parse_cmd("LOAD 100m", &cmd) == TDC_CMD_ERR_RANGE);
    CHECK(tdc_sync_parse_cmd("LOAD -2m", &cmd) == TDC_CMD_ERR_RANGE);
    CHECK(tdc_sync_parse_cmd("LOAD BARE extra", &cmd) == TDC_CMD_ERR_SYNTAX);
    CHECK(tdc_sync_parse_cmd("LOAD foo", &cmd) == TDC_CMD_ERR_SYNTAX);

    /* Direct LM393 capacitance relay + frequency test commands (CAP / MCAP / FCAP / CAP OFF) */
    CHECK(tdc_sync_parse_cmd("CAP", &cmd) == TDC_CMD_TEST_CAP &&
          cmd.cap_off == 0U && cmd.repeat_count == 1U && cmd.gate_ms == 50U);
    CHECK(tdc_sync_parse_cmd("mcap", &cmd) == TDC_CMD_TEST_CAP &&
          cmd.cap_off == 0U && cmd.repeat_count == 1U && cmd.gate_ms == 50U);
    CHECK(tdc_sync_parse_cmd("FCAP 10", &cmd) == TDC_CMD_TEST_CAP &&
          cmd.cap_off == 0U && cmd.repeat_count == 10U && cmd.gate_ms == 50U);
    CHECK(tdc_sync_parse_cmd("CAP 40ms", &cmd) == TDC_CMD_TEST_CAP &&
          cmd.cap_off == 0U && cmd.repeat_count == 1U && cmd.gate_ms == 40U);
    CHECK(tdc_sync_parse_cmd("CAP OFF", &cmd) == TDC_CMD_TEST_CAP && cmd.cap_off == 1U);
    CHECK(tdc_sync_parse_cmd("CAP 0", &cmd) == TDC_CMD_TEST_CAP && cmd.cap_off == 1U);
    CHECK(tdc_sync_parse_cmd("CAP TDC", &cmd) == TDC_CMD_TEST_CAP && cmd.cap_off == 1U);
    CHECK(tdc_sync_parse_cmd("CAP 80ms", &cmd) == TDC_CMD_ERR_RANGE);
    CHECK(tdc_sync_parse_cmd("CAP 100", &cmd) == TDC_CMD_ERR_RANGE);
    CHECK(tdc_sync_parse_cmd("CAP foo", &cmd) == TDC_CMD_ERR_SYNTAX);
}

int main(void)
{
    test_line_framing();
    test_command_parser();
    test_cal_and_hw_cli_parser();
    test_one_shot_plan_math();
    test_closed_loop_single_pulse_tdc();
    printf("PASS: %d STM32 sync 1-shot 400ns TDR, load R/C, calibration & HW CLI checks.\n", checks);
    return 0;
}
