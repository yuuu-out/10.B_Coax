/* Pure-C synchronous dual-pin single-pulse (400 ns) TDR planner, UART command
 * parser, and TDC-GP22 closed-loop measurement runner (HAL-independent).
 *
 * Signal chain:
 *   Pin 1 : TIM5_CH1 on PH10 (Header P1-31) -> TDC-GP22 STA (START)
 *   Pin 2 : TIM5_CH2 on PH11 (Header P1-32) -> Cable & Comparator -> TDC-GP22 SP1 (STOP1)
 *
 * Default uncalibrated effective propagation speed:
 *   L = 10.00 m, dt_avg = 103.761 ns (103,761 ps), t0 = 0
 *   -> vp = 2 * L / dt = 192,750,648 m/s (~1.9275 x 10^8 m/s).
 */
#ifndef TDC_PULSE_TEST_H
#define TDC_PULSE_TEST_H

#include <stdint.h>
#include "tdc_gp22.h"

#define TDC_PULSE_TIM_HZ                240000000UL
#define TDC_SYNC_DEFAULT_WIDTH_PS       400000UL    /* 400.00 ns = 96 ticks @ 240 MHz */
#define TDC_SYNC_DEFAULT_FREQ_HZ        1000UL      /* 1.000 kHz for optional CONT scope tune */
#define TDC_SYNC_DEFAULT_SPEED_M_S      192750648UL /* 1.9275e8 m/s (10.00 m @ 103.761 ns, t0=0) */
#define TDC_SYNC_DEFAULT_OFFSET_PS      0LL
#define TDC_SYNC_DEFAULT_NEG_STOP1      1U          /* Default FALL on SP1 (inverting comparator) */
#define TDC_SYNC_MIN_SPEED_M_S          10000000UL  /* 1.0e7 m/s */
#define TDC_SYNC_MAX_SPEED_M_S          300000000UL /* 3.0e8 m/s */
#define TDC_SYNC_MIN_WIDTH_PS           8000UL      /* 8.00 ns (>= 2 ticks) */
#define TDC_SYNC_MAX_WIDTH_PS           10000000UL  /* 10.00 us */
#define TDC_SYNC_MIN_FREQ_HZ            10UL        /* 10 Hz */
#define TDC_SYNC_MAX_FREQ_HZ            200000UL    /* 200 kHz */
#define TDC_SYNC_LEAD_TICKS             24UL        /* 100.00 ns quiet lead-in before rising edge */
#define TDC_SYNC_MIN_LOW_TICKS          48UL        /* >= 200 ns LOW gap in CONT mode */
#define TDC_SYNC_MAX_REPEAT             64U

#define TDC_PULSE_CMD_BUF_LEN           64U
#define TDC_PULSE_CMD_IDLE_MS           35UL        /* Auto-flush command without CR/LF */

