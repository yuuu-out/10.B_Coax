/* Pure-C programmable dual-pulse interval planner, UART command parser,
 * and TDC-GP22 closed-loop verification runner (HAL-independent).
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
    /* Word must not continue directly into another letter */
    if ((to_lower_ch(*s) >= 'a' && to_lower_ch(*s) <= 'z') || *s == '_') {
        return 0;
    }
    *p = s;
    return 1;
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

    /* Support interactive backspace in terminal emulators */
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

TdcCmdType tdc_pulse_parse_cmd(const char *str, TdcPulseCmd *out_cmd)
{
    const char *p;
    uint64_t int_part = 0ULL;
    uint64_t frac_part = 0ULL;
    uint64_t frac_div = 1ULL;
    uint64_t unit_ps = 1000ULL; /* Default unit: ns */
    uint64_t total_ps;
    uint32_t rep = 1UL;
    uint8_t has_digits = 0U;

    if (!out_cmd) {
        return TDC_CMD_ERR_SYNTAX;
    }
    memset(out_cmd, 0, sizeof(*out_cmd));
    out_cmd->type = TDC_CMD_NONE;
    out_cmd->repeat_count = 1U;

    if (!str) {
        return TDC_CMD_NONE;
    }

    p = str;
    while (is_space_ch(*p)) {
        ++p;
    }
    if (*p == '\0') {
        return TDC_CMD_NONE;
    }

    /* Diagnostic / help commands */
    if (*p == '?') {
        ++p;
        while (is_space_ch(*p)) {
            ++p;
        }
        if (*p == '\0') {
            out_cmd->type = TDC_CMD_HELP;
            return TDC_CMD_HELP;
        }
        return TDC_CMD_ERR_SYNTAX;
    }
    if (match_word_ci(&p, "help")) {
        while (is_space_ch(*p)) {
            ++p;
        }
        if (*p == '\0') {
            out_cmd->type = TDC_CMD_HELP;
            return TDC_CMD_HELP;
        }
        return TDC_CMD_ERR_SYNTAX;
    }
    if (match_word_ci(&p, "self") || match_word_ci(&p, "selftest") ||
        match_word_ci(&p, "init") || match_word_ci(&p, "stat")) {
        while (is_space_ch(*p)) {
            ++p;
        }
        if (*p == '\0') {
            out_cmd->type = TDC_CMD_SELF_TEST;
            return TDC_CMD_SELF_TEST;
        }
        return TDC_CMD_ERR_SYNTAX;
    }

    /* Optional prefix: TDC / PULSE / INTERVAL / T [=/:] */
    if (match_word_ci(&p, "tdc") || match_word_ci(&p, "pulse") ||
        match_word_ci(&p, "interval") || match_word_ci(&p, "t")) {
        while (is_space_ch(*p)) {
            ++p;
        }
        if (*p == '=' || *p == ':') {
            ++p;
            while (is_space_ch(*p)) {
                ++p;
            }
        }
    }

    /* Reject explicit negative sign as range error if followed by digits */
    if (*p == '-') {
        ++p;
        if (*p >= '0' && *p <= '9') {
            out_cmd->type = TDC_CMD_ERR_RANGE;
            return TDC_CMD_ERR_RANGE;
        }
        return TDC_CMD_ERR_SYNTAX;
    }
    if (*p == '+') {
        ++p;
    }

    /* Parse integer digits */
    while (*p >= '0' && *p <= '9') {
        has_digits = 1U;
        if (int_part <= 100000000ULL) {
            int_part = int_part * 10ULL + (uint64_t)(*p - '0');
        }
        ++p;
    }

    /* Parse optional fractional digits (up to 6 places for us -> ps) */
    if (*p == '.') {
        ++p;
        while (*p >= '0' && *p <= '9') {
            has_digits = 1U;
            if (frac_div < 1000000ULL) {
                frac_part = frac_part * 10ULL + (uint64_t)(*p - '0');
                frac_div *= 10ULL;
            }
            ++p;
        }
    }

    if (!has_digits) {
        out_cmd->type = TDC_CMD_ERR_SYNTAX;
        return TDC_CMD_ERR_SYNTAX;
    }

    while (is_space_ch(*p)) {
        ++p;
    }

    /* Optional unit suffix: ps, ns (default), us */
    if (match_word_ci(&p, "ps")) {
        unit_ps = 1ULL;
    } else if (match_word_ci(&p, "ns")) {
        unit_ps = 1000ULL;
    } else if (match_word_ci(&p, "us")) {
        unit_ps = 1000000ULL;
    }

    while (is_space_ch(*p)) {
        ++p;
    }

    /* Optional repeat count: "100 10", "100,10", "100 x10", "100 n=10" */
    if (*p != '\0') {
        uint8_t rep_digits = 0U;
        rep = 0UL;

        if (*p == ',') {
            ++p;
            while (is_space_ch(*p)) {
                ++p;
            }
        }
        if (to_lower_ch(*p) == 'x') {
            ++p;
            while (is_space_ch(*p)) {
                ++p;
            }
        } else if (match_word_ci(&p, "n")) {
            while (is_space_ch(*p)) {
                ++p;
            }
            if (*p == '=' || *p == ':') {
                ++p;
                while (is_space_ch(*p)) {
                    ++p;
                }
            }
        }

        while (*p >= '0' && *p <= '9') {
            rep_digits = 1U;
            if (rep <= 10000UL) {
                rep = rep * 10UL + (uint32_t)(*p - '0');
            }
            ++p;
        }
        while (is_space_ch(*p)) {
            ++p;
        }
        if (!rep_digits || *p != '\0') {
            out_cmd->type = TDC_CMD_ERR_SYNTAX;
            return TDC_CMD_ERR_SYNTAX;
        }
        if (rep < 1UL || rep > (uint32_t)TDC_PULSE_MAX_REPEAT) {
            out_cmd->type = TDC_CMD_ERR_RANGE;
            return TDC_CMD_ERR_RANGE;
        }
    }

    if (int_part > 100000000ULL) {
        out_cmd->type = TDC_CMD_ERR_RANGE;
        return TDC_CMD_ERR_RANGE;
    }

    total_ps = int_part * unit_ps + (frac_part * unit_ps + (frac_div / 2ULL)) / frac_div;
    if (total_ps > 0xFFFFFFFFULL) {
        out_cmd->interval_ps = 0xFFFFFFFFUL;
        out_cmd->type = TDC_CMD_ERR_RANGE;
        return TDC_CMD_ERR_RANGE;
    }

    out_cmd->interval_ps = (uint32_t)total_ps;
    out_cmd->repeat_count = (uint16_t)rep;

    if (total_ps < (uint64_t)TDC_PULSE_MIN_PS || total_ps > (uint64_t)TDC_PULSE_MAX_PS) {
        out_cmd->type = TDC_CMD_ERR_RANGE;
        return TDC_CMD_ERR_RANGE;
    }

    out_cmd->type = TDC_CMD_MEASURE;
    return TDC_CMD_MEASURE;
}

