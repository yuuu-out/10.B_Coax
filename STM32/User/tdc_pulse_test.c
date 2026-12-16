/* Pure-C synchronous dual-pin single-pulse (400 ns) TDR planner, UART command
 * parser, and TDC-GP22 closed-loop measurement runner (HAL-independent).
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
        if (ip <= 1000000000ULL) {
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

static TdcCmdType parse_opt_repeat(const char **p, uint16_t *out_rep)
{
    uint32_t rep = 0UL;
    uint8_t has_digits = 0U;

    skip_spaces(p);
    if (**p == '\0') {
        *out_rep = 1U;
        return TDC_CMD_MEASURE;
    }
    if (**p == ',') {
        ++(*p);
        skip_spaces(p);
    }
    if (**p == '-') {
        ++(*p);
        if (**p >= '0' && **p <= '9') {
            return TDC_CMD_ERR_RANGE;
        }
        return TDC_CMD_ERR_SYNTAX;
    }
    if (to_lower_ch(**p) == 'x') {
        ++(*p);
        skip_spaces(p);
    } else if (match_word_ci(p, "n")) {
        skip_opt_assign(p);
    }

    while (**p >= '0' && **p <= '9') {
        has_digits = 1U;
        if (rep <= 10000UL) {
            rep = rep * 10UL + (uint32_t)(**p - '0');
        }
        ++(*p);
    }
    skip_spaces(p);
    if (!has_digits || **p != '\0') {
        return TDC_CMD_ERR_SYNTAX;
    }
    if (rep < 1UL || rep > (uint32_t)TDC_SYNC_MAX_REPEAT) {
        return TDC_CMD_ERR_RANGE;
    }
    *out_rep = (uint16_t)rep;
    return TDC_CMD_MEASURE;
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
    return TDC_CMD_CONT_ON;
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

static TdcCmdType parse_speed_arg(const char **p, uint32_t *out_speed)
{
    uint64_t ip = 0ULL, fp = 0ULL, fd = 1ULL;
    uint64_t scale = 1ULL;
    uint64_t total_m_s;
    int is_neg = 0;

    if (!parse_decimal_num(p, &ip, &fp, &fd, &is_neg)) {
        return TDC_CMD_ERR_SYNTAX;
    }
    if (is_neg) {
        *out_speed = 0UL;
        return TDC_CMD_ERR_RANGE;
    }
    /* Support scientific shorthand like 1.9275e8 or full integer 192750648 */
    if (to_lower_ch(**p) == 'e') {
        uint32_t exp_val = 0UL;
        uint8_t exp_digits = 0U;
        ++(*p);
        if (**p == '+') {
            ++(*p);
        }
        while (**p >= '0' && **p <= '9') {
            exp_digits = 1U;
            if (exp_val < 20UL) {
                exp_val = exp_val * 10UL + (uint32_t)(**p - '0');
            }
            ++(*p);
        }
        if (!exp_digits || exp_val > 9UL) {
            return exp_digits ? TDC_CMD_ERR_RANGE : TDC_CMD_ERR_SYNTAX;
        }
        while (exp_val > 0UL) {
            scale *= 10ULL;
            exp_val--;
        }
    }
    skip_spaces(p);
    if (**p != '\0') {
        return TDC_CMD_ERR_SYNTAX;
    }
    if (ip > 1000000000ULL) {
        *out_speed = 0xFFFFFFFFUL;
        return TDC_CMD_ERR_RANGE;
    }
    total_m_s = ip * scale + (fp * scale + (fd / 2ULL)) / fd;
    if (total_m_s < (uint64_t)TDC_SYNC_MIN_SPEED_M_S || total_m_s > (uint64_t)TDC_SYNC_MAX_SPEED_M_S) {
        *out_speed = (total_m_s > 0xFFFFFFFFULL) ? 0xFFFFFFFFUL : (uint32_t)total_m_s;
        return TDC_CMD_ERR_RANGE;
    }
    *out_speed = (uint32_t)total_m_s;
    return TDC_CMD_SET_SPEED;
}

