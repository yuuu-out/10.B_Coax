/* Pure-C HAL-independent calibration store and physical conversion engine. */
#include "cable_cal.h"
#include <string.h>

static int freq_deci_valid(uint32_t freq_deci_hz)
{
    uint32_t hz = freq_deci_hz / 10UL;
    return (hz >= CAL_MIN_FREQ_HZ && hz <= CAL_MAX_FREQ_HZ) ? 1 : 0;
}

void cable_cal_init(CableCal *cal)
{
    if (!cal) {
        return;
    }
    memset(cal, 0, sizeof(*cal));
    cal->state = CAL_STATE_NONE;
    cal->ref_len_mm = CAL_DEFAULT_REF_LEN_MM;
    cal->speed_m_s = CAL_DEFAULT_SPEED_M_S;
    cal->t0_ps = CAL_DEFAULT_T0_PS;
    cal->k_lc_pf_hz2 = CAL_DEFAULT_K_LC_PF_HZ2;
    cal->k_len_pf_hz2 = CAL_DEFAULT_K_LEN_PF_HZ2;
    cal->f_empty_hz = CAL_DEFAULT_F_EMPTY_HZ;
    cal->f_empty_deci_hz = CAL_DEFAULT_F_EMPTY_DECI_HZ;
    cal->cap_zero_cal = 1U; /* Built-in user-measured empty-port reference. */
    cal->c0_centi_pf_m = CAL_DEFAULT_C0_CENTI_PF_M;
    cal->rs_mohm = CAL_DEFAULT_RS_MOHM;
    cal->r_zero_mohm = CAL_DEFAULT_R_ZERO_MOHM;
    cal->r0_mohm_m = CAL_DEFAULT_R0_MOHM_M;
}

uint32_t cable_cal_ps_to_length_mm(const CableCal *cal, int64_t tof_ps)
{
    uint64_t net_ps;
    if (!cal || cal->speed_m_s == 0UL || tof_ps <= cal->t0_ps) {
        return 0UL;
    }
    net_ps = (uint64_t)(tof_ps - cal->t0_ps);
    /* L = vp * (t - t0) / 2; mm = ps * (m/s) / (2 * 10^9) */
    return (uint32_t)((net_ps * (uint64_t)cal->speed_m_s + 1000000000ULL) / 2000000000ULL);
}

int cable_cal_apply_single_tdc(CableCal *cal, uint32_t ref_len_mm, int64_t tof_ps)
{
    int64_t net_ps;
    uint64_t num;
    uint64_t vp;

    if (!cal) {
        return CAL_ERR_PARAM;
    }
    if (ref_len_mm < CAL_MIN_LEN_MM || ref_len_mm > CAL_MAX_LEN_MM) {
        return CAL_ERR_RANGE;
    }
    net_ps = tof_ps - cal->t0_ps;
    if (net_ps <= 0) {
        return CAL_ERR_RANGE;
    }

    /* vp (m/s) = 2 * L_m / (net_ps * 1e-12) = 2 * L_mm * 1e9 / net_ps */
    num = (uint64_t)ref_len_mm * 2000000000ULL;
    vp = (num + (uint64_t)(net_ps / 2)) / (uint64_t)net_ps;
    if (vp < (uint64_t)CAL_MIN_SPEED_M_S || vp > (uint64_t)CAL_MAX_SPEED_M_S) {
        return CAL_ERR_RANGE;
    }

    cal->ref_len_mm = ref_len_mm;
    cal->speed_m_s = (uint32_t)vp;
    cal->last_cal_tof_ps = (tof_ps > 0 && tof_ps <= 0xFFFFFFFFLL) ? (uint32_t)tof_ps : 0UL;
    cal->state = CAL_STATE_SINGLE;
    return CAL_OK;
}

