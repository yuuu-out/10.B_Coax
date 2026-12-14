/* Pure-C programmable dual-pulse interval planner, UART command parser,
 * and TDC-GP22 closed-loop verification runner (HAL-independent).
 *
 * Hardware target:
 *   Pin 1 (START) : TIM5_CH1 on PH10 (Header P1-31) -> TDC-GP22 STA (START)
 *   Pin 2 (STOP1) : TIM5_CH2 on PH11 (Header P1-32) -> TDC-GP22 SP1 (STOP1)
 *   Timer clock   : 240 MHz (1 tick = 4.1667 ns, 32-bit One-Pulse PWM Mode 2)
 */
#ifndef TDC_PULSE_TEST_H
#define TDC_PULSE_TEST_H

#include <stdint.h>
#include "tdc_gp22.h"

#define TDC_PULSE_TIM_HZ            240000000UL
#define TDC_PULSE_MIN_PS            4000UL      /* 4.00 ns (> GP22 3.5 ns min) */
#define TDC_PULSE_MAX_PS            1900000UL   /* 1900.00 ns (< GP22 2000 ns ceiling) */
#define TDC_PULSE_DIV1_MAX_PS       900000UL    /* <= 900 ns -> DIV_CLKHS=1, else 2 */
#define TDC_PULSE_LEAD_TICKS        24UL        /* 100 ns quiet lead-in before START */
#define TDC_PULSE_WIDTH_TICKS       96UL        /* 400 ns STOP1 high pulse width */
#define TDC_PULSE_MAX_REPEAT        64U
#define TDC_PULSE_CMD_BUF_LEN       64U
#define TDC_PULSE_CMD_IDLE_MS       35UL        /* Auto-flush command without CR/LF */

typedef enum {
    TDC_CMD_NONE = 0,
    TDC_CMD_MEASURE = 1,
    TDC_CMD_SELF_TEST = 2,
    TDC_CMD_HELP = 3,
    TDC_CMD_ERR_SYNTAX = -1,
    TDC_CMD_ERR_RANGE = -2
} TdcCmdType;

typedef struct {
    TdcCmdType type;
    uint32_t interval_ps;   /* Requested interval in picoseconds */
    uint16_t repeat_count;  /* Number of pulse pairs to fire (1..TDC_PULSE_MAX_REPEAT) */
} TdcPulseCmd;

typedef struct {
    uint32_t req_ps;        /* User-requested interval in ps */
    uint32_t actual_ps;     /* Quantized hardware timer interval in ps */
    uint32_t delta_ticks;   /* CCR2 - CCR1 ticks at tim_hz */
    uint32_t ccr1;          /* START rising edge tick */
    uint32_t ccr2;          /* STOP1 rising edge tick */
    uint32_t arr;           /* Common falling edge / OPM stop tick */
    uint8_t div_clkhs;      /* Required GP22 DIV_CLKHS (1 or 2) */
} TdcPulsePlan;

typedef struct {
    char buf[TDC_PULSE_CMD_BUF_LEN];
    uint8_t len;
    uint8_t overflow;
    uint8_t skip_lf;
    uint32_t last_rx_ms;
} TdcCmdLine;

typedef struct {
    void *ctx;
    int (*stage_and_fire)(void *ctx, const TdcPulsePlan *plan);
    int (*reinit_tdc)(void *ctx, TdcGp22 *dev);
    void (*delay_us)(void *ctx, uint32_t us);
} TdcPulseHw;

typedef struct {
    int rc;                 /* TDC_GP22_OK or negative TdcGp22Status / hw error */
    TdcPulsePlan plan;
    TdcGp22Result tdc;
    int64_t diff_ps;        /* tdc.tof_ps - (int64_t)plan.actual_ps */
} TdcPulseShot;

typedef struct {
    uint16_t total_count;
    uint16_t ok_count;
    int last_err_rc;
    int64_t avg_tof_ps;
    int64_t min_tof_ps;
    int64_t max_tof_ps;
    int64_t span_ps;
    int64_t avg_diff_ps;
} TdcPulseBatchStats;

void tdc_cmd_line_init(TdcCmdLine *line);
int tdc_cmd_line_push_byte(TdcCmdLine *line, uint8_t byte, uint32_t now_ms,
                           char *out_str, uint16_t out_cap);
int tdc_cmd_line_poll_timeout(TdcCmdLine *line, uint32_t now_ms,
                              char *out_str, uint16_t out_cap);

TdcCmdType tdc_pulse_parse_cmd(const char *str, TdcPulseCmd *out_cmd);
int tdc_pulse_calc_plan(uint32_t req_ps, uint32_t tim_hz, TdcPulsePlan *out_plan);

int tdc_pulse_run_single(TdcGp22 *dev, const TdcPulseHw *hw,
                         uint32_t req_ps, uint32_t tim_hz, TdcPulseShot *out_shot);
int tdc_pulse_run_batch(TdcGp22 *dev, const TdcPulseHw *hw,
                        uint32_t req_ps, uint16_t repeat_count, uint32_t tim_hz,
                        TdcPulseShot *shots_buf, uint16_t shots_cap,
                        TdcPulseBatchStats *out_stats);

#endif