TdcCmdType tdc_sync_parse_cmd(const char *str, TdcSyncCmd *out_cmd)
{
    const char *p;

    if (!out_cmd) {
        return TDC_CMD_ERR_SYNTAX;
    }
    memset(out_cmd, 0, sizeof(*out_cmd));
    out_cmd->type = TDC_CMD_NONE;
    out_cmd->repeat_count = 1U;
    out_cmd->div_clkhs = 1U;

    if (!str) {
        return TDC_CMD_NONE;
    }

    p = str;
    skip_spaces(&p);
    if (*p == '\0') {
        return TDC_CMD_NONE;
    }

    /* "1" (single shot) or "1 10" / "1,10" / "1 x10" (batch of single shots) */
    if (*p == '1' && (p[1] == '\0' || is_space_ch(p[1]) || p[1] == ',')) {
        ++p;
        out_cmd->type = parse_opt_repeat(&p, &out_cmd->repeat_count);
        return out_cmd->type;
    }

    /* "0" -> STOP any active continuous wave */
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
        out_cmd->type = (*p == '\0') ? TDC_CMD_HELP : TDC_CMD_ERR_SYNTAX;
        return out_cmd->type;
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

    /* SPI2 self-test */
    if (match_word_ci(&p, "self") || match_word_ci(&p, "selftest") ||
        match_word_ci(&p, "init")) {
        skip_spaces(&p);
        out_cmd->type = (*p == '\0') ? TDC_CMD_SELF_TEST : TDC_CMD_ERR_SYNTAX;
        return out_cmd->type;
    }

    /* Stop */
    if (match_word_ci(&p, "stop") || match_word_ci(&p, "off")) {
        skip_spaces(&p);
        out_cmd->type = (*p == '\0') ? TDC_CMD_STOP : TDC_CMD_ERR_SYNTAX;
        return out_cmd->type;
    }

    /* Single-pulse TDC measurement keywords */
    if (match_word_ci(&p, "meas") || match_word_ci(&p, "m") ||
        match_word_ci(&p, "tdc") || match_word_ci(&p, "start") ||
        match_word_ci(&p, "run") || match_word_ci(&p, "go") ||
        match_word_ci(&p, "single") || match_word_ci(&p, "shot") ||
        match_word_ci(&p, "once")) {
        out_cmd->type = parse_opt_repeat(&p, &out_cmd->repeat_count);
        return out_cmd->type;
    }

    /* SP1 comparator edge polarity: EDGE RISE / EDGE FALL */
    if (match_word_ci(&p, "edge")) {
        skip_opt_assign(&p);
        if (match_word_ci(&p, "rise") || match_word_ci(&p, "rising") ||
            match_word_ci(&p, "pos") || (*p == '0' && (p[1] == '\0' || is_space_ch(p[1])))) {
            if (*p == '0') {
                ++p;
            }
            skip_spaces(&p);
            if (*p == '\0') {
                out_cmd->neg_stop1 = 0U;
                out_cmd->type = TDC_CMD_SET_EDGE;
                return TDC_CMD_SET_EDGE;
            }
        } else if (match_word_ci(&p, "fall") || match_word_ci(&p, "falling") ||
                   match_word_ci(&p, "neg") || (*p == '1' && (p[1] == '\0' || is_space_ch(p[1])))) {
            if (*p == '1') {
                ++p;
            }
            skip_spaces(&p);
            if (*p == '\0') {
                out_cmd->neg_stop1 = 1U;
                out_cmd->type = TDC_CMD_SET_EDGE;
                return TDC_CMD_SET_EDGE;
            }
        }
        out_cmd->type = TDC_CMD_ERR_SYNTAX;
        return TDC_CMD_ERR_SYNTAX;
    }

    /* TDC max range: RANGE 1000 or RANGE 2000 */
    if (match_word_ci(&p, "range")) {
        uint64_t ip = 0ULL, fp = 0ULL, fd = 1ULL;
        int is_neg = 0;
        skip_opt_assign(&p);
        if (!parse_decimal_num(&p, &ip, &fp, &fd, &is_neg) || is_neg || fp != 0ULL) {
            out_cmd->type = TDC_CMD_ERR_SYNTAX;
            return TDC_CMD_ERR_SYNTAX;
        }
        skip_spaces(&p);
        (void)match_word_ci(&p, "ns");
        skip_spaces(&p);
        if (*p != '\0') {
            out_cmd->type = TDC_CMD_ERR_SYNTAX;
            return TDC_CMD_ERR_SYNTAX;
        }
        if (ip == 1000ULL) {
            out_cmd->div_clkhs = 1U;
            out_cmd->type = TDC_CMD_SET_RANGE;
            return TDC_CMD_SET_RANGE;
        }
        if (ip == 2000ULL) {
            out_cmd->div_clkhs = 2U;
            out_cmd->type = TDC_CMD_SET_RANGE;
            return TDC_CMD_SET_RANGE;
        }
        out_cmd->type = TDC_CMD_ERR_RANGE;
        return TDC_CMD_ERR_RANGE;
    }

    /* Optional pulse width adjustment: WIDTH 400 / WIDTH 400ns */
    if (match_word_ci(&p, "width") || match_word_ci(&p, "w")) {
        skip_opt_assign(&p);
        out_cmd->type = parse_width_arg(&p, &out_cmd->width_ps);
        return out_cmd->type;
    }

    /* Optional wave speed override: SPEED 192750648 / VP=1.9275e8 */
    if (match_word_ci(&p, "speed") || match_word_ci(&p, "vp")) {
        skip_opt_assign(&p);
        out_cmd->type = parse_speed_arg(&p, &out_cmd->speed_m_s);
        return out_cmd->type;
    }

    /* Optional continuous wave mode for oscilloscope / Vref tuning */
    if (match_word_ci(&p, "cont")) {
        skip_opt_assign(&p);
        if (*p == '\0' || match_word_ci(&p, "on")) {
            skip_spaces(&p);
            if (*p == '\0') {
                out_cmd->type = TDC_CMD_CONT_ON;
                return TDC_CMD_CONT_ON;
            }
            out_cmd->type = parse_freq_arg(&p, &out_cmd->freq_hz);
            if (out_cmd->type == TDC_CMD_CONT_ON) {
                out_cmd->has_freq = 1U;
            }
            return out_cmd->type;
        }
        if (match_word_ci(&p, "off") || match_word_ci(&p, "stop")) {
            skip_spaces(&p);
            out_cmd->type = (*p == '\0') ? TDC_CMD_STOP : TDC_CMD_ERR_SYNTAX;
            return out_cmd->type;
        }
        if (*p == '1' && (p[1] == '\0' || is_space_ch(p[1]))) {
            ++p;
            skip_spaces(&p);
            if (*p == '\0') {
                out_cmd->type = TDC_CMD_CONT_ON;
                return TDC_CMD_CONT_ON;
            }
        }
        if (*p == '0' && (p[1] == '\0' || is_space_ch(p[1]))) {
            ++p;
            skip_spaces(&p);
            if (*p == '\0') {
                out_cmd->type = TDC_CMD_STOP;
                return TDC_CMD_STOP;
            }
        }
        out_cmd->type = parse_freq_arg(&p, &out_cmd->freq_hz);
        if (out_cmd->type == TDC_CMD_CONT_ON) {
            out_cmd->has_freq = 1U;
        }
        return out_cmd->type;
    }

    /* Reset to defaults */
    if (match_word_ci(&p, "reset") || match_word_ci(&p, "default")) {
        skip_spaces(&p);
        out_cmd->type = (*p == '\0') ? TDC_CMD_RESET : TDC_CMD_ERR_SYNTAX;
        return out_cmd->type;
    }

    out_cmd->type = TDC_CMD_ERR_SYNTAX;
    return TDC_CMD_ERR_SYNTAX;
}

