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

static TdcCmdType parse_len_mm_arg(const char **p, uint32_t *out_mm, TdcCmdType ok_type)
{
    uint64_t ip = 0ULL, fp = 0ULL, fd = 1ULL;
    uint64_t unit_mm;
    uint64_t total_mm;
    int is_neg = 0;

    if (!parse_decimal_num(p, &ip, &fp, &fd, &is_neg)) {
        return TDC_CMD_ERR_SYNTAX;
    }
    if (is_neg) {
        return TDC_CMD_ERR_RANGE;
    }
    skip_spaces(p);
    if (match_word_ci(p, "mm")) {
        unit_mm = 1ULL;
    } else if (match_word_ci(p, "cm")) {
        unit_mm = 10ULL;
    } else if (match_word_ci(p, "m")) {
        unit_mm = 1000ULL;
    } else if (**p == '\0') {
        /* Bare number: <= 50 treated as meters (e.g. 10 -> 10m), > 50 as cm (e.g. 1000 -> 1000cm) */
        unit_mm = (ip <= 50ULL) ? 1000ULL : 10ULL;
    } else {
        return TDC_CMD_ERR_SYNTAX;
    }
    skip_spaces(p);
    if (**p != '\0') {
        return TDC_CMD_ERR_SYNTAX;
    }
    if (ip > 100000ULL) {
        return TDC_CMD_ERR_RANGE;
    }
    total_mm = ip * unit_mm + (fp * unit_mm + (fd / 2ULL)) / fd;
    if (total_mm < 100ULL || total_mm > 50000ULL) {
        return TDC_CMD_ERR_RANGE;
    }
    *out_mm = (uint32_t)total_mm;
    return ok_type;
}

static TdcCmdType parse_t0_ps_arg(const char **p, int64_t *out_ps)
{
    uint64_t ip = 0ULL, fp = 0ULL, fd = 1ULL;
    uint64_t unit_ps = 1ULL;
    uint64_t abs_ps;
    int64_t signed_ps;
    int is_neg = 0;

    if (!parse_decimal_num(p, &ip, &fp, &fd, &is_neg)) {
        return TDC_CMD_ERR_SYNTAX;
    }
    skip_spaces(p);
    if (match_word_ci(p, "ns")) {
        unit_ps = 1000ULL;
    } else if (match_word_ci(p, "ps")) {
        unit_ps = 1ULL;
    }
    skip_spaces(p);
    if (**p != '\0') {
        return TDC_CMD_ERR_SYNTAX;
    }
    if (ip > 1000000ULL) {
        return TDC_CMD_ERR_RANGE;
    }
    abs_ps = ip * unit_ps + (fp * unit_ps + (fd / 2ULL)) / fd;
    if (abs_ps > 200000ULL) {
        return TDC_CMD_ERR_RANGE;
    }
    signed_ps = is_neg ? -(int64_t)abs_ps : (int64_t)abs_ps;
    if (signed_ps < -100000LL || signed_ps > 200000LL) {
        return TDC_CMD_ERR_RANGE;
    }
    *out_ps = signed_ps;
    return TDC_CMD_SET_T0;
}

static TdcCmdType parse_c0_arg(const char **p, uint32_t *out_centi_pf_m)
{
    uint64_t ip = 0ULL, fp = 0ULL, fd = 1ULL;
    uint64_t total_deci;
    int is_neg = 0;

    if (!parse_decimal_num(p, &ip, &fp, &fd, &is_neg)) {
        return TDC_CMD_ERR_SYNTAX;
    }
    if (is_neg) {
        return TDC_CMD_ERR_RANGE;
    }
    skip_spaces(p);
    if (match_word_ci(p, "pf")) {
        skip_spaces(p);
        if (**p == '/') {
            ++(*p);
            skip_spaces(p);
            if (!match_word_ci(p, "m")) {
                return TDC_CMD_ERR_SYNTAX;
            }
        }
    }
    skip_spaces(p);
    if (**p != '\0') {
        return TDC_CMD_ERR_SYNTAX;
    }
    if (ip > 10000ULL) {
        return TDC_CMD_ERR_RANGE;
    }
    total_deci = ip * 100ULL + (fp * 100ULL + (fd / 2ULL)) / fd;
    if (total_deci < 1000ULL || total_deci > 50000ULL) {
        return TDC_CMD_ERR_RANGE;
    }
    *out_centi_pf_m = (uint32_t)total_deci;
    return TDC_CMD_SET_C0;
}

