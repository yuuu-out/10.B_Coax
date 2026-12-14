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
    int start_calls;
    int stop_calls;
    int single_calls;
    int hw_active;
    int fail_start;
    int fail_stop;
    int fail_single;
    TdcSyncPlan last_plan;
} VirtualSyncTim;

static int vtim_start_cont(void *ctx, const TdcSyncPlan *plan)
{
    VirtualSyncTim *v = (VirtualSyncTim *)ctx;
    v->start_calls++;
    if (v->fail_start) {
        return -1;
    }
    v->last_plan = *plan;
    v->hw_active = 1;
    return 0;
}

static int vtim_stop_cont(void *ctx)
{
    VirtualSyncTim *v = (VirtualSyncTim *)ctx;
    v->stop_calls++;
    if (v->fail_stop) {
        return -1;
    }
    v->hw_active = 0;
    return 0;
}

static int vtim_fire_single(void *ctx, const TdcSyncPlan *plan)
{
    VirtualSyncTim *v = (VirtualSyncTim *)ctx;
    v->single_calls++;
    if (v->fail_single) {
        return -1;
    }
    v->last_plan = *plan;
    v->hw_active = 0;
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

    /* 1. CRLF (\r\n) emits once on \r and skips following \n */
    CHECK(tdc_cmd_line_push_byte(&line, '1', 10U, out, sizeof(out)) == 0);
    CHECK(tdc_cmd_line_push_byte(&line, '\r', 11U, out, sizeof(out)) == 1);
    CHECK(strcmp(out, "1") == 0);
    CHECK(tdc_cmd_line_push_byte(&line, '\n', 11U, out, sizeof(out)) == 0);

    /* 2. LF-only (\n) and CR-only (\r) */
    CHECK(feed_str(&line, "START\n", 20U, out, sizeof(out)) == 1);
    CHECK(strcmp(out, "START") == 0);
    CHECK(feed_str(&line, "STOP\r", 30U, out, sizeof(out)) == 1);
    CHECK(strcmp(out, "STOP") == 0);

    /* 3. No-newline mode (SSCOM/XCOM without "Send Newline") + 32-bit tick wraparound */
    CHECK(feed_str(&line, "ON", 0xFFFFFFF0UL, out, sizeof(out)) == 0);
    CHECK(tdc_cmd_line_poll_timeout(&line, 0xFFFFFFFFUL, out, sizeof(out)) == 0);
    CHECK(tdc_cmd_line_poll_timeout(&line, 0x00000014UL, out, sizeof(out)) == 1);
    CHECK(strcmp(out, "ON") == 0);

    /* 4. Interactive backspace */
    CHECK(feed_str(&line, "STAP\bRT\r\n", 100U, out, sizeof(out)) == 1);
    CHECK(strcmp(out, "START") == 0);

    /* 5. Oversized garbage line returns -1 and recovers cleanly */
    for (i = 0; i < 80U; ++i) {
        (void)tdc_cmd_line_push_byte(&line, 'X', 200U, out, sizeof(out));
    }
    r = tdc_cmd_line_push_byte(&line, '\n', 201U, out, sizeof(out));
    CHECK(r == -1);
    CHECK(feed_str(&line, "0\n", 210U, out, sizeof(out)) == 1);
    CHECK(strcmp(out, "0") == 0);
}