uint32_t tdc_sync_ps_to_length_mm(int64_t tof_ps, uint32_t speed_m_s, int64_t offset_ps)
{
    uint64_t net_ps;
    if (tof_ps <= offset_ps || speed_m_s == 0UL) {
        return 0UL;
    }
    net_ps = (uint64_t)(tof_ps - offset_ps);
    /* Round-trip L = vp * (t - t0) / 2; mm = ps * (m/s) / (2 * 10^9) */
    return (uint32_t)((net_ps * (uint64_t)speed_m_s + 1000000000ULL) / 2000000000ULL);
}

int tdc_sync_calc_one_shot_plan(uint32_t width_ps, uint32_t tim_hz,
                                TdcOneShotPlan *out_plan)
{
    uint32_t width_ticks;

    if (!out_plan || tim_hz < 1000000UL ||
        width_ps < TDC_SYNC_MIN_WIDTH_PS || width_ps > TDC_SYNC_MAX_WIDTH_PS) {
        return TDC_GP22_ERR_PARAM;
    }

    width_ticks = (uint32_t)(((uint64_t)width_ps * (uint64_t)tim_hz + 500000000000ULL) / 1000000000000ULL);
    if (width_ticks < 1UL) {
        width_ticks = 1UL;
    }

    out_plan->req_width_ps = width_ps;
    out_plan->width_ticks = width_ticks;
    out_plan->actual_width_ps = (uint32_t)(((uint64_t)width_ticks * 1000000000000ULL +
                                            (uint64_t)(tim_hz / 2UL)) / (uint64_t)tim_hz);
    out_plan->ccr1 = TDC_SYNC_LEAD_TICKS;
    out_plan->ccr2 = TDC_SYNC_LEAD_TICKS; /* Identical to CCR1 -> 0 skew */
    out_plan->arr = TDC_SYNC_LEAD_TICKS + width_ticks - 1UL;
    return TDC_GP22_OK;
}