int cable_cal_set_point1(CableCal *cal, uint32_t len_mm, int64_t tof_ps, uint32_t freq_deci_hz)
{
    if (!cal) {
        return CAL_ERR_PARAM;
    }
    if (len_mm < CAL_MIN_LEN_MM || len_mm > CAL_MAX_LEN_MM || tof_ps <= 0) {
        return CAL_ERR_RANGE;
    }
    cal->pt1_valid = 1U;
    cal->pt1_len_mm = len_mm;
    cal->pt1_tof_ps = tof_ps;
    cal->pt1_freq_deci_hz = freq_deci_valid(freq_deci_hz) ? freq_deci_hz : 0UL;
    return CAL_OK;
}

int cable_cal_finish_two_point(CableCal *cal, uint32_t len2_mm, int64_t tof2_ps, uint32_t freq2_deci_hz)
{
    int64_t dl_mm;
    int64_t dt_ps;
    uint64_t abs_dl;
    uint64_t abs_dt;
    uint64_t vp;
    int64_t t0_num;
    int64_t t0_ps;

    if (!cal) {
        return CAL_ERR_PARAM;
    }
    if (!cal->pt1_valid) {
        return CAL_ERR_NO_PT1;
    }
    if (len2_mm < CAL_MIN_LEN_MM || len2_mm > CAL_MAX_LEN_MM || tof2_ps <= 0) {
        return CAL_ERR_RANGE;
    }

    dl_mm = (int64_t)len2_mm - (int64_t)cal->pt1_len_mm;
    dt_ps = tof2_ps - cal->pt1_tof_ps;
    abs_dl = (dl_mm >= 0) ? (uint64_t)dl_mm : (uint64_t)(-dl_mm);
    abs_dt = (dt_ps >= 0) ? (uint64_t)dt_ps : (uint64_t)(-dt_ps);

    /* Lengths must differ meaningfully and longer cable must have larger round-trip time */
    if (abs_dl < (uint64_t)CAL_MIN_TWO_PT_SPAN_MM || abs_dt == 0ULL) {
        return CAL_ERR_RANGE;
    }
    if ((dl_mm > 0 && dt_ps <= 0) || (dl_mm < 0 && dt_ps >= 0)) {
        return CAL_ERR_RANGE;
    }

    vp = (abs_dl * 2000000000ULL + (abs_dt / 2ULL)) / abs_dt;
    if (vp < (uint64_t)CAL_MIN_SPEED_M_S || vp > (uint64_t)CAL_MAX_SPEED_M_S) {
        return CAL_ERR_RANGE;
    }

    /* t0 = (L2 * t1 - L1 * t2) / (L2 - L1) */
    t0_num = (int64_t)len2_mm * cal->pt1_tof_ps - (int64_t)cal->pt1_len_mm * tof2_ps;
    if ((t0_num >= 0 && dl_mm > 0) || (t0_num <= 0 && dl_mm < 0)) {
        t0_ps = (t0_num + dl_mm / 2) / dl_mm;
    } else {
        t0_ps = (t0_num - dl_mm / 2) / dl_mm;
    }
    if (t0_ps < CAL_MIN_T0_PS || t0_ps > CAL_MAX_T0_PS) {
        return CAL_ERR_RANGE;
    }

    cal->speed_m_s = (uint32_t)vp;
    cal->t0_ps = t0_ps;
    cal->ref_len_mm = len2_mm;
    cal->last_cal_tof_ps = (tof2_ps <= 0xFFFFFFFFLL) ? (uint32_t)tof2_ps : 0UL;
    cal->state = CAL_STATE_TWO_POINT;

    /* Optional: if both points have valid LM393 frequencies, derive c0 slope directly */
    if (freq_deci_valid(cal->pt1_freq_deci_hz) && freq_deci_valid(freq2_deci_hz)) {
        double f1 = (double)cal->pt1_freq_deci_hz * 0.1;
        double f2 = (double)freq2_deci_hz * 0.1;
        double dc_pf = cal->k_lc_pf_hz2 * (1.0 / (f2 * f2) - 1.0 / (f1 * f1));
        double dl_m = (double)dl_mm * 0.001;
        double c0_pf_m = dc_pf / dl_m;
        if (c0_pf_m >= ((double)CAL_MIN_C0_CENTI_PF_M * 0.01) &&
            c0_pf_m <= ((double)CAL_MAX_C0_CENTI_PF_M * 0.01)) {
            cal->c0_centi_pf_m = (uint32_t)(c0_pf_m * 100.0 + 0.5);
            cal->cap_unit_cal = 1U;
            cal->last_cal_freq_hz = (freq2_deci_hz + 5UL) / 10UL;
            (void)cable_cal_freq_to_cap_deci_pf(cal, freq2_deci_hz, &cal->last_cal_cap_deci_pf);
        }
    }

    cal->pt1_valid = 0U;
    return CAL_OK;
}