static void test_command_parser(void)
{
    TdcSyncCmd cmd;

    CHECK(tdc_sync_parse_cmd("", &cmd) == TDC_CMD_NONE);
    CHECK(tdc_sync_parse_cmd("   \t  ", &cmd) == TDC_CMD_NONE);

    /* Start shortcuts */
    CHECK(tdc_sync_parse_cmd("1", &cmd) == TDC_CMD_START && !cmd.has_freq);
    CHECK(tdc_sync_parse_cmd("  1  ", &cmd) == TDC_CMD_START && !cmd.has_freq);
    CHECK(tdc_sync_parse_cmd("START", &cmd) == TDC_CMD_START && !cmd.has_freq);
    CHECK(tdc_sync_parse_cmd("on", &cmd) == TDC_CMD_START && !cmd.has_freq);
    CHECK(tdc_sync_parse_cmd("RUN", &cmd) == TDC_CMD_START && !cmd.has_freq);
    CHECK(tdc_sync_parse_cmd("cont", &cmd) == TDC_CMD_START && !cmd.has_freq);
    CHECK(tdc_sync_parse_cmd("go", &cmd) == TDC_CMD_START && !cmd.has_freq);

    /* Start with inline frequency */
    CHECK(tdc_sync_parse_cmd("START 1000", &cmd) == TDC_CMD_START);
    CHECK(cmd.has_freq == 1U && cmd.freq_hz == 1000UL);
    CHECK(tdc_sync_parse_cmd("on 10kHz", &cmd) == TDC_CMD_START);
    CHECK(cmd.has_freq == 1U && cmd.freq_hz == 10000UL);
    CHECK(tdc_sync_parse_cmd("run 2.5khz", &cmd) == TDC_CMD_START);
    CHECK(cmd.has_freq == 1U && cmd.freq_hz == 2500UL);

    /* Stop shortcuts */
    CHECK(tdc_sync_parse_cmd("0", &cmd) == TDC_CMD_STOP);
    CHECK(tdc_sync_parse_cmd("  0 ", &cmd) == TDC_CMD_STOP);
    CHECK(tdc_sync_parse_cmd("STOP", &cmd) == TDC_CMD_STOP);
    CHECK(tdc_sync_parse_cmd("off", &cmd) == TDC_CMD_STOP);

    /* Single, Reset, Status, Help */
    CHECK(tdc_sync_parse_cmd("SINGLE", &cmd) == TDC_CMD_SINGLE);
    CHECK(tdc_sync_parse_cmd("once", &cmd) == TDC_CMD_SINGLE);
    CHECK(tdc_sync_parse_cmd("shot", &cmd) == TDC_CMD_SINGLE);
    CHECK(tdc_sync_parse_cmd("RESET", &cmd) == TDC_CMD_RESET);
    CHECK(tdc_sync_parse_cmd("default", &cmd) == TDC_CMD_RESET);
    CHECK(tdc_sync_parse_cmd("STAT", &cmd) == TDC_CMD_STATUS);
    CHECK(tdc_sync_parse_cmd("status", &cmd) == TDC_CMD_STATUS);
    CHECK(tdc_sync_parse_cmd("HELP", &cmd) == TDC_CMD_HELP);
    CHECK(tdc_sync_parse_cmd(" ? ", &cmd) == TDC_CMD_HELP);

    /* Explicit FREQ and WIDTH */
    CHECK(tdc_sync_parse_cmd("FREQ 1000", &cmd) == TDC_CMD_SET_FREQ && cmd.freq_hz == 1000UL);
    CHECK(tdc_sync_parse_cmd("freq=50kHz", &cmd) == TDC_CMD_SET_FREQ && cmd.freq_hz == 50000UL);
    CHECK(tdc_sync_parse_cmd("f: 250hz", &cmd) == TDC_CMD_SET_FREQ && cmd.freq_hz == 250UL);

    CHECK(tdc_sync_parse_cmd("WIDTH 400", &cmd) == TDC_CMD_SET_WIDTH && cmd.width_ps == 400000UL);
    CHECK(tdc_sync_parse_cmd("width=400ns", &cmd) == TDC_CMD_SET_WIDTH && cmd.width_ps == 400000UL);
    CHECK(tdc_sync_parse_cmd("w: 1.2us", &cmd) == TDC_CMD_SET_WIDTH && cmd.width_ps == 1200000UL);
    CHECK(tdc_sync_parse_cmd("WIDTH 25000ps", &cmd) == TDC_CMD_SET_WIDTH && cmd.width_ps == 25000UL);

    /* Bare numbers other than 0 and 1 must NOT silently misfire as 1/0 */
    CHECK(tdc_sync_parse_cmd("100", &cmd) == TDC_CMD_ERR_SYNTAX);
    CHECK(tdc_sync_parse_cmd("400", &cmd) == TDC_CMD_ERR_SYNTAX);
    CHECK(tdc_sync_parse_cmd("10", &cmd) == TDC_CMD_ERR_SYNTAX);
    CHECK(tdc_sync_parse_cmd("00", &cmd) == TDC_CMD_ERR_SYNTAX);
    CHECK(tdc_sync_parse_cmd("abc", &cmd) == TDC_CMD_ERR_SYNTAX);

    /* Range boundaries: FREQ 10..200000 Hz, WIDTH 8..10000 ns */
    CHECK(tdc_sync_parse_cmd("FREQ 10", &cmd) == TDC_CMD_SET_FREQ && cmd.freq_hz == 10UL);
    CHECK(tdc_sync_parse_cmd("FREQ 200kHz", &cmd) == TDC_CMD_SET_FREQ && cmd.freq_hz == 200000UL);
    CHECK(tdc_sync_parse_cmd("FREQ 9", &cmd) == TDC_CMD_ERR_RANGE);
    CHECK(tdc_sync_parse_cmd("FREQ 200001", &cmd) == TDC_CMD_ERR_RANGE);
    CHECK(tdc_sync_parse_cmd("FREQ -100", &cmd) == TDC_CMD_ERR_RANGE);
    CHECK(tdc_sync_parse_cmd("START 5", &cmd) == TDC_CMD_ERR_RANGE);

    CHECK(tdc_sync_parse_cmd("WIDTH 8", &cmd) == TDC_CMD_SET_WIDTH && cmd.width_ps == 8000UL);
    CHECK(tdc_sync_parse_cmd("WIDTH 10us", &cmd) == TDC_CMD_SET_WIDTH && cmd.width_ps == 10000000UL);
    CHECK(tdc_sync_parse_cmd("WIDTH 7.9", &cmd) == TDC_CMD_ERR_RANGE);
    CHECK(tdc_sync_parse_cmd("WIDTH 10001", &cmd) == TDC_CMD_ERR_RANGE);
    CHECK(tdc_sync_parse_cmd("WIDTH -20", &cmd) == TDC_CMD_ERR_RANGE);
}