int tdc_sync_calc_cont_plan(uint32_t width_ps, uint32_t freq_hz, uint32_t tim_hz,
                            TdcContPlan *out_plan)
{
    uint32_t width_ticks;
    uint32_t period_ticks;
    uint64_t period_ticks_u64;

    if (!out_plan || tim_hz < 1000000UL ||
        width_ps < TDC_SYNC_MIN_WIDTH_PS || width_ps > TDC_SYNC_MAX_WIDTH_PS ||
        freq_hz < TDC_SYNC_MIN_FREQ_HZ || freq_hz > TDC_SYNC_MAX_FREQ_HZ) {
        return TDC_GP22_ERR_PARAM;
    }

    width_ticks = (uint32_t)(((uint64_t)width_ps * (uint64_t)tim_hz + 500000000000ULL) / 1000000000000ULL);
    if (width_ticks < 1UL) {
        width_ticks = 1UL;
    }

    period_ticks_u64 = ((uint64_t)tim_hz + (uint64_t)(freq_hz / 2UL)) / (uint64_t)freq_hz;
    if (period_ticks_u64 > 0xFFFFFFFFULL) {
        return TDC_GP22_ERR_PARAM;
    }
    period_ticks = (uint32_t)period_ticks_u64;
    if (period_ticks < width_ticks + TDC_SYNC_MIN_LOW_TICKS) {
        return TDC_GP22_ERR_PARAM;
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
    out_plan->ccr2 = period_ticks - width_ticks;
    out_plan->arr = period_ticks - 1UL;
    out_plan->start_cnt = (out_plan->ccr1 > TDC_SYNC_LEAD_TICKS)
                        ? (out_plan->ccr1 - TDC_SYNC_LEAD_TICKS)
                        : 0UL;
    return TDC_GP22_OK;
}

static int sync_gp22_reg0(const TdcSyncCtrl *ctrl, TdcGp22 *dev)
{
    uint8_t prev_neg;
    uint8_t prev_div;
    int rc;

    if (!dev || !dev->initialized) {
        return TDC_GP22_OK;
    }
    if (dev->cfg.neg_stop1 == ctrl->neg_stop1 &&
        dev->cfg.div_clkhs == ctrl->div_clkhs) {
        return TDC_GP22_OK;
    }

    prev_neg = dev->cfg.neg_stop1;
    prev_div = dev->cfg.div_clkhs;
    dev->cfg.neg_stop1 = ctrl->neg_stop1;
    dev->cfg.div_clkhs = ctrl->div_clkhs;

    rc = tdc_gp22_build_regs(&dev->cfg, dev->regs);
    if (rc != TDC_GP22_OK) {
        dev->cfg.neg_stop1 = prev_neg;
        dev->cfg.div_clkhs = prev_div;
        (void)tdc_gp22_build_regs(&dev->cfg, dev->regs);
        return rc;
    }
    rc = tdc_gp22_write_reg(dev, 0U, dev->regs[0]);
    if (rc != TDC_GP22_OK) {
        dev->cfg.neg_stop1 = prev_neg;
        dev->cfg.div_clkhs = prev_div;
        (void)tdc_gp22_build_regs(&dev->cfg, dev->regs);
        return rc;
    }
    return TDC_GP22_OK;
}

int tdc_sync_ctrl_init(TdcSyncCtrl *ctrl, uint32_t tim_hz)
{
    int rc;

    if (!ctrl || tim_hz < 1000000UL) {
        return TDC_GP22_ERR_PARAM;
    }
    memset(ctrl, 0, sizeof(*ctrl));
    ctrl->tim_hz = tim_hz;
    ctrl->speed_m_s = TDC_SYNC_DEFAULT_SPEED_M_S;
    ctrl->offset_ps = TDC_SYNC_DEFAULT_OFFSET_PS;
    ctrl->cont_running = 0U;
    ctrl->neg_stop1 = TDC_SYNC_DEFAULT_NEG_STOP1;
    ctrl->div_clkhs = 1U;

    rc = tdc_sync_calc_one_shot_plan(TDC_SYNC_DEFAULT_WIDTH_PS, tim_hz, &ctrl->shot_plan);
    if (rc != TDC_GP22_OK) {
        return rc;
    }
    return tdc_sync_calc_cont_plan(TDC_SYNC_DEFAULT_WIDTH_PS, TDC_SYNC_DEFAULT_FREQ_HZ,
                                   tim_hz, &ctrl->cont_plan);
}

int tdc_sync_apply_setting(TdcSyncCtrl *ctrl, TdcGp22 *dev, const TdcSyncHw *hw,
                           const TdcSyncCmd *cmd)
{
    TdcOneShotPlan next_shot;
    TdcContPlan next_cont;
    uint32_t target_w;
    uint32_t target_f;
    int rc;

    if (!ctrl || !hw || !cmd) {
        return TDC_GP22_ERR_PARAM;
    }

    if (cmd->type == TDC_CMD_STOP) {
        if (hw->stop_continuous && hw->stop_continuous(hw->ctx) != 0) {
            ctrl->cont_running = 0U;
            return TDC_GP22_ERR_SPI;
        }
        ctrl->cont_running = 0U;
        return TDC_GP22_OK;
    }

    if (cmd->type == TDC_CMD_SET_SPEED) {
        if (cmd->speed_m_s < TDC_SYNC_MIN_SPEED_M_S || cmd->speed_m_s > TDC_SYNC_MAX_SPEED_M_S) {
            return TDC_GP22_ERR_PARAM;
        }
        ctrl->speed_m_s = cmd->speed_m_s;
        return TDC_GP22_OK;
    }

    if (cmd->type == TDC_CMD_CONT_ON) {
        if (!hw->start_continuous || !hw->stop_continuous) {
            return TDC_GP22_ERR_PARAM;
        }
        target_w = ctrl->shot_plan.req_width_ps;
        target_f = cmd->has_freq ? cmd->freq_hz : ctrl->cont_plan.req_freq_hz;
        rc = tdc_sync_calc_cont_plan(target_w, target_f, ctrl->tim_hz, &next_cont);
        if (rc != TDC_GP22_OK) {
            return rc;
        }
        if (dev && dev->bus.set_en_start) {
            dev->bus.set_en_start(dev->bus.ctx, 0U);
        }
        if (ctrl->cont_running) {
            if (next_cont.ccr1 == ctrl->cont_plan.ccr1 && next_cont.arr == ctrl->cont_plan.arr) {
                ctrl->cont_plan = next_cont;
                return TDC_GP22_OK;
            }
            if (hw->stop_continuous(hw->ctx) != 0) {
                ctrl->cont_running = 0U;
                return TDC_GP22_ERR_SPI;
            }
            ctrl->cont_running = 0U;
        }
        if (hw->start_continuous(hw->ctx, &next_cont) != 0) {
            return TDC_GP22_ERR_SPI;
        }
        ctrl->cont_plan = next_cont;
        ctrl->cont_running = 1U;
        return TDC_GP22_OK;
    }

    if (cmd->type == TDC_CMD_SET_EDGE) {
        ctrl->neg_stop1 = cmd->neg_stop1 ? 1U : 0U;
        return sync_gp22_reg0(ctrl, dev);
    }

    if (cmd->type == TDC_CMD_SET_RANGE) {
        ctrl->div_clkhs = (cmd->div_clkhs == 2U) ? 2U : 1U;
        return sync_gp22_reg0(ctrl, dev);
    }

    if (cmd->type == TDC_CMD_SET_WIDTH || cmd->type == TDC_CMD_RESET) {
        if (cmd->type == TDC_CMD_RESET) {
            target_w = TDC_SYNC_DEFAULT_WIDTH_PS;
            target_f = TDC_SYNC_DEFAULT_FREQ_HZ;
        } else {
            target_w = cmd->width_ps;
            target_f = ctrl->cont_plan.req_freq_hz;
        }
        rc = tdc_sync_calc_one_shot_plan(target_w, ctrl->tim_hz, &next_shot);
        if (rc != TDC_GP22_OK) {
            return rc;
        }
        rc = tdc_sync_calc_cont_plan(target_w, target_f, ctrl->tim_hz, &next_cont);
        if (rc != TDC_GP22_OK) {
            return rc;
        }
        if (cmd->type == TDC_CMD_RESET) {
            ctrl->speed_m_s = TDC_SYNC_DEFAULT_SPEED_M_S;
            ctrl->offset_ps = TDC_SYNC_DEFAULT_OFFSET_PS;
            ctrl->neg_stop1 = TDC_SYNC_DEFAULT_NEG_STOP1;
            ctrl->div_clkhs = 1U;
            rc = sync_gp22_reg0(ctrl, dev);
            if (rc != TDC_GP22_OK) {
                return rc;
            }
        }
        if (ctrl->cont_running && hw->stop_continuous && hw->start_continuous) {
            if (hw->stop_continuous(hw->ctx) != 0 ||
                hw->start_continuous(hw->ctx, &next_cont) != 0) {
                ctrl->cont_running = 0U;
                return TDC_GP22_ERR_SPI;
            }
        }
        ctrl->shot_plan = next_shot;
        ctrl->cont_plan = next_cont;
        return TDC_GP22_OK;
    }

    return TDC_GP22_OK;
}

int tdc_sync_run_single(TdcSyncCtrl *ctrl, TdcGp22 *dev, const TdcSyncHw *hw,
                        TdcSyncShot *out_shot)
{
    int rc;

    if (!ctrl || !dev || !hw || !hw->fire_single || !out_shot) {
        return TDC_GP22_ERR_PARAM;
    }
    memset(out_shot, 0, sizeof(*out_shot));
    out_shot->plan = ctrl->shot_plan;

    if (ctrl->cont_running) {
        if (hw->stop_continuous && hw->stop_continuous(hw->ctx) != 0) {
            ctrl->cont_running = 0U;
            out_shot->rc = TDC_GP22_ERR_SPI;
            return out_shot->rc;
        }
        ctrl->cont_running = 0U;
        if (hw->delay_us) {
            hw->delay_us(hw->ctx, 1000U);
        } else if (dev->bus.delay_us) {
            dev->bus.delay_us(dev->bus.ctx, 1000U);
        }
    }

    if (!dev->initialized) {
        if (hw->reinit_tdc) {
            rc = hw->reinit_tdc(hw->ctx, dev);
            if (rc != TDC_GP22_OK || !dev->initialized) {
                out_shot->rc = (rc != TDC_GP22_OK) ? rc : TDC_GP22_ERR_SELF_TEST;
                return out_shot->rc;
            }
        } else {
            out_shot->rc = TDC_GP22_ERR_SELF_TEST;
            return out_shot->rc;
        }
    }

    rc = sync_gp22_reg0(ctrl, dev);
    if (rc != TDC_GP22_OK) {
        out_shot->rc = rc;
        return rc;
    }

    if (dev->bus.set_en_start) {
        dev->bus.set_en_start(dev->bus.ctx, 1U);
    }

    rc = tdc_gp22_arm(dev);
    if (rc != TDC_GP22_OK) {
        if (dev->bus.set_en_start) {
            dev->bus.set_en_start(dev->bus.ctx, 0U);
        }
        out_shot->rc = rc;
        return rc;
    }

    if (hw->delay_us) {
        hw->delay_us(hw->ctx, 20U);
    } else if (dev->bus.delay_us) {
        dev->bus.delay_us(dev->bus.ctx, 20U);
    }

    rc = hw->fire_single(hw->ctx, &ctrl->shot_plan);
    if (rc != 0) {
        if (dev->bus.set_en_start) {
            dev->bus.set_en_start(dev->bus.ctx, 0U);
        }
        out_shot->rc = TDC_GP22_ERR_SPI;
        return out_shot->rc;
    }

    if (hw->delay_us) {
        hw->delay_us(hw->ctx, 2U);
    } else if (dev->bus.delay_us) {
        dev->bus.delay_us(dev->bus.ctx, 2U);
    }

    rc = tdc_gp22_wait_and_read(dev, 15U, &out_shot->tdc);
    if (dev->bus.set_en_start) {
        dev->bus.set_en_start(dev->bus.ctx, 0U);
    }
    out_shot->rc = rc;
    if (rc == TDC_GP22_OK) {
        out_shot->length_mm = tdc_sync_ps_to_length_mm(out_shot->tdc.tof_ps,
                                                       ctrl->speed_m_s,
                                                       ctrl->offset_ps);
    }
    return rc;
}

int tdc_sync_run_batch(TdcSyncCtrl *ctrl, TdcGp22 *dev, const TdcSyncHw *hw,
                       uint16_t repeat_count,
                       TdcSyncShot *shots_buf, uint16_t shots_cap,
                       TdcSyncBatchStats *out_stats)
{
    uint16_t i;
    int64_t sum_tof = 0;
    int first_err = TDC_GP22_OK;

    if (!ctrl || !dev || !hw || !hw->fire_single || !out_stats ||
        repeat_count < 1U || repeat_count > TDC_SYNC_MAX_REPEAT) {
        return TDC_GP22_ERR_PARAM;
    }
    memset(out_stats, 0, sizeof(*out_stats));
    out_stats->total_count = repeat_count;

    for (i = 0U; i < repeat_count; ++i) {
        TdcSyncShot shot;
        int rc;

        if (i > 0U) {
            if (hw->delay_us) {
                hw->delay_us(hw->ctx, 1000U);
            } else if (dev->bus.delay_us) {
                dev->bus.delay_us(dev->bus.ctx, 1000U);
            }
        }

        rc = tdc_sync_run_single(ctrl, dev, hw, &shot);
        if (shots_buf && i < shots_cap) {
            shots_buf[i] = shot;
        }

        if (rc == TDC_GP22_OK) {
            if (out_stats->ok_count == 0U) {
                out_stats->min_tof_ps = shot.tdc.tof_ps;
                out_stats->max_tof_ps = shot.tdc.tof_ps;
                out_stats->min_length_mm = shot.length_mm;
                out_stats->max_length_mm = shot.length_mm;
            } else {
                if (shot.tdc.tof_ps < out_stats->min_tof_ps) {
                    out_stats->min_tof_ps = shot.tdc.tof_ps;
                }
                if (shot.tdc.tof_ps > out_stats->max_tof_ps) {
                    out_stats->max_tof_ps = shot.tdc.tof_ps;
                }
                if (shot.length_mm < out_stats->min_length_mm) {
                    out_stats->min_length_mm = shot.length_mm;
                }
                if (shot.length_mm > out_stats->max_length_mm) {
                    out_stats->max_length_mm = shot.length_mm;
                }
            }
            sum_tof += shot.tdc.tof_ps;
            out_stats->ok_count++;
        } else {
            out_stats->last_err_rc = rc;
            if (first_err == TDC_GP22_OK) {
                first_err = rc;
            }
            if (rc == TDC_GP22_ERR_SPI || rc == TDC_GP22_ERR_SELF_TEST) {
                break;
            }
        }
    }

    if (out_stats->ok_count > 0U) {
        int64_t n = (int64_t)out_stats->ok_count;
        out_stats->avg_tof_ps = (sum_tof >= 0) ? ((sum_tof + n / 2) / n) : ((sum_tof - n / 2) / n);
        out_stats->span_ps = out_stats->max_tof_ps - out_stats->min_tof_ps;
        out_stats->avg_length_mm = tdc_sync_ps_to_length_mm(out_stats->avg_tof_ps,
                                                            ctrl->speed_m_s,
                                                            ctrl->offset_ps);
        out_stats->span_length_mm = out_stats->max_length_mm - out_stats->min_length_mm;
        return TDC_GP22_OK;
    }

    return (first_err != TDC_GP22_OK) ? first_err : TDC_GP22_ERR_TIMEOUT;
}
