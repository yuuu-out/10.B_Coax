/* Pure-C synchronous dual-pin continuous pulse planner, UART command parser,
 * and state controller (HAL-independent).
 *
 * Mirrors FPGA pulse_gen.v (5410160 / 7bc4cca) behavior on STM32 TIM5:
 *   Pin 1 : TIM5_CH1 on PH10 (Header P1-31)
 *   Pin 2 : TIM5_CH2 on PH11 (Header P1-32)
 *   Both pins rise and fall together (0-tick skew, idle LOW, 400.00 ns HIGH,
 *   default 1.000 ms period / 1 kHz continuous output upon UART command,
 *   and runt-free pulse completion on STOP).
 */
#ifndef TDC_PULSE_TEST_H
#define TDC_PULSE_TEST_H

#include <stdint.h>

#define TDC_PULSE_TIM_HZ                240000000UL
#define TDC_SYNC_DEFAULT_WIDTH_PS       400000UL    /* 400.00 ns = 96 ticks @ 240 MHz */
#define TDC_SYNC_DEFAULT_FREQ_HZ        1000UL      /* 1.000 kHz = 1.000 ms (240,000 ticks) */
#define TDC_SYNC_MIN_WIDTH_PS           8000UL      /* 8.00 ns (>= 2 ticks) */
#define TDC_SYNC_MAX_WIDTH_PS           10000000UL  /* 10.00 us */
#define TDC_SYNC_MIN_FREQ_HZ            10UL        /* 10 Hz (100 ms period) */
#define TDC_SYNC_MAX_FREQ_HZ            200000UL    /* 200 kHz (5 us period) */
#define TDC_SYNC_LEAD_TICKS             24UL        /* 100 ns quiet lead-in before 1st pulse */
#define TDC_SYNC_MIN_LOW_TICKS          48UL        /* >= 200 ns LOW gap per period */

#define TDC_PULSE_CMD_BUF_LEN           64U
#define TDC_PULSE_CMD_IDLE_MS           35UL        /* Auto-flush command without CR/LF */

typedef enum {
    TDC_SYNC_OK = 0,
    TDC_SYNC_ERR_PARAM = -1,
    TDC_SYNC_ERR_HW = -2
} TdcSyncStatus;

typedef enum {
    TDC_CMD_NONE = 0,
    TDC_CMD_START = 1,          /* 1 / START / ON / RUN [optional freq] */
    TDC_CMD_STOP = 2,           /* 0 / STOP / OFF */
    TDC_CMD_SINGLE = 3,         /* SINGLE / ONCE / SHOT */
    TDC_CMD_SET_FREQ = 4,       /* FREQ <Hz|kHz> */
    TDC_CMD_SET_WIDTH = 5,      /* WIDTH <ns|ps|us> */
    TDC_CMD_RESET = 6,          /* RESET / DEFAULT (400 ns, 1 kHz) */
    TDC_CMD_STATUS = 7,         /* STAT / STATUS */
    TDC_CMD_HELP = 8,           /* HELP / ? */
    TDC_CMD_ERR_SYNTAX = -1,
    TDC_CMD_ERR_RANGE = -2
} TdcCmdType;

typedef struct {
    TdcCmdType type;
    uint8_t has_freq;
    uint8_t has_width;
    uint32_t freq_hz;
    uint32_t width_ps;
} TdcSyncCmd;

typedef struct {
    uint32_t req_width_ps;
    uint32_t req_freq_hz;
    uint32_t actual_width_ps;
    uint32_t actual_period_ns;
    uint32_t actual_freq_hz;
    uint32_t width_ticks;       /* High pulse width ticks (96 @ 400 ns) */
    uint32_t period_ticks;      /* Full period ticks (240000 @ 1 kHz) */
    uint32_t ccr1;              /* CH1 rising edge tick (= period_ticks - width_ticks) */
    uint32_t ccr2;              /* CH2 rising edge tick (= ccr1, 0 skew) */
    uint32_t arr;               /* Common falling edge / wrap tick (= period_ticks - 1) */
    uint32_t start_cnt;         /* Preloaded CNT before enabling CEN (100 ns lead-in) */
} TdcSyncPlan;

typedef struct {
    char buf[TDC_PULSE_CMD_BUF_LEN];
    uint8_t len;
    uint8_t overflow;
    uint8_t skip_lf;
    uint32_t last_rx_ms;
} TdcCmdLine;

typedef struct {
    void *ctx;
    int (*start_continuous)(void *ctx, const TdcSyncPlan *plan);
    int (*stop_continuous)(void *ctx);
    int (*fire_single)(void *ctx, const TdcSyncPlan *plan);
} TdcSyncHw;

typedef struct {
    uint8_t running;
    uint32_t tim_hz;
    TdcSyncPlan plan;
} TdcSyncCtrl;

void tdc_cmd_line_init(TdcCmdLine *line);
int tdc_cmd_line_push_byte(TdcCmdLine *line, uint8_t byte, uint32_t now_ms,
                           char *out_str, uint16_t out_cap);
int tdc_cmd_line_poll_timeout(TdcCmdLine *line, uint32_t now_ms,
                              char *out_str, uint16_t out_cap);

TdcCmdType tdc_sync_parse_cmd(const char *str, TdcSyncCmd *out_cmd);
int tdc_sync_calc_plan(uint32_t width_ps, uint32_t freq_hz, uint32_t tim_hz,
                       TdcSyncPlan *out_plan);

int tdc_sync_ctrl_init(TdcSyncCtrl *ctrl, uint32_t tim_hz);
int tdc_sync_ctrl_apply(TdcSyncCtrl *ctrl, const TdcSyncHw *hw,
                        const TdcSyncCmd *cmd, uint8_t *out_was_already_on);

#endif