static void test_timer_plan_math(void)
{
    TdcSyncPlan p;

    /* 1. Exact FPGA-equivalent default: 400.00 ns width, 1.000 kHz (1.000 ms) @ 240 MHz */
    CHECK(tdc_sync_calc_plan(TDC_SYNC_DEFAULT_WIDTH_PS, TDC_SYNC_DEFAULT_FREQ_HZ,
                             TDC_PULSE_TIM_HZ, &p) == TDC_SYNC_OK);
    CHECK(p.width_ticks == 96UL);
    CHECK(p.period_ticks == 240000UL);
    CHECK(p.actual_width_ps == 400000UL);
    CHECK(p.actual_period_ns == 1000000UL);
    CHECK(p.actual_freq_hz == 1000UL);
    /* Both pins synchronous: CCR1 == CCR2 == 239904, ARR == 239999 -> 96 HIGH ticks */
    CHECK(p.ccr1 == 239904UL && p.ccr2 == 239904UL);
    CHECK(p.arr == 239999UL);
    CHECK((p.arr - p.ccr1 + 1UL) == 96UL);
    /* Preload CNT starts 24 ticks (100 ns) below CCR1 so pin starts strictly LOW */
    CHECK(p.start_cnt == 239880UL && p.start_cnt < p.ccr1);

    /* 2. 400 ns @ 10 kHz (100 us = 24,000 ticks) */
    CHECK(tdc_sync_calc_plan(400000UL, 10000UL, TDC_PULSE_TIM_HZ, &p) == TDC_SYNC_OK);
    CHECK(p.width_ticks == 96UL && p.period_ticks == 24000UL);
    CHECK(p.ccr1 == 23904UL && p.ccr2 == 23904UL && p.arr == 23999UL);

    /* 3. 400 ns @ 10 Hz (100 ms = 24,000,000 ticks in 32-bit TIM5) */
    CHECK(tdc_sync_calc_plan(400000UL, 10UL, TDC_PULSE_TIM_HZ, &p) == TDC_SYNC_OK);
    CHECK(p.width_ticks == 96UL && p.period_ticks == 24000000UL);
    CHECK(p.ccr1 == p.ccr2 && (p.arr - p.ccr1 + 1UL) == 96UL);

    /* 4. Reject width >= period - 200 ns (e.g. 5 us width @ 200 kHz = 5 us period) */
    CHECK(tdc_sync_calc_plan(5000000UL, 200000UL, TDC_PULSE_TIM_HZ, &p) == TDC_SYNC_ERR_PARAM);
    CHECK(tdc_sync_calc_plan(4850000UL, 200000UL, TDC_PULSE_TIM_HZ, &p) == TDC_SYNC_ERR_PARAM);
    /* 4.75 us (1140 ticks) @ 200 kHz (1200 ticks) leaves 60 ticks >= 48 ticks -> allowed */
    CHECK(tdc_sync_calc_plan(4750000UL, 200000UL, TDC_PULSE_TIM_HZ, &p) == TDC_SYNC_OK);
}

