/* Host unit tests for pure-C cable_cal calibration & conversion engine. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../User/cable_cal.h"

static unsigned checks;
#define CHECK(e) do { assert(e); ++checks; } while (0)

static void test_defaults_and_single_10m_cal(void)
{
    CableCal cal;
    cable_cal_init(&cal);

    CHECK(cal.state == CAL_STATE_NONE);
    CHECK(cal.ref_len_mm == 10000UL);
    CHECK(cal.speed_m_s == 192750648UL);
    CHECK(cal.t0_ps == 0LL);
    CHECK(cal.f_empty_hz == 508832UL);
    CHECK(cal.f_empty_deci_hz == 5088318UL && cal.cap_zero_cal == 1U);
    CHECK(cal.rs_mohm == 20000UL);

    /* Default uncalibrated 10.00 m @ 103.761 ns */
    CHECK(cable_cal_ps_to_length_mm(&cal, 103761LL) == 10000UL);

    /* Single-point 10 m open calibration with t0 = 0 -> vp = 200,000,000 m/s for dt = 100 ns */
    CHECK(cable_cal_apply_single_tdc(&cal, 10000UL, 100000LL) == CAL_OK);
    CHECK(cal.state == CAL_STATE_SINGLE);
    CHECK(cal.speed_m_s == 200000000UL);
    CHECK(cable_cal_ps_to_length_mm(&cal, 50000LL) == 5000UL);

    /* With fixed hardware t0 = 3760 ps and 10 m @ 103,760 ps -> vp = 200,000,000 m/s */
    CHECK(cable_cal_set_t0(&cal, 3760LL) == CAL_OK);
    CHECK(cable_cal_apply_single_tdc(&cal, 10000UL, 103760LL) == CAL_OK);
    CHECK(cal.speed_m_s == 200000000UL);
    /* Verify 50 cm short cable accuracy with t0 subtracted: dt = 5000 + 3760 = 8760 ps -> 500 mm */
    CHECK(cable_cal_ps_to_length_mm(&cal, 8760LL) == 500UL);

    /* Reject out-of-range inputs without corrupting previous cal */
    CHECK(cable_cal_apply_single_tdc(&cal, 10000UL, 3000LL) == CAL_ERR_RANGE);
    CHECK(cable_cal_apply_single_tdc(&cal, 10000UL, 5000000LL) == CAL_ERR_RANGE);
    CHECK(cal.speed_m_s == 200000000UL);
}

static void test_two_point_open_calibration(void)
{
    CableCal cal;
    cable_cal_init(&cal);

    /* Point 2 before Point 1 rejected */
    CHECK(cable_cal_finish_two_point(&cal, 10000UL, 103760LL, 0UL) == CAL_ERR_NO_PT1);

    /* True cable: vp = 198,000,000 m/s, t0 = 4200 ps, c0 = 100.0 pF/m, f_empty = 514000 Hz
     * L1 = 1.00 m -> dt1 = 10101 + 4200 = 14301 ps; C1 = 100 pF -> f1 = 490300 Hz (4903000 deci-Hz)
     * L2 = 10.00 m -> dt2 = 101010 + 4200 = 105210 ps; C2 = 1000 pF -> f2 = 364100 Hz (3641000 deci-Hz)
     */
    CHECK(cable_cal_set_point1(&cal, 1000UL, 14301LL, 4903000UL) == CAL_OK);
    CHECK(cal.pt1_valid == 1U);
    CHECK(cable_cal_finish_two_point(&cal, 10000UL, 105210LL, 3641000UL) == CAL_OK);
    CHECK(cal.state == CAL_STATE_TWO_POINT);
    CHECK(cal.pt1_valid == 0U);
    CHECK(cal.speed_m_s >= 197990000UL && cal.speed_m_s <= 198010000UL);
    CHECK(cal.t0_ps >= 4195LL && cal.t0_ps <= 4205LL);
    CHECK(cal.cap_unit_cal == 1U);
    CHECK(cal.c0_centi_pf_m >= 9950UL && cal.c0_centi_pf_m <= 10150UL);

    /* Verify 50 cm short cable reads 500 mm +/- 1 mm */
    {
        uint32_t l50 = cable_cal_ps_to_length_mm(&cal, 5051LL + 4200LL);
        CHECK(l50 >= 499UL && l50 <= 501UL);
    }

    /* Order independent: long cable first, short cable second */
    CHECK(cable_cal_set_point1(&cal, 10000UL, 105210LL, 0UL) == CAL_OK);
    CHECK(cable_cal_finish_two_point(&cal, 1000UL, 14301LL, 0UL) == CAL_OK);
    CHECK(cal.speed_m_s >= 197990000UL && cal.speed_m_s <= 198010000UL);
    CHECK(cal.t0_ps >= 4195LL && cal.t0_ps <= 4205LL);

    /* Reject identical lengths or inverted time */
    CHECK(cable_cal_set_point1(&cal, 1000UL, 14301LL, 0UL) == CAL_OK);
    CHECK(cable_cal_finish_two_point(&cal, 1050UL, 15000LL, 0UL) == CAL_ERR_RANGE);
    CHECK(cable_cal_finish_two_point(&cal, 10000UL, 10000LL, 0UL) == CAL_ERR_RANGE);
}