int tdc_pulse_calc_plan(uint32_t req_ps, uint32_t tim_hz, TdcPulsePlan *out_plan)
{
    uint32_t ticks;
    uint32_t actual_ps;

    if (!out_plan || tim_hz < 1000000UL ||
        req_ps < TDC_PULSE_MIN_PS || req_ps > TDC_PULSE_MAX_PS) {
        return TDC_GP22_ERR_PARAM;
    }

    ticks = (uint32_t)(((uint64_t)req_ps * (uint64_t)tim_hz + 500000000000ULL) / 1000000000000ULL);
    if (ticks < 1UL) {
        ticks = 1UL;
    }

    actual_ps = (uint32_t)(((uint64_t)ticks * 1000000000000ULL + (uint64_t)(tim_hz / 2UL)) / (uint64_t)tim_hz);

    out_plan->req_ps = req_ps;
    out_plan->actual_ps = actual_ps;
    out_plan->delta_ticks = ticks;
    out_plan->ccr1 = TDC_PULSE_LEAD_TICKS;
    out_plan->ccr2 = TDC_PULSE_LEAD_TICKS + ticks;
    out_plan->arr = out_plan->ccr2 + TDC_PULSE_WIDTH_TICKS - 1UL;
    out_plan->div_clkhs = (actual_ps > TDC_PULSE_DIV1_MAX_PS) ? 2U : 1U;
    return TDC_GP22_OK;
}