typedef enum {
    TDC_CMD_NONE = 0,
    TDC_CMD_MEASURE = 1,        /* 1 / MEAS / START / SINGLE [optional repeat 1..64] */
    TDC_CMD_SELF_TEST = 2,      /* SELF / SELFTEST / INIT */
    TDC_CMD_SET_EDGE = 3,       /* EDGE RISE / EDGE FALL (SP1 polarity) */
    TDC_CMD_SET_RANGE = 4,      /* RANGE 1000 / RANGE 2000 (DIV_CLKHS 1 or 2) */
    TDC_CMD_SET_WIDTH = 5,      /* WIDTH <8..10000>[ns|ps|us] */
    TDC_CMD_SET_SPEED = 6,      /* SPEED <10000000..300000000> (m/s) */
    TDC_CMD_CONT_ON = 7,        /* CONT / CONT ON / CONT <Hz|kHz> (scope threshold helper) */
    TDC_CMD_STOP = 8,           /* 0 / STOP / OFF / CONT OFF */
    TDC_CMD_RESET = 9,          /* RESET / DEFAULT (400 ns, vp=192750648, FALL, <1000 ns) */
    TDC_CMD_STATUS = 10,        /* STAT / STATUS */
    TDC_CMD_HELP = 11,          /* HELP / ? */
    TDC_CMD_CAL_SINGLE = 12,    /* CAL [10m|1000cm] (open cable single-pt cal, default 10 m) */
    TDC_CMD_CAL_PT1 = 13,       /* CALP1 <len> (two-point open cal step 1) */
    TDC_CMD_CAL_PT2 = 14,       /* CALP2 <len> (two-point open cal step 2 -> solves t0 & vp) */
    TDC_CMD_CAL_ZERO = 15,      /* CALZERO (empty BNC port LM393 zero frequency) */
    TDC_CMD_CAL_INFO = 16,      /* CALINFO (dump all calibration & hardware parameters) */
    TDC_CMD_SET_T0 = 17,        /* T0 <val>[ps|ns] (manual TDC path delay offset) */
    TDC_CMD_SET_C0 = 18,        /* C0 <pF/m> (manual unit capacitance) */
    TDC_CMD_SET_RS = 19,        /* RS <ohm> (manual Rs value, default 20.000 ohm) */
    TDC_CMD_SET_RZERO = 20,     /* RZERO <ohm> (manual board+relay short residual resistance) */
    TDC_CMD_READ_ADC = 21,      /* ADC [samples] (read ADC1 PA5 U1 & ADC2 PA7 U2) */
    TDC_CMD_READ_FREQ = 22,     /* FREQ [gate_ms] (measure LM393 square wave on PA15 TIM2) */
    TDC_CMD_RELAY = 23,         /* RELAY [TDC|CAP|RES|RAW k1 k2|POL HIGH|LOW] */
    TDC_CMD_LOAD = 24,          /* LOAD | LOAD BARE | LOAD 0 | LOAD <len> (terminal load detect) */
    TDC_CMD_TEST_CAP = 25,      /* CAP | CAP <1..64> | CAP <10..60>ms | CAP OFF (switch->LM393 & read freq) */
    TDC_CMD_ERR_SYNTAX = -1,
    TDC_CMD_ERR_RANGE = -2
} TdcCmdType;

typedef enum {
    TDC_RELAY_ACT_QUERY = 0,
    TDC_RELAY_ACT_TDC = 1,
    TDC_RELAY_ACT_CAP = 2,
    TDC_RELAY_ACT_RES = 3,
    TDC_RELAY_ACT_RAW = 4,
    TDC_RELAY_ACT_POL = 5
} TdcRelayAction;

typedef struct {
    TdcCmdType type;
    uint16_t repeat_count;      /* Number of individual single pulses (default 1) */
    uint8_t neg_stop1;          /* 0 = rising edge on SP1, 1 = falling edge */
    uint8_t div_clkhs;          /* 1 = <1000 ns (/2), 2 = <2000 ns (/4) */
    uint8_t has_freq;
    uint32_t freq_hz;
    uint32_t width_ps;
    uint32_t speed_m_s;
    uint32_t cal_len_mm;        /* Calibration cable length in mm (default 10000 = 10 m) */
    int64_t  t0_ps;             /* TDC fixed delay offset in ps */
    uint32_t c0_centi_pf_m;      /* Unit capacitance in 0.01 pF/m */
    uint32_t res_mohm;          /* Resistance parameter in mOhm (RS / RZERO) */
    uint16_t gate_ms;           /* Frequency counter gate duration in ms (10..60) */
    uint8_t  adc_samples;       /* ADC averaging sample count (1..64) */
    TdcRelayAction relay_act;
    uint8_t  relay_k1;          /* RAW K1 logical state (0=OFF/NC, 1=ON/NO) */
    uint8_t  relay_k2;          /* RAW K2 logical state (0=OFF/NC, 1=ON/NO) */
    uint8_t  relay_active_high; /* POL polarity (1=HIGH active, 0=LOW active) */
    uint8_t  load_mode;         /* 0=guarded standard, 1=BARE/0 (L=0), 2=explicit cal_len_mm */
    uint8_t  cap_off;           /* 1=CAP OFF / CAP 0 (release relay back to TDC) */
} TdcSyncCmd;

typedef struct {
    uint32_t req_width_ps;
    uint32_t actual_width_ps;
    uint32_t width_ticks;       /* High pulse width ticks (96 @ 400.00 ns) */
    uint32_t ccr1;              /* CH1 rising edge tick (= 24) */
    uint32_t ccr2;              /* CH2 rising edge tick (= 24, 0 skew) */
    uint32_t arr;               /* Common falling edge / OPM stop tick (= 24 + 96 - 1 = 119) */
} TdcOneShotPlan;