static void test_lm393_11pt_bench_and_c0_cal(void)
{
    CableCal cal;
    uint32_t cap = 0UL;
    cable_cal_init(&cal);

    /* User's real LM393 bench measurements: 0 pF @ 514.0 kHz, 100 pF @ 490.5 kHz,
     * 220 pF @ 465.5 kHz, 330 pF @ 446.6 kHz, 1000 pF @ 373.0 kHz */
    CHECK(cable_cal_set_empty_freq(&cal, 5140000UL) == CAL_OK);
    CHECK(cal.cap_zero_cal == 1U && cal.f_empty_hz == 514000UL);

    CHECK(cable_cal_freq_to_cap_deci_pf(&cal, 5140000UL, &cap) == CAL_OK && cap == 0UL);

    CHECK(cable_cal_freq_to_cap_deci_pf(&cal, 4905000UL, &cap) == CAL_OK);
    CHECK(cap >= 950UL && cap <= 1030UL); /* ~98.9 pF vs 100 pF */

    CHECK(cable_cal_freq_to_cap_deci_pf(&cal, 4655000UL, &cap) == CAL_OK);
    CHECK(cap >= 2150UL && cap <= 2260UL); /* ~220.9 pF vs 220 pF */

    CHECK(cable_cal_freq_to_cap_deci_pf(&cal, 4466000UL, &cap) == CAL_OK);
    CHECK(cap >= 3220UL && cap <= 3350UL); /* ~327.1 pF vs 330 pF */

    CHECK(cable_cal_freq_to_cap_deci_pf(&cal, 3730000UL, &cap) == CAL_OK);
    CHECK(cap >= 8800UL && cap <= 9500UL); /* ~905.9 pF on 10 m / 1 nF */

    /* Apply single-point 10 m cable unit capacitance calibration using 364.1 kHz (~1000 pF) */
    CHECK(cable_cal_apply_single_cap(&cal, 10000UL, 3641000UL) == CAL_OK);
    CHECK(cal.cap_unit_cal == 1U);
    CHECK(cal.c0_centi_pf_m >= 9950UL && cal.c0_centi_pf_m <= 10100UL);

    /* Differential load capacitance: open 10m @ 373.0 kHz -> +220 pF load @ 353.3 kHz */
    CHECK(cable_cal_freq_diff_to_cap_deci_pf(&cal, 3730000UL, 3533000UL, &cap) == CAL_OK);
    CHECK(cap >= 2100UL && cap <= 2300UL);

    /* Reject 0 Hz / out-of-range frequency */
    CHECK(cable_cal_freq_to_cap_deci_pf(&cal, 0UL, &cap) == CAL_ERR_NO_SIGNAL);
    CHECK(cable_cal_apply_single_cap(&cal, 10000UL, 0UL) == CAL_ERR_NO_SIGNAL);
}

