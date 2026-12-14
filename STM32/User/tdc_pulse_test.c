/* Pure-C synchronous dual-pin continuous pulse planner, UART command parser,
 * and state controller (HAL-independent).
 */
#include "tdc_pulse_test.h"
#include <stddef.h>
#include <string.h>

static int is_space_ch(char c)
{
    return (c == ' ' || c == '\t');
}

static char to_lower_ch(char c)
{
    if (c >= 'A' && c <= 'Z') {
        return (char)(c - 'A' + 'a');
    }
    return c;
}

static int match_word_ci(const char **p, const char *word)
{
    const char *s = *p;
    while (*word != '\0') {
        if (to_lower_ch(*s) != to_lower_ch(*word)) {
            return 0;
        }
        ++s;
        ++word;
    }
    if ((to_lower_ch(*s) >= 'a' && to_lower_ch(*s) <= 'z') || *s == '_') {
        return 0;
    }
    *p = s;
    return 1;
}

static void skip_spaces(const char **p)
{
    while (is_space_ch(**p)) {
        ++(*p);
    }
}

static void skip_opt_assign(const char **p)
{
    skip_spaces(p);
    if (**p == '=' || **p == ':') {
        ++(*p);
        skip_spaces(p);
    }
}

static int flush_line_buf(TdcCmdLine *line, char *out_str, uint16_t out_cap)
{
    uint16_t copy_len;

    if (line->overflow) {
        line->len = 0U;
        line->overflow = 0U;
        if (out_str && out_cap > 0U) {
            out_str[0] = '\0';
        }
        return -1;
    }
    if (line->len == 0U) {
        return 0;
    }

    copy_len = line->len;
    if (out_str && out_cap > 0U) {
        if (copy_len >= out_cap) {
            copy_len = (uint16_t)(out_cap - 1U);
        }
        memcpy(out_str, line->buf, copy_len);
        out_str[copy_len] = '\0';
    }
    line->len = 0U;
    return 1;
}

void tdc_cmd_line_init(TdcCmdLine *line)
{
    if (!line) {
        return;
    }
    memset(line, 0, sizeof(*line));
}

int tdc_cmd_line_push_byte(TdcCmdLine *line, uint8_t byte, uint32_t now_ms,
                           char *out_str, uint16_t out_cap)
{
    if (!line) {
        return 0;
    }

    if (byte == (uint8_t)'\n' && line->skip_lf) {
        line->skip_lf = 0U;
        return 0;
    }
    line->skip_lf = 0U;

    if (byte == (uint8_t)'\r' || byte == (uint8_t)'\n') {
        if (byte == (uint8_t)'\r') {
            line->skip_lf = 1U;
        }
        return flush_line_buf(line, out_str, out_cap);
    }

    line->last_rx_ms = now_ms;

    if (byte == 0x08U || byte == 0x7FU) {
        if (!line->overflow && line->len > 0U) {
            line->len--;
        }
        return 0;
    }

    if ((byte >= 0x20U && byte <= 0x7EU) || byte == (uint8_t)'\t') {
        if (!line->overflow) {
            if ((uint16_t)(line->len + 1U) < (uint16_t)sizeof(line->buf)) {
                line->buf[line->len++] = (char)byte;
            } else {
                line->overflow = 1U;
            }
        }
    }
    return 0;
}

int tdc_cmd_line_poll_timeout(TdcCmdLine *line, uint32_t now_ms,
                              char *out_str, uint16_t out_cap)
{
    if (!line || (line->len == 0U && !line->overflow)) {
        return 0;
    }
    if ((uint32_t)(now_ms - line->last_rx_ms) >= TDC_PULSE_CMD_IDLE_MS) {
        line->skip_lf = 0U;
        return flush_line_buf(line, out_str, out_cap);
    }
    return 0;
}