int cable_cal_set_empty_freq(CableCal *cal, uint32_t freq_deci_hz)
{
    if (!cal) {
        return CAL_ERR_PARAM;
    }
    if (!freq_deci_valid(freq_deci_hz)) {
        return CAL_ERR_RANGE;
    }
    cal->f_empty_deci_hz = freq_deci_hz;
    cal->f_empty_hz = (freq_deci_hz + 5UL) / 10UL;
    cal->cap_zero_cal = 1U;
    cal->empty_measured = 1U;
    return CAL_OK;
}

static int freq_diff_deci_pf(double k, uint32_t f_open_deci_hz,
                             uint32_t f_load_deci_hz, uint32_t *out_deci_pf)
{
    double f_open;
    double f_load;
    double c_pf;

    if (!out_deci_pf) {
        return CAL_ERR_PARAM;
    }
    if (!freq_deci_valid(f_open_deci_hz) || !freq_deci_valid(f_load_deci_hz)) {
        return CAL_ERR_NO_SIGNAL;
    }
    f_open = (double)f_open_deci_hz * 0.1;
    f_load = (double)f_load_deci_hz * 0.1;
    c_pf = k * (1.0 / (f_load * f_load) - 1.0 / (f_open * f_open));
    if (c_pf < -5.0) {
        return CAL_ERR_RANGE;
    }
    if (c_pf < 0.0) {
        c_pf = 0.0;
    }
    if (c_pf > 100000.0) {
        return CAL_ERR_RANGE;
    }
    *out_deci_pf = (uint32_t)(c_pf * 10.0 + 0.5);
    return CAL_OK;
}

int cable_cal_freq_diff_to_cap_deci_pf(const CableCal *cal, uint32_t f_open_deci_hz,
                                       uint32_t f_load_deci_hz, uint32_t *out_deci_pf)
{
    if (!cal) return CAL_ERR_PARAM;
    return freq_diff_deci_pf(cal->k_lc_pf_hz2, f_open_deci_hz, f_load_deci_hz, out_deci_pf);
}

int cable_cal_freq_to_cap_deci_pf(const CableCal *cal, uint32_t freq_deci_hz, uint32_t *out_deci_pf)
{
    if (!cal) {
        return CAL_ERR_PARAM;
    }
    return cable_cal_freq_diff_to_cap_deci_pf(cal, cal->f_empty_deci_hz, freq_deci_hz, out_deci_pf);
}

int cable_cal_apply_single_cap(CableCal *cal, uint32_t ref_len_mm, uint32_t freq_deci_hz)
{
    uint32_t cap_deci_pf = 0UL;
    uint64_t c0_deci;
    int rc;

    if (!cal) {
        return CAL_ERR_PARAM;
    }
    if (ref_len_mm < CAL_MIN_LEN_MM || ref_len_mm > CAL_MAX_LEN_MM) {
        return CAL_ERR_RANGE;
    }
    rc = cable_cal_freq_to_cap_deci_pf(cal, freq_deci_hz, &cap_deci_pf);
    if (rc != CAL_OK) {
        return rc;
    }

    c0_deci = ((uint64_t)cap_deci_pf * 10000ULL + (uint64_t)(ref_len_mm / 2UL)) / (uint64_t)ref_len_mm;
    if (c0_deci < (uint64_t)CAL_MIN_C0_CENTI_PF_M || c0_deci > (uint64_t)CAL_MAX_C0_CENTI_PF_M) {
        return CAL_ERR_RANGE;
    }

    cal->c0_centi_pf_m = (uint32_t)c0_deci;
    cal->last_cal_freq_hz = (freq_deci_hz + 5UL) / 10UL;
    cal->last_cal_cap_deci_pf = cap_deci_pf;
    cal->cap_unit_cal = 1U;
    return CAL_OK;
}