static void test_dc_divider_rs20_resistance(void)
{
    CableCal cal;
    uint32_t r_raw = 0UL, r_net = 0UL;
    uint8_t is_open = 0U;

    cable_cal_init(&cal);
    CHECK(cal.rs_mohm == 20000UL);

    /* Missing VREF+ or power -> error */
    CHECK(cable_cal_adc_to_res_mohm(&cal, 500UL, 250UL, 10000UL, &r_raw, &r_net, &is_open) == CAL_ERR_NO_SIGNAL);

    /* Open circuit or capacitive load (U2 >= 95% U1) */
    CHECK(cable_cal_adc_to_res_mohm(&cal, 60000UL, 59500UL, 10000UL, &r_raw, &r_net, &is_open) == CAL_OK);
    CHECK(is_open == 1U);

    /* Default power-on R_zero subtraction (2.120 ohm) */
    CHECK(cal.r_zero_mohm == CAL_DEFAULT_R_ZERO_MOHM);
    CHECK(cable_cal_adc_to_res_mohm(&cal, 60000UL, 30000UL, 10000UL, &r_raw, &r_net, &is_open) == CAL_OK);
    CHECK(is_open == 0U && r_raw == 20000UL && r_net == (20000UL - CAL_DEFAULT_R_ZERO_MOHM));

    /* Zero-offset check: Rs = 20 ohm, Rx = 20 / 10 / 30 ohm */
    CHECK(cable_cal_set_r_zero(&cal, 0UL) == CAL_OK);
    CHECK(cable_cal_adc_to_res_mohm(&cal, 60000UL, 30000UL, 10000UL, &r_raw, &r_net, &is_open) == CAL_OK);
    CHECK(is_open == 0U && r_raw == 20000UL && r_net == 20000UL);

    /* Rs = 20 ohm, Rx = 10 ohm -> U2 = U1 / 3 */
    CHECK(cable_cal_adc_to_res_mohm(&cal, 60000UL, 20000UL, 10000UL, &r_raw, &r_net, &is_open) == CAL_OK);
    CHECK(is_open == 0U && r_raw == 10000UL && r_net == 10000UL);

    /* Rs = 20 ohm, Rx = 30 ohm -> U2 = 3/5 * U1 */
    CHECK(cable_cal_adc_to_res_mohm(&cal, 60000UL, 36000UL, 10000UL, &r_raw, &r_net, &is_open) == CAL_OK);
    CHECK(is_open == 0U && r_raw == 30000UL && r_net == 30000UL);

    /* Subtract R_zero = 0.400 ohm and r0 = 0.060 ohm/m on 10 m cable (= 0.600 ohm -> total 1.000 ohm) */
    CHECK(cable_cal_set_r_zero(&cal, 400UL) == CAL_OK);
    CHECK(cable_cal_set_r0(&cal, 60UL) == CAL_OK);
    CHECK(cable_cal_adc_to_res_mohm(&cal, 60000UL, 20000UL, 10000UL, &r_raw, &r_net, &is_open) == CAL_OK);
    CHECK(is_open == 0U && r_raw == 10000UL && r_net == 9000UL);
}