/* Parse unsigned decimal number with up to 6 fractional digits: value = int + frac/frac_div */
static int parse_decimal_num(const char **p, uint64_t *out_int,
                             uint64_t *out_frac, uint64_t *out_div, int *out_neg)
{
    const char *s = *p;
    uint64_t ip = 0ULL;
    uint64_t fp = 0ULL;
    uint64_t fd = 1ULL;
    uint8_t has_digits = 0U;

    *out_neg = 0;
    if (*s == '-') {
        ++s;
        if (*s >= '0' && *s <= '9') {
            *out_neg = 1;
        } else {
            return 0;
        }
    } else if (*s == '+') {
        ++s;
    }

    while (*s >= '0' && *s <= '9') {
        has_digits = 1U;
        if (ip <= 100000000ULL) {
            ip = ip * 10ULL + (uint64_t)(*s - '0');
        }
        ++s;
    }
    if (*s == '.') {
        ++s;
        while (*s >= '0' && *s <= '9') {
            has_digits = 1U;
            if (fd < 1000000ULL) {
                fp = fp * 10ULL + (uint64_t)(*s - '0');
                fd *= 10ULL;
            }
            ++s;
        }
    }
    if (!has_digits) {
        return 0;
    }
    *out_int = ip;
    *out_frac = fp;
    *out_div = fd;
    *p = s;
    return 1;
}

static TdcCmdType parse_freq_arg(const char **p, uint32_t *out_hz)
{
    uint64_t ip = 0ULL, fp = 0ULL, fd = 1ULL;
    uint64_t unit_hz = 1ULL;
    uint64_t total_hz;
    int is_neg = 0;

    if (!parse_decimal_num(p, &ip, &fp, &fd, &is_neg)) {
        return TDC_CMD_ERR_SYNTAX;
    }
    if (is_neg) {
        *out_hz = 0UL;
        return TDC_CMD_ERR_RANGE;
    }
    skip_spaces(p);
    if (match_word_ci(p, "khz")) {
        unit_hz = 1000ULL;
    } else if (match_word_ci(p, "hz")) {
        unit_hz = 1ULL;
    }
    skip_spaces(p);
    if (**p != '\0') {
        return TDC_CMD_ERR_SYNTAX;
    }
    if (ip > 100000000ULL) {
        *out_hz = 0xFFFFFFFFUL;
        return TDC_CMD_ERR_RANGE;
    }
    total_hz = ip * unit_hz + (fp * unit_hz + (fd / 2ULL)) / fd;
    if (total_hz > 0xFFFFFFFFULL) {
        *out_hz = 0xFFFFFFFFUL;
        return TDC_CMD_ERR_RANGE;
    }
    *out_hz = (uint32_t)total_hz;
    if (total_hz < (uint64_t)TDC_SYNC_MIN_FREQ_HZ || total_hz > (uint64_t)TDC_SYNC_MAX_FREQ_HZ) {
        return TDC_CMD_ERR_RANGE;
    }
    return TDC_CMD_SET_FREQ;
}

static TdcCmdType parse_width_arg(const char **p, uint32_t *out_ps)
{
    uint64_t ip = 0ULL, fp = 0ULL, fd = 1ULL;
    uint64_t unit_ps = 1000ULL; /* Default unit: ns */
    uint64_t total_ps;
    int is_neg = 0;

    if (!parse_decimal_num(p, &ip, &fp, &fd, &is_neg)) {
        return TDC_CMD_ERR_SYNTAX;
    }
    if (is_neg) {
        *out_ps = 0UL;
        return TDC_CMD_ERR_RANGE;
    }
    skip_spaces(p);
    if (match_word_ci(p, "ps")) {
        unit_ps = 1ULL;
    } else if (match_word_ci(p, "ns")) {
        unit_ps = 1000ULL;
    } else if (match_word_ci(p, "us")) {
        unit_ps = 1000000ULL;
    }
    skip_spaces(p);
    if (**p != '\0') {
        return TDC_CMD_ERR_SYNTAX;
    }
    if (ip > 100000000ULL) {
        *out_ps = 0xFFFFFFFFUL;
        return TDC_CMD_ERR_RANGE;
    }
    total_ps = ip * unit_ps + (fp * unit_ps + (fd / 2ULL)) / fd;
    if (total_ps > 0xFFFFFFFFULL) {
        *out_ps = 0xFFFFFFFFUL;
        return TDC_CMD_ERR_RANGE;
    }
    *out_ps = (uint32_t)total_ps;
    if (total_ps < (uint64_t)TDC_SYNC_MIN_WIDTH_PS || total_ps > (uint64_t)TDC_SYNC_MAX_WIDTH_PS) {
        return TDC_CMD_ERR_RANGE;
    }
    return TDC_CMD_SET_WIDTH;
}