int cable_cal_cap_to_length_mm(const CableCal *cal, uint32_t cap_deci_pf, uint32_t *out_mm)
{
    uint64_t mm;
    if (!cal || !out_mm) return CAL_ERR_PARAM;
    *out_mm = 0UL;
    if (cal->c0_centi_pf_m < CAL_MIN_C0_CENTI_PF_M ||
        cal->c0_centi_pf_m > CAL_MAX_C0_CENTI_PF_M) return CAL_ERR_RANGE;
    mm = ((uint64_t)cap_deci_pf * 10000ULL + cal->c0_centi_pf_m / 2UL) /
         cal->c0_centi_pf_m;
    if (mm > CAL_MAX_LEN_MM) return CAL_ERR_RANGE;
    *out_mm = (uint32_t)mm;
    return CAL_OK;
}

/* Preserve the length fit's 0.1 pF rounding independently of displayed capacitance. */
int cable_cal_freq_to_raw_length_mm(const CableCal *cal, uint32_t freq_deci_hz, uint32_t *out_mm)
{
    uint32_t scaled_cap;
    int rc;
    if (!cal || !out_mm) return CAL_ERR_PARAM;
    *out_mm = 0UL;
    rc = freq_diff_deci_pf(cal->k_len_pf_hz2, cal->f_empty_deci_hz, freq_deci_hz, &scaled_cap);
    if (rc != CAL_OK) return rc;
    return cable_cal_cap_to_length_mm(cal, scaled_cap, out_mm);
}

#define SHORT_FIT_K 2.6625e14

int cable_cal_short_fit_enabled(const CableCal *cal)
{
    /* 手动短线标定或自定义线材保留原始值。限制比例使各段斜率不超过 2，
     * 避免极端 K 将末段压缩到几个毫米。 */
    return cal && cal->c0_centi_pf_m == 9647UL && cal->ref_len_mm > 1000UL &&
           cal->k_len_pf_hz2 >= 0.90 * SHORT_FIT_K && cal->k_len_pf_hz2 <= 1.08 * SHORT_FIT_K;
}

/* 12 月 25 日四根开路线。两列横坐标分别使用内置空口、同批实测空口，
 * 均按 K=2.6625e14、96.47 pF/m 和固件的两次取整换算。 */
static uint32_t correct_short_mm(const CableCal *cal, uint32_t raw_mm)
{
    static const struct { uint16_t builtin_mm, zeroed_mm, actual_mm; } points[] = {
        {292, 305, 314}, {369, 381, 416}, {474, 486, 520}, {790, 802, 820}
    };
    const double scale = cal->k_len_pf_hz2 / SHORT_FIT_K;
    uint32_t x0 = 0, y0 = 0, span;
    /* 1000 mm 处与原低段的 round(1000 * 1.078627) 接合。 */
    uint32_t x1 = 1000UL, y1 = 1079UL;
    unsigned i;

    /* 长线 CAL 改变 K 后只缩放输入坐标，不改测容、测阻或原始读数。 */
    for (i = 0; i < sizeof(points) / sizeof(points[0]); ++i) {
        uint32_t x = cal->empty_measured ? points[i].zeroed_mm : points[i].builtin_mm;
        x = (uint32_t)(x * scale + 0.5);
        if (raw_mm <= x) {
            x1 = x;
            y1 = points[i].actual_mm;
            break;
        }
        x0 = x;
        y0 = points[i].actual_mm;
    }
    span = x1 - x0;
    return y0 + ((raw_mm - x0) * (y1 - y0) + span / 2UL) / span;
}