typedef struct {
    uint32_t req_width_ps;
    uint32_t req_freq_hz;
    uint32_t actual_width_ps;
    uint32_t actual_period_ns;
    uint32_t actual_freq_hz;
    uint32_t width_ticks;
    uint32_t period_ticks;
    uint32_t ccr1;
    uint32_t ccr2;
    uint32_t arr;
    uint32_t start_cnt;
} TdcContPlan;

typedef struct {
    char buf[TDC_PULSE_CMD_BUF_LEN];
    uint8_t len;
    uint8_t overflow;
    uint8_t skip_lf;
    uint32_t last_rx_ms;
} TdcCmdLine;

typedef struct {
    void *ctx;
    int (*fire_single)(void *ctx, const TdcOneShotPlan *plan);
    int (*start_continuous)(void *ctx, const TdcContPlan *plan);
    int (*stop_continuous)(void *ctx);
    int (*reinit_tdc)(void *ctx, TdcGp22 *dev);
    void (*delay_us)(void *ctx, uint32_t us);
} TdcSyncHw;

typedef struct {
    uint32_t tim_hz;
    uint32_t speed_m_s;         /* Effective propagation speed in m/s */
    int64_t offset_ps;          /* System delay offset in ps (0 before 2-pt cal) */
    uint8_t cont_running;
    uint8_t neg_stop1;          /* Desired SP1 edge: 0 = rising, 1 = falling */
    uint8_t div_clkhs;          /* Desired GP22 DIV_CLKHS: 1 (<1000 ns) or 2 (<2000 ns) */
    TdcOneShotPlan shot_plan;
    TdcContPlan cont_plan;
} TdcSyncCtrl;

typedef struct {
    int rc;                     /* TDC_GP22_OK or negative TdcGp22Status */
    TdcOneShotPlan plan;
    TdcGp22Result tdc;
    uint32_t length_mm;         /* Estimated cable length in mm (0.1 cm resolution) */
} TdcSyncShot;

typedef struct {
    uint16_t total_count;
    uint16_t ok_count;
    int last_err_rc;
    int64_t avg_tof_ps;
    int64_t min_tof_ps;
    int64_t max_tof_ps;
    int64_t span_ps;
    uint32_t avg_length_mm;
    uint32_t min_length_mm;
    uint32_t max_length_mm;
    uint32_t span_length_mm;
} TdcSyncBatchStats;

void tdc_cmd_line_init(TdcCmdLine *line);
int tdc_cmd_line_push_byte(TdcCmdLine *line, uint8_t byte, uint32_t now_ms,
                           char *out_str, uint16_t out_cap);
int tdc_cmd_line_poll_timeout(TdcCmdLine *line, uint32_t now_ms,
                              char *out_str, uint16_t out_cap);

TdcCmdType tdc_sync_parse_cmd(const char *str, TdcSyncCmd *out_cmd);
uint32_t tdc_sync_ps_to_length_mm(int64_t tof_ps, uint32_t speed_m_s, int64_t offset_ps);
int tdc_sync_calc_one_shot_plan(uint32_t width_ps, uint32_t tim_hz,
                                TdcOneShotPlan *out_plan);
int tdc_sync_calc_cont_plan(uint32_t width_ps, uint32_t freq_hz, uint32_t tim_hz,
                            TdcContPlan *out_plan);

int tdc_sync_ctrl_init(TdcSyncCtrl *ctrl, uint32_t tim_hz);
int tdc_sync_apply_setting(TdcSyncCtrl *ctrl, TdcGp22 *dev, const TdcSyncHw *hw,
                           const TdcSyncCmd *cmd);

int tdc_sync_run_single(TdcSyncCtrl *ctrl, TdcGp22 *dev, const TdcSyncHw *hw,
                        TdcSyncShot *out_shot);
int tdc_sync_run_batch(TdcSyncCtrl *ctrl, TdcGp22 *dev, const TdcSyncHw *hw,
                       uint16_t repeat_count,
                       TdcSyncShot *shots_buf, uint16_t shots_cap,
                       TdcSyncBatchStats *out_stats);

#endif