TdcCmdType tdc_sync_parse_cmd(const char *str, TdcSyncCmd *out_cmd)
{
    const char *p;

    if (!out_cmd) {
        return TDC_CMD_ERR_SYNTAX;
    }
    memset(out_cmd, 0, sizeof(*out_cmd));
    out_cmd->type = TDC_CMD_NONE;

    if (!str) {
        return TDC_CMD_NONE;
    }

    p = str;
    skip_spaces(&p);
    if (*p == '\0') {
        return TDC_CMD_NONE;
    }

    /* Single-digit 1 (START) and 0 (STOP) shortcuts */
    if (*p == '1') {
        const char *q = p + 1;
        skip_spaces(&q);
        if (*q == '\0') {
            out_cmd->type = TDC_CMD_START;
            return TDC_CMD_START;
        }
    }
    if (*p == '0') {
        const char *q = p + 1;
        skip_spaces(&q);
        if (*q == '\0') {
            out_cmd->type = TDC_CMD_STOP;
            return TDC_CMD_STOP;
        }
    }

    /* Help */
    if (*p == '?') {
        ++p;
        skip_spaces(&p);
        if (*p == '\0') {
            out_cmd->type = TDC_CMD_HELP;
            return TDC_CMD_HELP;
        }
        out_cmd->type = TDC_CMD_ERR_SYNTAX;
        return TDC_CMD_ERR_SYNTAX;
    }
    if (match_word_ci(&p, "help")) {
        skip_spaces(&p);
        out_cmd->type = (*p == '\0') ? TDC_CMD_HELP : TDC_CMD_ERR_SYNTAX;
        return out_cmd->type;
    }

    /* Status */
    if (match_word_ci(&p, "stat") || match_word_ci(&p, "status")) {
        skip_spaces(&p);
        out_cmd->type = (*p == '\0') ? TDC_CMD_STATUS : TDC_CMD_ERR_SYNTAX;
        return out_cmd->type;
    }

    /* Stop */
    if (match_word_ci(&p, "stop") || match_word_ci(&p, "off")) {
        skip_spaces(&p);
        out_cmd->type = (*p == '\0') ? TDC_CMD_STOP : TDC_CMD_ERR_SYNTAX;
        return out_cmd->type;
    }

    /* Start (with optional frequency, e.g. "START", "ON", "START 10kHz") */
    if (match_word_ci(&p, "start") || match_word_ci(&p, "on") ||
        match_word_ci(&p, "run") || match_word_ci(&p, "cont") ||
        match_word_ci(&p, "go")) {
        skip_spaces(&p);
        if (*p == '\0') {
            out_cmd->type = TDC_CMD_START;
            return TDC_CMD_START;
        }
        {
            TdcCmdType ft = parse_freq_arg(&p, &out_cmd->freq_hz);
            if (ft != TDC_CMD_SET_FREQ) {
                out_cmd->type = ft;
                return ft;
            }
            out_cmd->has_freq = 1U;
            out_cmd->type = TDC_CMD_START;
            return TDC_CMD_START;
        }
    }

    /* Single synchronous 400 ns pulse */
    if (match_word_ci(&p, "single") || match_word_ci(&p, "once") ||
        match_word_ci(&p, "shot")) {
        skip_spaces(&p);
        out_cmd->type = (*p == '\0') ? TDC_CMD_SINGLE : TDC_CMD_ERR_SYNTAX;
        return out_cmd->type;
    }

    /* Reset parameters to FPGA default (400 ns, 1 kHz) */
    if (match_word_ci(&p, "reset") || match_word_ci(&p, "default")) {
        skip_spaces(&p);
        out_cmd->type = (*p == '\0') ? TDC_CMD_RESET : TDC_CMD_ERR_SYNTAX;
        return out_cmd->type;
    }

    /* Explicit frequency tuning: FREQ 1000 / FREQ 10kHz */
    if (match_word_ci(&p, "freq") || match_word_ci(&p, "f")) {
        TdcCmdType ft;
        skip_opt_assign(&p);
        ft = parse_freq_arg(&p, &out_cmd->freq_hz);
        if (ft == TDC_CMD_SET_FREQ) {
            out_cmd->has_freq = 1U;
        }
        out_cmd->type = ft;
        return ft;
    }

    /* Explicit width tuning: WIDTH 400 / WIDTH 400ns */
    if (match_word_ci(&p, "width") || match_word_ci(&p, "w")) {
        TdcCmdType wt;
        skip_opt_assign(&p);
        wt = parse_width_arg(&p, &out_cmd->width_ps);
        if (wt == TDC_CMD_SET_WIDTH) {
            out_cmd->has_width = 1U;
        }
        out_cmd->type = wt;
        return wt;
    }

    out_cmd->type = TDC_CMD_ERR_SYNTAX;
    return TDC_CMD_ERR_SYNTAX;
}