int cable_cal_correct_length_mm(const CableCal *cal, uint32_t raw_mm, uint32_t *out_mm)
{
    const uint32_t short_raw_max = 1000UL;
    const uint32_t join_raw = 7600UL;
    const uint32_t join_corrected = 8198UL;
    const uint32_t anchor = 10000UL;
    uint64_t corrected;

    if (!cal || !out_mm) return CAL_ERR_PARAM;
    *out_mm = 0UL;
    if (raw_mm > CAL_MAX_LEN_MM) return CAL_ERR_RANGE;

    if (raw_mm <= short_raw_max) {
        corrected = cable_cal_short_fit_enabled(cal) ? correct_short_mm(cal, raw_mm) : raw_mm;
    } else if (raw_mm <= join_raw) {
        corrected = ((uint64_t)raw_mm * 1078627ULL + 500000ULL) / 1000000ULL;
    } else if (raw_mm < anchor) {
        const uint32_t span = anchor - join_raw;
        corrected = join_corrected +
                    ((uint64_t)(raw_mm - join_raw) * (anchor - join_corrected) + span / 2UL) / span;
    } else {
        /* Raw 19340 mm maps to 19600 mm, with 10000 mm fixed. */
        corrected = anchor + ((uint64_t)(raw_mm - anchor) * 9600ULL + 4670ULL) / 9340ULL;
    }
    if (corrected > CAL_MAX_LEN_MM) return CAL_ERR_RANGE;
    *out_mm = (uint32_t)corrected;
    return CAL_OK;
}

/* Fit length only. The LC measurement scale is independent of the reference cable. */
int cable_cal_apply_known_cap_reference(CableCal *cal, uint32_t ref_len_mm, uint32_t freq_deci_hz)
{
    double f, empty, delta, expected;
    uint32_t measured_cap;
    int rc;
    if (!cal) return CAL_ERR_PARAM;
    if (ref_len_mm < CAL_MIN_LEN_MM || ref_len_mm > CAL_MAX_LEN_MM ||
        cal->c0_centi_pf_m < CAL_MIN_C0_CENTI_PF_M ||
        cal->c0_centi_pf_m > CAL_MAX_C0_CENTI_PF_M) return CAL_ERR_RANGE;
    if (!freq_deci_valid(freq_deci_hz) || !freq_deci_valid(cal->f_empty_deci_hz))
        return CAL_ERR_NO_FREQ;
    f = freq_deci_hz * 0.1;
    empty = cal->f_empty_deci_hz * 0.1;
    delta = 1.0 / (f * f) - 1.0 / (empty * empty);
    if (delta <= 0.0) return CAL_ERR_RANGE;
    rc = cable_cal_freq_to_cap_deci_pf(cal, freq_deci_hz, &measured_cap);
    if (rc != CAL_OK) return rc;
    expected = (double)cal->c0_centi_pf_m * (double)ref_len_mm / 100000.0;
    cal->k_len_pf_hz2 = expected / delta;
    cal->ref_len_mm = ref_len_mm;
    cal->last_cal_freq_hz = (freq_deci_hz + 5UL) / 10UL;
    cal->last_cal_cap_deci_pf = measured_cap;
    cal->cap_unit_cal = 1U;
    cal->state = CAL_STATE_SINGLE;
    return CAL_OK;
}