static TdcCmdType parse_res_mohm_arg(const char **p, uint32_t *out_mohm,
                                     uint32_t min_mohm, uint32_t max_mohm, TdcCmdType ok_type)
{
    uint64_t ip = 0ULL, fp = 0ULL, fd = 1ULL;
    uint64_t unit_mohm = 1000ULL;
    uint64_t total_mohm;
    int is_neg = 0;

    if (!parse_decimal_num(p, &ip, &fp, &fd, &is_neg)) {
        return TDC_CMD_ERR_SYNTAX;
    }
    if (is_neg) {
        return TDC_CMD_ERR_RANGE;
    }
    skip_spaces(p);
    if (match_word_ci(p, "mohm")) {
        unit_mohm = 1ULL;
    } else if (match_word_ci(p, "ohm") || match_word_ci(p, "r")) {
        unit_mohm = 1000ULL;
    }
    skip_spaces(p);
    if (**p != '\0') {
        return TDC_CMD_ERR_SYNTAX;
    }
    if (ip > 1000000ULL) {
        return TDC_CMD_ERR_RANGE;
    }
    total_mohm = ip * unit_mohm + (fp * unit_mohm + (fd / 2ULL)) / fd;
    if (total_mohm < (uint64_t)min_mohm || total_mohm > (uint64_t)max_mohm) {
        return TDC_CMD_ERR_RANGE;
    }
    *out_mohm = (uint32_t)total_mohm;
    return ok_type;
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

    /* Calibration commands (open-circuit cable, default 10.00 m = 10000 mm) */
    if (match_word_ci(&p, "calinfo") || match_word_ci(&p, "calstat")) {
        skip_spaces(&p);
        out_cmd->type = (*p == '\0') ? TDC_CMD_CAL_INFO : TDC_CMD_ERR_SYNTAX;
        return out_cmd->type;
    }
    if (match_word_ci(&p, "calzero") || match_word_ci(&p, "capzero")) {
        skip_spaces(&p);
        out_cmd->type = (*p == '\0') ? TDC_CMD_CAL_ZERO : TDC_CMD_ERR_SYNTAX;
        return out_cmd->type;
    }
    if (match_word_ci(&p, "calp1") || match_word_ci(&p, "cal1")) {
        skip_opt_assign(&p);
        out_cmd->type = parse_len_mm_arg(&p, &out_cmd->cal_len_mm, TDC_CMD_CAL_PT1);
        return out_cmd->type;
    }
    if (match_word_ci(&p, "calp2") || match_word_ci(&p, "cal2")) {
        skip_opt_assign(&p);
        out_cmd->type = parse_len_mm_arg(&p, &out_cmd->cal_len_mm, TDC_CMD_CAL_PT2);
        return out_cmd->type;
    }
    if (match_word_ci(&p, "cal") || match_word_ci(&p, "calibrate")) {
        skip_opt_assign(&p);
        if (*p == '\0') {
            out_cmd->cal_len_mm = 10000UL; /* Default 10.00 m open cable */
            out_cmd->type = TDC_CMD_CAL_SINGLE;
            return TDC_CMD_CAL_SINGLE;
        }
        if (match_word_ci(&p, "info") || match_word_ci(&p, "stat")) {
            skip_spaces(&p);
            out_cmd->type = (*p == '\0') ? TDC_CMD_CAL_INFO : TDC_CMD_ERR_SYNTAX;
            return out_cmd->type;
        }
        if (match_word_ci(&p, "zero")) {
            skip_spaces(&p);
            out_cmd->type = (*p == '\0') ? TDC_CMD_CAL_ZERO : TDC_CMD_ERR_SYNTAX;
            return out_cmd->type;
        }
        out_cmd->type = parse_len_mm_arg(&p, &out_cmd->cal_len_mm, TDC_CMD_CAL_SINGLE);
        return out_cmd->type;
    }

    /* Manual calibration parameter setters */
    if (match_word_ci(&p, "t0") || match_word_ci(&p, "offset")) {
        skip_opt_assign(&p);
        out_cmd->type = parse_t0_ps_arg(&p, &out_cmd->t0_ps);
        return out_cmd->type;
    }
    if (match_word_ci(&p, "c0")) {
        skip_opt_assign(&p);
        out_cmd->type = parse_c0_arg(&p, &out_cmd->c0_centi_pf_m);
        return out_cmd->type;
    }
    if (match_word_ci(&p, "rs")) {
        skip_opt_assign(&p);
        out_cmd->type = parse_res_mohm_arg(&p, &out_cmd->res_mohm, 1000UL, 1000000UL, TDC_CMD_SET_RS);
        return out_cmd->type;
    }
    if (match_word_ci(&p, "rzero") || match_word_ci(&p, "rz")) {
        skip_opt_assign(&p);
        out_cmd->type = parse_res_mohm_arg(&p, &out_cmd->res_mohm, 0UL, 20000UL, TDC_CMD_SET_RZERO);
        return out_cmd->type;
    }

    /* Hardware diagnostic commands: ADC, FREQ, RELAY */
    if (match_word_ci(&p, "adc")) {
        uint64_t ip = 0ULL, fp = 0ULL, fd = 1ULL;
        int is_neg = 0;
        skip_opt_assign(&p);
        if (*p == '\0') {
            out_cmd->adc_samples = 16U;
            out_cmd->type = TDC_CMD_READ_ADC;
            return TDC_CMD_READ_ADC;
        }
        if (!parse_decimal_num(&p, &ip, &fp, &fd, &is_neg) || fp != 0ULL) {
            out_cmd->type = TDC_CMD_ERR_SYNTAX;
            return TDC_CMD_ERR_SYNTAX;
        }
        skip_spaces(&p);
        if (*p != '\0') {
            out_cmd->type = TDC_CMD_ERR_SYNTAX;
            return TDC_CMD_ERR_SYNTAX;
        }
        if (is_neg || ip < 1ULL || ip > 64ULL) {
            out_cmd->type = TDC_CMD_ERR_RANGE;
            return TDC_CMD_ERR_RANGE;
        }
        out_cmd->adc_samples = (uint8_t)ip;
        out_cmd->type = TDC_CMD_READ_ADC;
        return TDC_CMD_READ_ADC;
    }
    if (match_word_ci(&p, "freq")) {
        uint64_t ip = 0ULL, fp = 0ULL, fd = 1ULL;
        int is_neg = 0;
        skip_opt_assign(&p);
        if (*p == '\0') {
            out_cmd->gate_ms = 50U;
            out_cmd->type = TDC_CMD_READ_FREQ;
            return TDC_CMD_READ_FREQ;
        }
        if (!parse_decimal_num(&p, &ip, &fp, &fd, &is_neg) || fp != 0ULL) {
            out_cmd->type = TDC_CMD_ERR_SYNTAX;
            return TDC_CMD_ERR_SYNTAX;
        }
        skip_spaces(&p);
        (void)match_word_ci(&p, "ms");
        skip_spaces(&p);
        if (*p != '\0') {
            out_cmd->type = TDC_CMD_ERR_SYNTAX;
            return TDC_CMD_ERR_SYNTAX;
        }
        if (is_neg || ip < 10ULL || ip > 60ULL) {
            out_cmd->type = TDC_CMD_ERR_RANGE;
            return TDC_CMD_ERR_RANGE;
        }
        out_cmd->gate_ms = (uint16_t)ip;
        out_cmd->type = TDC_CMD_READ_FREQ;
        return TDC_CMD_READ_FREQ;
    }
    if (match_word_ci(&p, "cap") || match_word_ci(&p, "mcap") ||
        match_word_ci(&p, "fcap") || match_word_ci(&p, "captest")) {
        const char *save_p;
        uint64_t ip = 0ULL, fp = 0ULL, fd = 1ULL;
        int is_neg = 0;
        TdcCmdType rep_rc;

        out_cmd->gate_ms = 50U;
        out_cmd->repeat_count = 1U;
        out_cmd->cap_off = 0U;
        skip_opt_assign(&p);
        if (*p == '\0') {
            out_cmd->type = TDC_CMD_TEST_CAP;
            return TDC_CMD_TEST_CAP;
        }
        if (match_word_ci(&p, "off") || match_word_ci(&p, "stop") || match_word_ci(&p, "tdc")) {
            skip_spaces(&p);
            if (*p == '\0') {
                out_cmd->cap_off = 1U;
                out_cmd->type = TDC_CMD_TEST_CAP;
                return TDC_CMD_TEST_CAP;
            }
            out_cmd->type = TDC_CMD_ERR_SYNTAX;
            return TDC_CMD_ERR_SYNTAX;
        }
        if (*p == '0' && (p[1] == '\0' || is_space_ch(p[1]))) {
            ++p;
            skip_spaces(&p);
            if (*p == '\0') {
                out_cmd->cap_off = 1U;
                out_cmd->type = TDC_CMD_TEST_CAP;
                return TDC_CMD_TEST_CAP;
            }
            out_cmd->type = TDC_CMD_ERR_SYNTAX;
            return TDC_CMD_ERR_SYNTAX;
        }
        save_p = p;
        if (parse_decimal_num(&p, &ip, &fp, &fd, &is_neg) && fp == 0ULL) {
            skip_spaces(&p);
            if (match_word_ci(&p, "ms")) {
                skip_spaces(&p);
                if (*p != '\0') {
                    out_cmd->type = TDC_CMD_ERR_SYNTAX;
                    return TDC_CMD_ERR_SYNTAX;
                }
                if (is_neg || ip < 10ULL || ip > 60ULL) {
                    out_cmd->type = TDC_CMD_ERR_RANGE;
                    return TDC_CMD_ERR_RANGE;
                }
                out_cmd->gate_ms = (uint16_t)ip;
                out_cmd->type = TDC_CMD_TEST_CAP;
                return TDC_CMD_TEST_CAP;
            }
        }
        p = save_p;
        rep_rc = parse_opt_repeat(&p, &out_cmd->repeat_count);
        out_cmd->type = (rep_rc == TDC_CMD_MEASURE) ? TDC_CMD_TEST_CAP : rep_rc;
        return out_cmd->type;
    }
    if (match_word_ci(&p, "relay") || match_word_ci(&p, "rel")) {
        skip_opt_assign(&p);
        if (*p == '\0' || match_word_ci(&p, "stat") || match_word_ci(&p, "status")) {
            skip_spaces(&p);
            if (*p == '\0') {
                out_cmd->relay_act = TDC_RELAY_ACT_QUERY;
                out_cmd->type = TDC_CMD_RELAY;
                return TDC_CMD_RELAY;
            }
            out_cmd->type = TDC_CMD_ERR_SYNTAX;
            return TDC_CMD_ERR_SYNTAX;
        }
        if (match_word_ci(&p, "tdc") || match_word_ci(&p, "len")) {
            skip_spaces(&p);
            out_cmd->relay_act = TDC_RELAY_ACT_TDC;
            out_cmd->type = (*p == '\0') ? TDC_CMD_RELAY : TDC_CMD_ERR_SYNTAX;
            return out_cmd->type;
        }
        if (match_word_ci(&p, "cap") || match_word_ci(&p, "lc") || match_word_ci(&p, "c")) {
            skip_spaces(&p);
            out_cmd->relay_act = TDC_RELAY_ACT_CAP;
            out_cmd->type = (*p == '\0') ? TDC_CMD_RELAY : TDC_CMD_ERR_SYNTAX;
            return out_cmd->type;
        }
        if (match_word_ci(&p, "res") || match_word_ci(&p, "rs") || match_word_ci(&p, "r")) {
            skip_spaces(&p);
            out_cmd->relay_act = TDC_RELAY_ACT_RES;
            out_cmd->type = (*p == '\0') ? TDC_CMD_RELAY : TDC_CMD_ERR_SYNTAX;
            return out_cmd->type;
        }
        if (match_word_ci(&p, "pol")) {
            skip_opt_assign(&p);
            if (match_word_ci(&p, "high") || match_word_ci(&p, "h") ||
                (*p == '1' && (p[1] == '\0' || is_space_ch(p[1])))) {
                if (*p == '1') {
                    ++p;
                }
                skip_spaces(&p);
                if (*p == '\0') {
                    out_cmd->relay_act = TDC_RELAY_ACT_POL;
                    out_cmd->relay_active_high = 1U;
                    out_cmd->type = TDC_CMD_RELAY;
                    return TDC_CMD_RELAY;
                }
            } else if (match_word_ci(&p, "low") || match_word_ci(&p, "l") ||
                       (*p == '0' && (p[1] == '\0' || is_space_ch(p[1])))) {
                if (*p == '0') {
                    ++p;
                }
                skip_spaces(&p);
                if (*p == '\0') {
                    out_cmd->relay_act = TDC_RELAY_ACT_POL;
                    out_cmd->relay_active_high = 0U;
                    out_cmd->type = TDC_CMD_RELAY;
                    return TDC_CMD_RELAY;
                }
            }
            out_cmd->type = TDC_CMD_ERR_SYNTAX;
            return TDC_CMD_ERR_SYNTAX;
        }
        if (match_word_ci(&p, "raw")) {
            skip_spaces(&p);
            if ((*p == '0' || *p == '1')) {
                out_cmd->relay_k1 = (uint8_t)(*p - '0');
                ++p;
                skip_spaces(&p);
                if (*p == ',') {
                    ++p;
                    skip_spaces(&p);
                }
                if ((*p == '0' || *p == '1')) {
                    out_cmd->relay_k2 = (uint8_t)(*p - '0');
                    ++p;
                    skip_spaces(&p);
                    if (*p == '\0') {
                        out_cmd->relay_act = TDC_RELAY_ACT_RAW;
                        out_cmd->type = TDC_CMD_RELAY;
                        return TDC_CMD_RELAY;
                    }
                }
            }
            out_cmd->type = TDC_CMD_ERR_SYNTAX;
            return TDC_CMD_ERR_SYNTAX;
        }
        out_cmd->type = TDC_CMD_ERR_SYNTAX;
        return TDC_CMD_ERR_SYNTAX;
    }

    /* Terminal load automatic identification & R/C measurement:
     *   LOAD / LD / DETECT        -> mode 0 (guarded: requires pre-measured open length)
     *   LOAD BARE / LOAD 0        -> mode 1 (bare component on BNC, L = 0, C0 = 0)
     *   LOAD <len>[m|cm|mm]       -> mode 2 (explicit cable length)
     */
    if (match_word_ci(&p, "load") || match_word_ci(&p, "ld") || match_word_ci(&p, "detect")) {
        const char *save_p;
        uint64_t ip = 0ULL, fp = 0ULL, fd = 1ULL;
        int is_neg = 0;

        skip_opt_assign(&p);
        if (*p == '\0') {
            out_cmd->load_mode = 0U;
            out_cmd->type = TDC_CMD_LOAD;
            return TDC_CMD_LOAD;
        }
        if (match_word_ci(&p, "bare")) {
            skip_spaces(&p);
            if (*p == '\0') {
                out_cmd->load_mode = 1U;
                out_cmd->cal_len_mm = 0UL;
                out_cmd->type = TDC_CMD_LOAD;
                return TDC_CMD_LOAD;
            }
            out_cmd->type = TDC_CMD_ERR_SYNTAX;
            return TDC_CMD_ERR_SYNTAX;
        }
        save_p = p;
        if (parse_decimal_num(&p, &ip, &fp, &fd, &is_neg) && !is_neg && ip == 0ULL && fp == 0ULL) {
            skip_spaces(&p);
            if (!match_word_ci(&p, "mm") && !match_word_ci(&p, "cm")) {
                (void)match_word_ci(&p, "m");
            }
            skip_spaces(&p);
            if (*p == '\0') {
                out_cmd->load_mode = 1U;
                out_cmd->cal_len_mm = 0UL;
                out_cmd->type = TDC_CMD_LOAD;
                return TDC_CMD_LOAD;
            }
        }
        p = save_p;
        out_cmd->type = parse_len_mm_arg(&p, &out_cmd->cal_len_mm, TDC_CMD_LOAD);
        if (out_cmd->type == TDC_CMD_LOAD) {
            out_cmd->load_mode = 2U;
        }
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

    if (cmd->type == TDC_CMD_SET_T0) {
        if (cmd->t0_ps < -100000LL || cmd->t0_ps > 200000LL) {
            return TDC_GP22_ERR_PARAM;
        }
        ctrl->offset_ps = cmd->t0_ps;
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

static void shot_delay_us(const TdcGp22 *dev, const TdcSyncHw *hw, uint32_t us)
{
    if (hw && hw->delay_us) {
        hw->delay_us(hw->ctx, us);
    } else if (dev && dev->bus.delay_us) {
        dev->bus.delay_us(dev->bus.ctx, us);
    }
}

static int run_single_attempt(TdcSyncCtrl *ctrl, TdcGp22 *dev, const TdcSyncHw *hw,
                              TdcSyncShot *out_shot, uint8_t *allow_reinit)
{
    uint8_t expected_hi;
    uint8_t reg1_hi = 0U;
    uint16_t dummy_stat = 0U;
    uint8_t recovered_here = 0U;
    int rc;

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

    /* Pre-flight health check (0xB5 = 12 us): if GP22 suffered a transient brownout or
     * RSTN crosstalk spike, REG1_HI reverts from 0x01 to 0x55/0x00 and REG2.EN_INT clears
     * to 0 (causing permanent rc=-4 until reconfigured). Auto-recover immediately. */
    expected_hi = (uint8_t)((dev->regs[1] >> 24) & 0xFFU);
    if (*allow_reinit && hw->reinit_tdc &&
        tdc_gp22_read_reg1_hi(dev, &reg1_hi) == TDC_GP22_OK && reg1_hi != expected_hi) {
        *allow_reinit = 0U;
        recovered_here = 1U;
        rc = hw->reinit_tdc(hw->ctx, dev);
        if (rc != TDC_GP22_OK || !dev->initialized) {
            out_shot->rc = (rc != TDC_GP22_OK) ? rc : TDC_GP22_ERR_SELF_TEST;
            return out_shot->rc;
        }
    }

retry_after_reinit:
    rc = sync_gp22_reg0(ctrl, dev);
    if (rc != TDC_GP22_OK) {
        out_shot->rc = rc;
        return rc;
    }

    /* Keep EN_START (DIS) LOW while issuing 0x70 INIT over SPI2 so SPI clock/MOSI
     * edges cannot false-trigger START on adjacent ribbon wires. */
    if (dev->bus.set_en_start) {
        dev->bus.set_en_start(dev->bus.ctx, 0U);
    }

    rc = tdc_gp22_arm(dev);
    if (rc != TDC_GP22_OK) {
        out_shot->rc = rc;
        return rc;
    }

    /* Clear any stale latched INTN LOW before opening START gate */
    if (dev->bus.read_intn && dev->bus.read_intn(dev->bus.ctx) == 0U) {
        (void)tdc_gp22_read_stat(dev, &dummy_stat);
        (void)tdc_gp22_arm(dev);
    }

    shot_delay_us(dev, hw, 10U);
    if (dev->bus.set_en_start) {
        dev->bus.set_en_start(dev->bus.ctx, 1U);
    }
    shot_delay_us(dev, hw, 5U);

    rc = hw->fire_single(hw->ctx, &ctrl->shot_plan);
    if (rc != 0) {
        if (dev->bus.set_en_start) {
            dev->bus.set_en_start(dev->bus.ctx, 0U);
        }
        out_shot->rc = TDC_GP22_ERR_SPI;
        return out_shot->rc;
    }

    shot_delay_us(dev, hw, 2U);
    rc = tdc_gp22_wait_and_read(dev, 15U, &out_shot->tdc);
    if (dev->bus.set_en_start) {
        dev->bus.set_en_start(dev->bus.ctx, 0U);
    }

    /* Self-healing recovery on INTN timeout (-4): perform full POR + register reload
     * (same recovery as SELF) and transparently retry this shot once. */
    if (rc == TDC_GP22_ERR_TIMEOUT && !recovered_here && *allow_reinit && hw->reinit_tdc) {
        *allow_reinit = 0U;
        recovered_here = 1U;
        if (hw->reinit_tdc(hw->ctx, dev) == TDC_GP22_OK && dev->initialized) {
            goto retry_after_reinit;
        }
    }

    out_shot->rc = rc;
    if (rc == TDC_GP22_OK) {
        out_shot->length_mm = tdc_sync_ps_to_length_mm(out_shot->tdc.tof_ps,
                                                       ctrl->speed_m_s,
                                                       ctrl->offset_ps);
    }
    return rc;
}

int tdc_sync_run_single(TdcSyncCtrl *ctrl, TdcGp22 *dev, const TdcSyncHw *hw,
                        TdcSyncShot *out_shot)
{
    uint8_t allow_reinit = 1U;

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
        shot_delay_us(dev, hw, 1000U);
    }

    return run_single_attempt(ctrl, dev, hw, out_shot, &allow_reinit);
}

int tdc_sync_run_batch(TdcSyncCtrl *ctrl, TdcGp22 *dev, const TdcSyncHw *hw,
                       uint16_t repeat_count,
                       TdcSyncShot *shots_buf, uint16_t shots_cap,
                       TdcSyncBatchStats *out_stats)
{
    uint16_t i;
    int64_t sum_tof = 0;
    int first_err = TDC_GP22_OK;
    uint8_t allow_reinit = 1U;

    if (!ctrl || !dev || !hw || !hw->fire_single || !out_stats ||
        repeat_count < 1U || repeat_count > TDC_SYNC_MAX_REPEAT) {
        return TDC_GP22_ERR_PARAM;
    }
    memset(out_stats, 0, sizeof(*out_stats));
    out_stats->total_count = repeat_count;

    if (ctrl->cont_running) {
        if (hw->stop_continuous && hw->stop_continuous(hw->ctx) != 0) {
            ctrl->cont_running = 0U;
            return TDC_GP22_ERR_SPI;
        }
        ctrl->cont_running = 0U;
        shot_delay_us(dev, hw, 1000U);
    }

    for (i = 0U; i < repeat_count; ++i) {
        TdcSyncShot shot;
        int rc;

        if (i > 0U) {
            shot_delay_us(dev, hw, 1000U);
        }

        memset(&shot, 0, sizeof(shot));
        shot.plan = ctrl->shot_plan;
        rc = run_single_attempt(ctrl, dev, hw, &shot, &allow_reinit);
        if (shots_buf && i < shots_cap) {
            shots_buf[i] = shot;
        }

        if (rc == TDC_GP22_OK) {
            /* Re-arm recovery budget after a clean shot so rare sporadic glitches recover too */
            allow_reinit = 1U;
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