int tdc_sync_calc_plan(uint32_t width_ps, uint32_t freq_hz, uint32_t tim_hz,
                       TdcSyncPlan *out_plan)
{
    uint32_t width_ticks;
    uint32_t period_ticks;
    uint64_t period_ticks_u64;

    if (!out_plan || tim_hz < 1000000UL ||
        width_ps < TDC_SYNC_MIN_WIDTH_PS || width_ps > TDC_SYNC_MAX_WIDTH_PS ||
        freq_hz < TDC_SYNC_MIN_FREQ_HZ || freq_hz > TDC_SYNC_MAX_FREQ_HZ) {
        return TDC_SYNC_ERR_PARAM;
    }

    width_ticks = (uint32_t)(((uint64_t)width_ps * (uint64_t)tim_hz + 500000000000ULL) / 1000000000000ULL);
    if (width_ticks < 1UL) {
        width_ticks = 1UL;
    }

    period_ticks_u64 = ((uint64_t)tim_hz + (uint64_t)(freq_hz / 2UL)) / (uint64_t)freq_hz;
    if (period_ticks_u64 > 0xFFFFFFFFULL) {
        return TDC_SYNC_ERR_PARAM;
    }
    period_ticks = (uint32_t)period_ticks_u64;

    /* Require >= 200 ns LOW gap per period so output is strictly pulsed and stoppable cleanly */
    if (period_ticks < width_ticks + TDC_SYNC_MIN_LOW_TICKS) {
        return TDC_SYNC_ERR_PARAM;
    }

    out_plan->req_width_ps = width_ps;
    out_plan->req_freq_hz = freq_hz;
    out_plan->width_ticks = width_ticks;
    out_plan->period_ticks = period_ticks;
    out_plan->actual_width_ps = (uint32_t)(((uint64_t)width_ticks * 1000000000000ULL +
                                            (uint64_t)(tim_hz / 2UL)) / (uint64_t)tim_hz);
    out_plan->actual_period_ns = (uint32_t)(((uint64_t)period_ticks * 1000000000ULL +
                                             (uint64_t)(tim_hz / 2UL)) / (uint64_t)tim_hz);
    out_plan->actual_freq_hz = (uint32_t)(((uint64_t)tim_hz +
                                           (uint64_t)(period_ticks / 2UL)) / (uint64_t)period_ticks);
    out_plan->ccr1 = period_ticks - width_ticks;
    out_plan->ccr2 = period_ticks - width_ticks; /* Identical to CCR1 -> 0 skew */
    out_plan->arr = period_ticks - 1UL;
    out_plan->start_cnt = (out_plan->ccr1 > TDC_SYNC_LEAD_TICKS)
                        ? (out_plan->ccr1 - TDC_SYNC_LEAD_TICKS)
                        : 0UL;
    return TDC_SYNC_OK;
}

int tdc_sync_ctrl_init(TdcSyncCtrl *ctrl, uint32_t tim_hz)
{
    if (!ctrl || tim_hz < 1000000UL) {
        return TDC_SYNC_ERR_PARAM;
    }
    memset(ctrl, 0, sizeof(*ctrl));
    ctrl->tim_hz = tim_hz;
    ctrl->running = 0U;
    return tdc_sync_calc_plan(TDC_SYNC_DEFAULT_WIDTH_PS, TDC_SYNC_DEFAULT_FREQ_HZ,
                              tim_hz, &ctrl->plan);
}