static void test_sync_controller(void)
{
    VirtualSyncTim vtim;
    TdcSyncCtrl ctrl;
    TdcSyncHw hw;
    TdcSyncCmd cmd;
    uint8_t already_on = 0U;

    memset(&vtim, 0, sizeof(vtim));
    hw.ctx = &vtim;
    hw.start_continuous = vtim_start_cont;
    hw.stop_continuous = vtim_stop_cont;
    hw.fire_single = vtim_fire_single;

    /* 1. Boot init stays strictly OFF with FPGA-equivalent 400 ns / 1 kHz plan */
    CHECK(tdc_sync_ctrl_init(&ctrl, TDC_PULSE_TIM_HZ) == TDC_SYNC_OK);
    CHECK(ctrl.running == 0U && vtim.hw_active == 0 && vtim.start_calls == 0);
    CHECK(ctrl.plan.width_ticks == 96UL && ctrl.plan.period_ticks == 240000UL);

    /* 2. UART "1" starts continuous 400 ns 1 kHz synchronous dual-pin output */
    CHECK(tdc_sync_parse_cmd("1", &cmd) == TDC_CMD_START);
    CHECK(tdc_sync_ctrl_apply(&ctrl, &hw, &cmd, &already_on) == TDC_SYNC_OK);
    CHECK(ctrl.running == 1U && vtim.hw_active == 1 && already_on == 0U);
    CHECK(vtim.start_calls == 1 && vtim.last_plan.ccr1 == 239904UL && vtim.last_plan.ccr2 == 239904UL);

    /* 3. Sending "START" again while running at same setting does not disturb phase */
    CHECK(tdc_sync_parse_cmd("START", &cmd) == TDC_CMD_START);
    CHECK(tdc_sync_ctrl_apply(&ctrl, &hw, &cmd, &already_on) == TDC_SYNC_OK);
    CHECK(ctrl.running == 1U && already_on == 1U);
    CHECK(vtim.start_calls == 1 && vtim.stop_calls == 0);

    /* 4. Live FREQ tuning while ON cleanly stops current cycle and restarts new period */
    CHECK(tdc_sync_parse_cmd("FREQ 10kHz", &cmd) == TDC_CMD_SET_FREQ);
    CHECK(tdc_sync_ctrl_apply(&ctrl, &hw, &cmd, &already_on) == TDC_SYNC_OK);
    CHECK(ctrl.running == 1U && vtim.hw_active == 1);
    CHECK(vtim.stop_calls == 1 && vtim.start_calls == 2);
    CHECK(vtim.last_plan.period_ticks == 24000UL && vtim.last_plan.width_ticks == 96UL);

    /* 5. UART "0" stops cleanly and parks LOW */
    CHECK(tdc_sync_parse_cmd("0", &cmd) == TDC_CMD_STOP);
    CHECK(tdc_sync_ctrl_apply(&ctrl, &hw, &cmd, &already_on) == TDC_SYNC_OK);
    CHECK(ctrl.running == 0U && vtim.hw_active == 0 && vtim.stop_calls == 2);

    /* 6. WIDTH tuning while OFF updates config without turning hardware ON */
    CHECK(tdc_sync_parse_cmd("WIDTH 200ns", &cmd) == TDC_CMD_SET_WIDTH);
    CHECK(tdc_sync_ctrl_apply(&ctrl, &hw, &cmd, &already_on) == TDC_SYNC_OK);
    CHECK(ctrl.running == 0U && vtim.hw_active == 0 && ctrl.plan.width_ticks == 48UL);

    /* 7. RESET restores exact 400 ns / 1 kHz default */
    CHECK(tdc_sync_parse_cmd("RESET", &cmd) == TDC_CMD_RESET);
    CHECK(tdc_sync_ctrl_apply(&ctrl, &hw, &cmd, &already_on) == TDC_SYNC_OK);
    CHECK(ctrl.plan.width_ticks == 96UL && ctrl.plan.period_ticks == 240000UL);

    /* 8. SINGLE while ON cleanly stops continuous output, fires 1 pulse, leaves OFF */
    CHECK(tdc_sync_parse_cmd("ON", &cmd) == TDC_CMD_START);
    CHECK(tdc_sync_ctrl_apply(&ctrl, &hw, &cmd, &already_on) == TDC_SYNC_OK);
    CHECK(ctrl.running == 1U);
    CHECK(tdc_sync_parse_cmd("SINGLE", &cmd) == TDC_CMD_SINGLE);
    CHECK(tdc_sync_ctrl_apply(&ctrl, &hw, &cmd, &already_on) == TDC_SYNC_OK);
    CHECK(ctrl.running == 0U && vtim.hw_active == 0 && vtim.single_calls == 1);

    /* 9. Hardware start failure leaves running=0 */
    vtim.fail_start = 1;
    CHECK(tdc_sync_parse_cmd("1", &cmd) == TDC_CMD_START);
    CHECK(tdc_sync_ctrl_apply(&ctrl, &hw, &cmd, &already_on) == TDC_SYNC_ERR_HW);
    CHECK(ctrl.running == 0U && vtim.hw_active == 0);
}

int main(void)
{
    test_line_framing();
    test_command_parser();
    test_timer_plan_math();
    test_sync_controller();
    printf("PASS: %d STM32 sync 400ns dual-pulse & UART CLI checks.\n", checks);
    return 0;
}