static void test_load_classification_res_cap_open(void)
{
    CableCal cal;
    CableLoadInput in;
    CableLoadResult out;

    cable_cal_init(&cal);
    /* Historical load fixtures use the earlier 514 kHz empty-port reference. */
    CHECK(cable_cal_set_empty_freq(&cal, 5140000UL) == CAL_OK);

    /* 1. Resistive loads (10, 20, 30 ohm) fast-path without requiring valid LM393 oscillation */
    memset(&in, 0, sizeof(in));
    in.cable_len_mm = 10000UL;
    in.open_freq_deci_hz = 3641000UL;
    in.adc1_raw = 60000UL;
    in.adc2_raw = 20000UL; /* R_raw = 10.000 ohm, R_net = 10.000 - R_zero */
    in.load_freq_valid = 0U;
    CHECK(cable_cal_classify_load(&cal, &in, &out) == CAL_OK);
    CHECK(out.type == LOAD_TYPE_RES && out.res_net_mohm == (10000UL - CAL_DEFAULT_R_ZERO_MOHM));

    in.adc2_raw = 30000UL; /* R_raw = 20.000 ohm, R_net = 20.000 - R_zero */
    CHECK(cable_cal_classify_load(&cal, &in, &out) == CAL_OK);
    CHECK(out.type == LOAD_TYPE_RES && out.res_net_mohm == (20000UL - CAL_DEFAULT_R_ZERO_MOHM));

    in.adc2_raw = 36000UL; /* R_raw = 30.000 ohm, R_net = 30.000 - R_zero */
    CHECK(cable_cal_classify_load(&cal, &in, &out) == CAL_OK);
    CHECK(out.type == LOAD_TYPE_RES && out.res_net_mohm == (30000UL - CAL_DEFAULT_R_ZERO_MOHM));

    /* 2. Capacitive loads (100 pF, 220 pF, 300 pF) subtracting measured open_freq_deci_hz */
    in.adc2_raw = 59800UL; /* DC open */
    in.load_freq_valid = 1U;
    in.load_freq_deci_hz = 3553428UL; /* 10m open (364.1 kHz, 1000.6 pF) + 100.0 pF */
    CHECK(cable_cal_classify_load(&cal, &in, &out) == CAL_OK);
    CHECK(out.type == LOAD_TYPE_CAP && out.used_measured_c0 == 1U);
    CHECK(out.load_cap_deci_pf >= 990UL && out.load_cap_deci_pf <= 10100UL);

    in.load_freq_deci_hz = 3456271UL; /* + 220.0 pF */
    CHECK(cable_cal_classify_load(&cal, &in, &out) == CAL_OK);
    CHECK(out.type == LOAD_TYPE_CAP && out.used_measured_c0 == 1U);
    CHECK(out.load_cap_deci_pf >= 2190UL && out.load_cap_deci_pf <= 2210UL);

    in.load_freq_deci_hz = 3395869UL; /* + 300.0 pF */
    CHECK(cable_cal_classify_load(&cal, &in, &out) == CAL_OK);
    CHECK(out.type == LOAD_TYPE_CAP && out.used_measured_c0 == 1U);
    CHECK(out.load_cap_deci_pf >= 2990UL && out.load_cap_deci_pf <= 3010UL);

    /* 3. Fallback to calibrated c0 * L when open_freq_deci_hz == 0 */
    CHECK(cable_cal_set_c0(&cal, 10000UL) == CAL_OK);
    in.open_freq_deci_hz = 0UL;
    in.load_freq_deci_hz = 3456271UL; /* C_tot ~ 1220.6 pF - (100.0 pF/m * 10 m) = 220.6 pF */
    CHECK(cable_cal_classify_load(&cal, &in, &out) == CAL_OK);
    CHECK(out.type == LOAD_TYPE_CAP && out.used_measured_c0 == 0U && out.base_cap_deci_pf == 10000UL);
    CHECK(out.load_cap_deci_pf >= 2190UL && out.load_cap_deci_pf <= 2220UL);

    /* 4. Open circuit (< 45.0 pF threshold, both positive & slightly negative jitter) */
    in.open_freq_deci_hz = 3641000UL;
    in.load_freq_deci_hz = 3639000UL; /* +2.2 pF drift */
    CHECK(cable_cal_classify_load(&cal, &in, &out) == CAL_OK);
    CHECK(out.type == LOAD_TYPE_OPEN && out.load_cap_deci_pf == 0UL);

    in.load_freq_deci_hz = 3643000UL; /* -2.2 pF drift */
    CHECK(cable_cal_classify_load(&cal, &in, &out) == CAL_OK);
    CHECK(out.type == LOAD_TYPE_OPEN && out.delta_cap_deci_pf < 0 && out.load_cap_deci_pf == 0UL);

    /* 5. Bare component on BNC (L = 0, bench 220 pF @ 465.5 kHz) */
    in.cable_len_mm = 0UL;
    in.open_freq_deci_hz = 0UL;
    in.load_freq_deci_hz = 4655000UL;
    CHECK(cable_cal_classify_load(&cal, &in, &out) == CAL_OK);
    CHECK(out.type == LOAD_TYPE_CAP && out.base_cap_deci_pf == 0UL);
    CHECK(out.load_cap_deci_pf >= 2150UL && out.load_cap_deci_pf <= 2260UL);

    /* 6. Error guards: missing VREF+ and missing LM393 frequency */
    in.adc1_raw = 400UL;
    CHECK(cable_cal_classify_load(&cal, &in, &out) == CAL_ERR_NO_SIGNAL);
    in.adc1_raw = 60000UL;
    in.load_freq_valid = 0U;
    CHECK(cable_cal_classify_load(&cal, &in, &out) == CAL_ERR_NO_FREQ);
}