int tdc_pulse_run_single(TdcGp22 *dev, const TdcPulseHw *hw,
                         uint32_t req_ps, uint32_t tim_hz, TdcPulseShot *out_shot)
{
    TdcPulsePlan plan;
    int rc;

    if (!dev || !hw || !hw->stage_and_fire || !out_shot) {
        return TDC_GP22_ERR_PARAM;
    }
    memset(out_shot, 0, sizeof(*out_shot));

    rc = tdc_pulse_calc_plan(req_ps, tim_hz, &plan);
    if (rc != TDC_GP22_OK) {
        out_shot->rc = rc;
        return rc;
    }
    out_shot->plan = plan;

    /* Auto-recover if TDC-GP22 was not yet connected during boot */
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

    /* Automatically adapt GP22 DIV_CLKHS between /2 (<1000ns) and /4 (<2000ns) */
    if (dev->cfg.div_clkhs != plan.div_clkhs) {
        uint8_t prev_div = dev->cfg.div_clkhs;
        dev->cfg.div_clkhs = plan.div_clkhs;
        rc = tdc_gp22_build_regs(&dev->cfg, dev->regs);
        if (rc != TDC_GP22_OK) {
            dev->cfg.div_clkhs = prev_div;
            (void)tdc_gp22_build_regs(&dev->cfg, dev->regs);
            out_shot->rc = rc;
            return rc;
        }
        rc = tdc_gp22_write_reg(dev, 0U, dev->regs[0]);
        if (rc != TDC_GP22_OK) {
            dev->cfg.div_clkhs = prev_div;
            (void)tdc_gp22_build_regs(&dev->cfg, dev->regs);
            out_shot->rc = rc;
            return rc;
        }
    }

    if (dev->bus.set_en_start) {
        dev->bus.set_en_start(dev->bus.ctx, 1U);
    }

    rc = tdc_gp22_arm(dev);
    if (rc != TDC_GP22_OK) {
        out_shot->rc = rc;
        return rc;
    }

    /* Give GP22 >= 20 us after 0x70 Init before firing START pulse */
    if (hw->delay_us) {
        hw->delay_us(hw->ctx, 20U);
    } else if (dev->bus.delay_us) {
        dev->bus.delay_us(dev->bus.ctx, 20U);
    }

    rc = hw->stage_and_fire(hw->ctx, &plan);
    if (rc != 0) {
        out_shot->rc = TDC_GP22_ERR_SPI;
        return out_shot->rc;
    }

    rc = tdc_gp22_wait_and_read(dev, 15U, &out_shot->tdc);
    out_shot->rc = rc;
    if (rc == TDC_GP22_OK) {
        out_shot->diff_ps = out_shot->tdc.tof_ps - (int64_t)plan.actual_ps;
    }
    return rc;
}

int tdc_pulse_run_batch(TdcGp22 *dev, const TdcPulseHw *hw,
                        uint32_t req_ps, uint16_t repeat_count, uint32_t tim_hz,
                        TdcPulseShot *shots_buf, uint16_t shots_cap,
                        TdcPulseBatchStats *out_stats)
{
    uint16_t i;
    int64_t sum_tof = 0;
    int64_t sum_diff = 0;
    int first_err = TDC_GP22_OK;

    if (!dev || !hw || !hw->stage_and_fire || !out_stats ||
        repeat_count < 1U || repeat_count > TDC_PULSE_MAX_REPEAT) {
        return TDC_GP22_ERR_PARAM;
    }
    memset(out_stats, 0, sizeof(*out_stats));
    out_stats->total_count = repeat_count;

    for (i = 0U; i < repeat_count; ++i) {
        TdcPulseShot shot;
        int rc;

        if (i > 0U) {
            /* 1 ms spacing lets CJMCU-22's 10 nF SP1 coupling capacitor discharge fully */
            if (hw->delay_us) {
                hw->delay_us(hw->ctx, 1000U);
            } else if (dev->bus.delay_us) {
                dev->bus.delay_us(dev->bus.ctx, 1000U);
            }
        }

        rc = tdc_pulse_run_single(dev, hw, req_ps, tim_hz, &shot);
        if (shots_buf && i < shots_cap) {
            shots_buf[i] = shot;
        }

        if (rc == TDC_GP22_OK) {
            if (out_stats->ok_count == 0U) {
                out_stats->min_tof_ps = shot.tdc.tof_ps;
                out_stats->max_tof_ps = shot.tdc.tof_ps;
            } else {
                if (shot.tdc.tof_ps < out_stats->min_tof_ps) {
                    out_stats->min_tof_ps = shot.tdc.tof_ps;
                }
                if (shot.tdc.tof_ps > out_stats->max_tof_ps) {
                    out_stats->max_tof_ps = shot.tdc.tof_ps;
                }
            }
            sum_tof += shot.tdc.tof_ps;
            sum_diff += shot.diff_ps;
            out_stats->ok_count++;
        } else {
            out_stats->last_err_rc = rc;
            if (first_err == TDC_GP22_OK) {
                first_err = rc;
            }
            /* Abort remaining shots immediately if SPI2 / TDC chip is offline */
            if (rc == TDC_GP22_ERR_SPI || rc == TDC_GP22_ERR_SELF_TEST) {
                break;
            }
        }
    }

    if (out_stats->ok_count > 0U) {
        int64_t n = (int64_t)out_stats->ok_count;
        out_stats->avg_tof_ps = (sum_tof >= 0) ? ((sum_tof + n / 2) / n) : ((sum_tof - n / 2) / n);
        out_stats->avg_diff_ps = (sum_diff >= 0) ? ((sum_diff + n / 2) / n) : ((sum_diff - n / 2) / n);
        out_stats->span_ps = out_stats->max_tof_ps - out_stats->min_tof_ps;
        return TDC_GP22_OK;
    }

    return (first_err != TDC_GP22_OK) ? first_err : TDC_GP22_ERR_TIMEOUT;
}