int tdc_sync_ctrl_apply(TdcSyncCtrl *ctrl, const TdcSyncHw *hw,
                        const TdcSyncCmd *cmd, uint8_t *out_was_already_on)
{
    TdcSyncPlan next_plan;
    uint32_t target_width_ps;
    uint32_t target_freq_hz;
    int rc;

    if (out_was_already_on) {
        *out_was_already_on = 0U;
    }
    if (!ctrl || !hw || !cmd ||
        !hw->start_continuous || !hw->stop_continuous || !hw->fire_single) {
        return TDC_SYNC_ERR_PARAM;
    }

    if (cmd->type == TDC_CMD_STOP) {
        rc = hw->stop_continuous(hw->ctx);
        ctrl->running = 0U;
        return (rc == 0) ? TDC_SYNC_OK : TDC_SYNC_ERR_HW;
    }

    if (cmd->type == TDC_CMD_SINGLE) {
        if (ctrl->running) {
            if (hw->stop_continuous(hw->ctx) != 0) {
                ctrl->running = 0U;
                return TDC_SYNC_ERR_HW;
            }
            ctrl->running = 0U;
        }
        rc = hw->fire_single(hw->ctx, &ctrl->plan);
        return (rc == 0) ? TDC_SYNC_OK : TDC_SYNC_ERR_HW;
    }

    if (cmd->type == TDC_CMD_START) {
        target_width_ps = ctrl->plan.req_width_ps;
        target_freq_hz = cmd->has_freq ? cmd->freq_hz : ctrl->plan.req_freq_hz;

        rc = tdc_sync_calc_plan(target_width_ps, target_freq_hz, ctrl->tim_hz, &next_plan);
        if (rc != TDC_SYNC_OK) {
            return rc;
        }

        /* Idempotent START when already running with identical timer registers */
        if (ctrl->running &&
            next_plan.ccr1 == ctrl->plan.ccr1 &&
            next_plan.arr == ctrl->plan.arr) {
            ctrl->plan = next_plan;
            if (out_was_already_on) {
                *out_was_already_on = 1U;
            }
            return TDC_SYNC_OK;
        }

        if (ctrl->running) {
            if (hw->stop_continuous(hw->ctx) != 0) {
                ctrl->running = 0U;
                return TDC_SYNC_ERR_HW;
            }
            ctrl->running = 0U;
        }

        rc = hw->start_continuous(hw->ctx, &next_plan);
        if (rc != 0) {
            return TDC_SYNC_ERR_HW;
        }
        ctrl->plan = next_plan;
        ctrl->running = 1U;
        return TDC_SYNC_OK;
    }

    if (cmd->type == TDC_CMD_SET_FREQ ||
        cmd->type == TDC_CMD_SET_WIDTH ||
        cmd->type == TDC_CMD_RESET) {
        if (cmd->type == TDC_CMD_RESET) {
            target_width_ps = TDC_SYNC_DEFAULT_WIDTH_PS;
            target_freq_hz = TDC_SYNC_DEFAULT_FREQ_HZ;
        } else {
            target_width_ps = cmd->has_width ? cmd->width_ps : ctrl->plan.req_width_ps;
            target_freq_hz = cmd->has_freq ? cmd->freq_hz : ctrl->plan.req_freq_hz;
        }

        rc = tdc_sync_calc_plan(target_width_ps, target_freq_hz, ctrl->tim_hz, &next_plan);
        if (rc != TDC_SYNC_OK) {
            return rc;
        }

        if (ctrl->running) {
            if (next_plan.ccr1 != ctrl->plan.ccr1 || next_plan.arr != ctrl->plan.arr) {
                if (hw->stop_continuous(hw->ctx) != 0) {
                    ctrl->running = 0U;
                    return TDC_SYNC_ERR_HW;
                }
                if (hw->start_continuous(hw->ctx, &next_plan) != 0) {
                    ctrl->running = 0U;
                    return TDC_SYNC_ERR_HW;
                }
            }
        }
        ctrl->plan = next_plan;
        return TDC_SYNC_OK;
    }

    return TDC_SYNC_OK;
}