static void test_capacitance_length_and_known_rate_calibration(void)
{
    CableCal cal, saved;
    uint32_t mm = 999UL;
    uint32_t cap;
    cable_cal_init(&cal);
    CHECK(cal.c0_centi_pf_m == 9647UL);
    CHECK(cable_cal_freq_to_cap_deci_pf(&cal, 5088318UL, &cap) == CAL_OK && cap == 0UL);
    CHECK(cable_cal_set_empty_freq(&cal, 5100001UL) == CAL_OK);
    CHECK(cal.f_empty_deci_hz == 5100001UL);
    cable_cal_init(&cal);
    CHECK(cal.f_empty_deci_hz == 5088318UL && cal.cap_zero_cal);
    CHECK(cable_cal_cap_to_length_mm(&cal, 9647UL, &mm) == CAL_OK && mm == 10000UL);
    CHECK(cable_cal_cap_to_length_mm(&cal, 965UL, &mm) == CAL_OK && mm == 1000UL);
    CHECK(cable_cal_cap_to_length_mm(&cal, 289UL, &mm) == CAL_OK && mm == 300UL);
    CHECK(cable_cal_cap_to_length_mm(&cal, 0UL, &mm) == CAL_OK && mm == 0UL);
    CHECK(cable_cal_cap_to_length_mm(&cal, 48235UL, &mm) == CAL_OK && mm == 50000UL);
    CHECK(cable_cal_cap_to_length_mm(&cal, 50000UL, &mm) == CAL_ERR_RANGE && mm == 0UL);
    CHECK(cable_cal_cap_to_length_mm(&cal, 0xFFFFFFFFUL, &mm) == CAL_ERR_RANGE);
    CHECK(cable_cal_cap_to_length_mm(NULL, 100UL, &mm) == CAL_ERR_PARAM);
    CHECK(cable_cal_cap_to_length_mm(&cal, 100UL, NULL) == CAL_ERR_PARAM);
    cal.c0_centi_pf_m = 0UL;
    CHECK(cable_cal_cap_to_length_mm(&cal, 100UL, &mm) == CAL_ERR_RANGE);
    cable_cal_init(&cal);
    CHECK(cable_cal_set_empty_freq(&cal, 5140000UL) == CAL_OK);
    CHECK(cable_cal_apply_known_cap_reference(&cal, 10000UL, 3730000UL) == CAL_OK);
    CHECK(cal.c0_centi_pf_m == 9647UL && cal.cap_unit_cal && cal.cap_zero_cal);
    CHECK(cable_cal_freq_to_cap_deci_pf(&cal, 3730000UL, &cap) == CAL_OK && cap == 9059UL);
    CHECK(cal.last_cal_cap_deci_pf == cap);
    CHECK(cable_cal_freq_to_raw_length_mm(&cal, 3730000UL, &mm) == CAL_OK && mm == 10000UL);
    saved = cal;
    CHECK(cable_cal_apply_known_cap_reference(&cal, 10000UL, 5140000UL) == CAL_ERR_RANGE);
    CHECK(memcmp(&cal, &saved, sizeof(cal)) == 0);
    CHECK(cable_cal_apply_known_cap_reference(&cal, 0UL, 3730000UL) == CAL_ERR_RANGE);
    CHECK(cable_cal_apply_known_cap_reference(&cal, 10000UL, 0UL) == CAL_ERR_NO_FREQ);
    CHECK(cable_cal_set_c0(&cal, 10000UL) == CAL_OK);
    CHECK(cable_cal_cap_to_length_mm(&cal, 10000UL, &mm) == CAL_OK && mm == 10000UL);
}

static void test_default_long_cable(void)
{
    /* 19.6 m 开路线，两批实测频率（0.1 Hz），使用上电默认值。 */
    static const uint32_t freq[] = {
        3005210, 3005104, 3005058, 3017009, 3017197, 3017140
    };
    CableCal cal;
    uint32_t raw, mm;
    size_t i;
    cable_cal_init(&cal);
    CHECK(cal.k_lc_pf_hz2 == 2.6625e14);
    for (i = 0; i < sizeof(freq) / sizeof(freq[0]); ++i) {
        CHECK(cable_cal_freq_to_raw_length_mm(&cal, freq[i], &raw) == CAL_OK);
        CHECK(cable_cal_correct_length_mm(&cal, raw, &mm) == CAL_OK);
        CHECK(abs((int)mm - 19600) <= 196);
    }
}