int cable_cal_adc_to_res_mohm(const CableCal *cal, uint32_t adc1_raw, uint32_t adc2_raw,
                              uint32_t length_mm, uint32_t *out_raw_mohm,
                              uint32_t *out_net_mohm, uint8_t *out_is_open)
{
    uint32_t diff;
    uint64_t r_raw;
    uint64_t r_cable;
    uint64_t r_sub;

    if (!cal || !out_raw_mohm || !out_net_mohm || !out_is_open) {
        return CAL_ERR_PARAM;
    }
    *out_raw_mohm = 0UL;
    *out_net_mohm = 0UL;
    *out_is_open = 0U;

    /* Supply or VREF+ missing check (16-bit full scale = 65535; < 1000 ~ < 50 mV) */
    if (adc1_raw < 1000UL) {
        return CAL_ERR_NO_SIGNAL;
    }

    /* Ratio >= 95% -> R >= 19 * Rs (>= 380 ohm for Rs = 20 ohm) => Open or Capacitive load */
    if (adc2_raw >= adc1_raw || ((uint64_t)adc2_raw * 100ULL) >= ((uint64_t)adc1_raw * 95ULL)) {
        *out_is_open = 1U;
        return CAL_OK;
    }

    diff = adc1_raw - adc2_raw;
    r_raw = ((uint64_t)cal->rs_mohm * (uint64_t)adc2_raw + (uint64_t)(diff / 2UL)) / (uint64_t)diff;
    r_cable = ((uint64_t)cal->r0_mohm_m * (uint64_t)length_mm + 500ULL) / 1000ULL;
    r_sub = (uint64_t)cal->r_zero_mohm + r_cable;

    *out_raw_mohm = (r_raw > 0xFFFFFFFFULL) ? 0xFFFFFFFFUL : (uint32_t)r_raw;
    if (r_raw > r_sub) {
        uint64_t r_net = r_raw - r_sub;
        *out_net_mohm = (r_net > 0xFFFFFFFFULL) ? 0xFFFFFFFFUL : (uint32_t)r_net;
    } else {
        *out_net_mohm = 0UL;
    }
    return CAL_OK;
}

int cable_cal_set_speed(CableCal *cal, uint32_t speed_m_s)
{
    if (!cal) {
        return CAL_ERR_PARAM;
    }
    if (speed_m_s < CAL_MIN_SPEED_M_S || speed_m_s > CAL_MAX_SPEED_M_S) {
        return CAL_ERR_RANGE;
    }
    cal->speed_m_s = speed_m_s;
    return CAL_OK;
}

int cable_cal_classify_load(const CableCal *cal, const CableLoadInput *in, CableLoadResult *out)
{
    uint32_t r_raw = 0UL;
    uint32_t r_net = 0UL;
    uint8_t is_open = 0U;
    double f_empty;
    double f_load;
    double c_tot_pf;
    double c_base_pf;
    double delta_pf;
    int rc;

    if (!cal || !in || !out) {
        return CAL_ERR_PARAM;
    }
    memset(out, 0, sizeof(*out));

    /* Step 1: DC divider check (Rs = 20 ohm). A < 150 ohm resistor is detected directly
     * without requiring LM393 oscillation (since 10..30 ohm damps the LC tank). */
    rc = cable_cal_adc_to_res_mohm(cal, in->adc1_raw, in->adc2_raw, in->cable_len_mm,
                                   &r_raw, &r_net, &is_open);
    if (rc != CAL_OK) {
        return rc;
    }
    if (!is_open && r_raw < CAL_LOAD_RES_MAX_MOHM) {
        out->type = LOAD_TYPE_RES;
        out->res_raw_mohm = r_raw;
        out->res_net_mohm = r_net;
        return CAL_OK;
    }

    /* Step 2: DC open -> classify Capacitive load (100..300 pF) vs Open circuit via LM393 */
    if (!in->load_freq_valid || !freq_deci_valid(in->load_freq_deci_hz) ||
        !freq_deci_valid(cal->f_empty_deci_hz)) {
        return CAL_ERR_NO_FREQ;
    }

    f_empty = (double)cal->f_empty_deci_hz * 0.1;
    f_load = (double)in->load_freq_deci_hz * 0.1;
    c_tot_pf = cal->k_lc_pf_hz2 * (1.0 / (f_load * f_load) - 1.0 / (f_empty * f_empty));

    /* Double insurance baseline: prefer real open-circuit frequency measured on this cable,
     * and fall back to calibrated unit capacitance c0 * L when open_freq is unavailable. */
    if (in->open_freq_deci_hz != 0UL) {
        double f_open = (double)in->open_freq_deci_hz * 0.1;
        if (!freq_deci_valid(in->open_freq_deci_hz)) return CAL_ERR_NO_FREQ;
        out->used_measured_c0 = 1U;
        c_base_pf = cal->k_lc_pf_hz2 * (1.0 / (f_open * f_open) - 1.0 / (f_empty * f_empty));
        delta_pf = cal->k_lc_pf_hz2 * (1.0 / (f_load * f_load) - 1.0 / (f_open * f_open));
    } else {
        out->used_measured_c0 = 0U;
        c_base_pf = ((double)cal->c0_centi_pf_m * 0.01) * ((double)in->cable_len_mm * 0.001);
        delta_pf = c_tot_pf - c_base_pf;
    }

    if (delta_pf < -1000.0 || delta_pf > 100000.0 || c_tot_pf > 100000.0) {
        return CAL_ERR_RANGE;
    }

    out->total_cap_deci_pf = (c_tot_pf > 0.0) ? (uint32_t)(c_tot_pf * 10.0 + 0.5) : 0UL;
    out->base_cap_deci_pf = (c_base_pf > 0.0) ? (uint32_t)(c_base_pf * 10.0 + 0.5) : 0UL;
    out->delta_cap_deci_pf = (delta_pf >= 0.0)
                           ? (int32_t)(delta_pf * 10.0 + 0.5)
                           : -(int32_t)((-delta_pf) * 10.0 + 0.5);

    if (out->delta_cap_deci_pf >= (int32_t)CAL_LOAD_CAP_MIN_DECI_PF) {
        out->type = LOAD_TYPE_CAP;
        out->load_cap_deci_pf = (uint32_t)out->delta_cap_deci_pf;
    } else {
        out->type = LOAD_TYPE_OPEN;
        out->load_cap_deci_pf = 0UL;
    }
    return CAL_OK;
}