static void test_piecewise_length(void)
{
    static const struct { uint32_t raw, corrected; } cases[] = {
        {0, 0}, {1, 1}, {331, 366}, {632, 670}, {999, 1078}, {1000, 1079},
        {1001, 1080}, {7599, 8196}, {7600, 8198}, {7601, 8199}, {8200, 8649},
        {8800, 9099}, {9999, 9999}, {10000, 10000}, {10001, 10001},
        {10042, 10043}, {19340, 19600}, {19426, 19688}, {48917, 50000}
    };
    static const uint32_t rejected[] = {48918, 50000, 50001, UINT32_MAX};
    CableCal cal;
    uint32_t mm;
    size_t i;
    cable_cal_init(&cal);
    cal.k_len_pf_hz2 = 2.6625e14;  /* Reference scale for the raw short-cable knots. */
    CHECK(cable_cal_correct_length_mm(&cal, 1, NULL) == CAL_ERR_PARAM);
    CHECK(cable_cal_correct_length_mm(NULL, 1, &mm) == CAL_ERR_PARAM);
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        mm = UINT32_MAX;
        CHECK(cable_cal_correct_length_mm(&cal, cases[i].raw, &mm) == CAL_OK);
        CHECK(mm == cases[i].corrected);
    }
    for (i = 0; i < sizeof(rejected) / sizeof(rejected[0]); ++i) {
        mm = UINT32_MAX;
        CHECK(cable_cal_correct_length_mm(&cal, rejected[i], &mm) == CAL_ERR_RANGE);
        CHECK(mm == 0);
    }
}

static void test_short_fit(void)
{
    /* 12 月 25 日原始频率回放，前两根和后两根使用了不同的 K。 */
    static const struct {
        uint32_t freq[3], empty, raw_mm, expected_mm;
        double k;
    } samples[] = {
        {{5020050, 5020040, 5020030}, 5091391, 283, 314, 2.58297e14},
        {{5002570, 5002550, 5002560}, 5091329, 358, 416, 2.58297e14},
        {{4978840, 4978840, 4978860}, 5091251, 474, 520, 2.6625e14},
        {{4909642, 4909642, 4909622}, 5091251, 790, 820, 2.6625e14}
    };
    static const double scales[] = {0.90, 0.97, 1.0, 1.08};
    CableCal cal;
    uint32_t raw, mm, prev;
    size_t i, j, n;
    for (i = 0; i < sizeof(samples)/sizeof(samples[0]); ++i) {
        cable_cal_init(&cal);
        cal.k_len_pf_hz2 = samples[i].k;
        for (j = 0; j < 2; ++j) {
            /* The second pass simulates CALZERO using nearby empty readings. */
            if (j) CHECK(cable_cal_set_empty_freq(&cal, samples[i].empty) == CAL_OK);
            for (n = 0; n < 3; ++n) {
                CHECK(cable_cal_freq_to_raw_length_mm(&cal, samples[i].freq[n], &raw) == CAL_OK);
                if (!j) CHECK(raw == samples[i].raw_mm);
                CHECK(cable_cal_correct_length_mm(&cal, raw, &mm) == CAL_OK);
                CHECK(abs((int)mm - (int)samples[i].expected_mm) <= (j ? 1 : 0));
            }
        }
    }
    for (i = 0; i < sizeof(scales)/sizeof(scales[0]); ++i) {
        cable_cal_init(&cal);
        cal.k_len_pf_hz2 = 2.6625e14 * scales[i];
        for (j = 0; j < 2; ++j) {
            if (j) CHECK(cable_cal_set_empty_freq(&cal, 5091251UL) == CAL_OK);
            CHECK(cable_cal_short_fit_enabled(&cal));
            prev = 0;
            for (raw = 0; raw <= 1001; ++raw) {
                assert(cable_cal_correct_length_mm(&cal, raw, &mm) == CAL_OK);
                assert(mm >= prev && mm - prev <= 2);
                if (raw == 0) assert(mm == 0);
                prev = mm;
            }
            CHECK(prev == 1080);
        }
    }
    cal.k_len_pf_hz2 = 2.0 * CAL_DEFAULT_K_LEN_PF_HZ2;
    CHECK(!cable_cal_short_fit_enabled(&cal));
    CHECK(cable_cal_correct_length_mm(&cal, 500, &mm) == CAL_OK && mm == 500);
    cable_cal_init(&cal);
    CHECK(cable_cal_set_c0(&cal, 10123) == CAL_OK);
    CHECK(!cable_cal_short_fit_enabled(&cal));
    CHECK(cable_cal_correct_length_mm(&cal, 500, &mm) == CAL_OK && mm == 500);
}

int main(void)
{
    test_default_long_cable();
    test_short_fit();
    test_piecewise_length();
    test_capacitance_length_and_known_rate_calibration();
    test_defaults_and_single_10m_cal();
    test_two_point_open_calibration();
    test_lm393_11pt_bench_and_c0_cal();
    test_dc_divider_rs20_resistance();
    test_load_classification_res_cap_open();
    printf("PASS: %u cable_cal unit checks (host only).\n", checks);
    return 0;
}