int cable_cal_set_t0(CableCal *cal, int64_t t0_ps)
{
    if (!cal) {
        return CAL_ERR_PARAM;
    }
    if (t0_ps < CAL_MIN_T0_PS || t0_ps > CAL_MAX_T0_PS) {
        return CAL_ERR_RANGE;
    }
    cal->t0_ps = t0_ps;
    return CAL_OK;
}

int cable_cal_set_c0(CableCal *cal, uint32_t c0_centi_pf_m)
{
    if (!cal) {
        return CAL_ERR_PARAM;
    }
    if (c0_centi_pf_m < CAL_MIN_C0_CENTI_PF_M || c0_centi_pf_m > CAL_MAX_C0_CENTI_PF_M) {
        return CAL_ERR_RANGE;
    }
    cal->c0_centi_pf_m = c0_centi_pf_m;
    cal->cap_unit_cal = 1U;
    return CAL_OK;
}

int cable_cal_set_rs(CableCal *cal, uint32_t rs_mohm)
{
    if (!cal) {
        return CAL_ERR_PARAM;
    }
    if (rs_mohm < CAL_MIN_RS_MOHM || rs_mohm > CAL_MAX_RS_MOHM) {
        return CAL_ERR_RANGE;
    }
    cal->rs_mohm = rs_mohm;
    return CAL_OK;
}

int cable_cal_set_r_zero(CableCal *cal, uint32_t r_zero_mohm)
{
    if (!cal) {
        return CAL_ERR_PARAM;
    }
    if (r_zero_mohm > CAL_MAX_R_ZERO_MOHM) {
        return CAL_ERR_RANGE;
    }
    cal->r_zero_mohm = r_zero_mohm;
    return CAL_OK;
}

int cable_cal_set_r0(CableCal *cal, uint32_t r0_mohm_m)
{
    if (!cal) {
        return CAL_ERR_PARAM;
    }
    if (r0_mohm_m > CAL_MAX_R0_MOHM_M) {
        return CAL_ERR_RANGE;
    }
    cal->r0_mohm_m = r0_mohm_m;
    return CAL_OK;
}
