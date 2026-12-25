/* Pure-C HAL-independent calibration store and physical conversion engine
 * for CoaxCable length (TDC-GP22), open/load capacitance (LM393 LC oscillator),
 * and load resistance (DC divider with Rs = 20 ohm).
 */
#ifndef CABLE_CAL_H
#define CABLE_CAL_H

#include <stdint.h>

#define CAL_DEFAULT_REF_LEN_MM      10000UL      /* Default calibration cable: 10.00 m */
#define CAL_DEFAULT_SPEED_M_S       192750648UL  /* 1.9275e8 m/s (10.00 m @ 103.761 ns, t0 = 0) */
#define CAL_DEFAULT_T0_PS           0LL          /* Fixed TDC path delay in ps */
#define CAL_DEFAULT_K_LC_PF_HZ2     2.6625e14    /* Fitted from 11-point LM393 bench data */
#define CAL_DEFAULT_K_LEN_PF_HZ2    2.60325e14   /* 19.6 m open cable, two runs; length only */
#define CAL_DEFAULT_F_EMPTY_DECI_HZ 5088318UL    /* User measured open port: 508831.8 Hz */
#define CAL_DEFAULT_F_EMPTY_HZ      ((CAL_DEFAULT_F_EMPTY_DECI_HZ + 5UL) / 10UL)
#define CAL_DEFAULT_C0_CENTI_PF_M    9647UL       /* Measured 96.47 pF/m = 0.9647 pF/cm */
#define CAL_DEFAULT_RS_MOHM         20000UL      /* Standard series resistor Rs = 20.000 ohm */
#define CAL_DEFAULT_R_ZERO_MOHM     2120UL       /* Measured residual relay+wire+BNC+cable R_zero (2.120 ohm) */
#define CAL_DEFAULT_R0_MOHM_M       0UL          /* Cable loop DC resistance (mOhm/m) */

#define CAL_MIN_LEN_MM              100UL        /* 10.0 cm */
#define CAL_MAX_LEN_MM              50000UL      /* 50.0 m */
#define CAL_MIN_TWO_PT_SPAN_MM      200UL        /* Minimum |L2 - L1| for 2-pt calibration */
#define CAL_MIN_SPEED_M_S           10000000UL   /* 1.0e7 m/s */
#define CAL_MAX_SPEED_M_S           300000000UL  /* 3.0e8 m/s */
#define CAL_MIN_T0_PS               (-100000LL)  /* -100.0 ns */
#define CAL_MAX_T0_PS               200000LL     /* +200.0 ns */
#define CAL_MIN_FREQ_HZ             50000UL      /* 50 kHz */
#define CAL_MAX_FREQ_HZ             2000000UL    /* 2 MHz */
#define CAL_MIN_C0_CENTI_PF_M        1000UL       /* 10.00 pF/m */
#define CAL_MAX_C0_CENTI_PF_M        50000UL      /* 500.00 pF/m */
#define CAL_MIN_RS_MOHM             1000UL       /* 1.000 ohm */
#define CAL_MAX_RS_MOHM             1000000UL    /* 1000.000 ohm */
#define CAL_MAX_R_ZERO_MOHM         20000UL      /* 20.000 ohm */
#define CAL_MAX_R0_MOHM_M           5000UL       /* 5.000 ohm/m */

#define CAL_LOAD_RES_MAX_MOHM       150000UL     /* < 150.000 ohm -> Resistive load (10..30 ohm spec) */
#define CAL_LOAD_CAP_MIN_DECI_PF    450UL        /* >= 45.0 pF net delta -> Capacitive load (100..300 pF spec) */

typedef enum {
    CAL_OK = 0,
    CAL_ERR_PARAM = -1,
    CAL_ERR_RANGE = -2,
    CAL_ERR_NO_PT1 = -3,
    CAL_ERR_NO_SIGNAL = -4,
    CAL_ERR_NO_FREQ = -5
} CableCalStatus;

typedef enum {
    LOAD_TYPE_NONE = 0,
    LOAD_TYPE_OPEN = 1,
    LOAD_TYPE_RES  = 2,
    LOAD_TYPE_CAP  = 3
} CableLoadType;

typedef struct {
    uint32_t cable_len_mm;        /* Explicit LOAD <length> only, zero for standard/bare */
    uint32_t open_freq_deci_hz;   /* Optional open-circuit LM393 freq (0.1 Hz, 0 if unavail) */
    uint32_t adc1_raw;            /* 16-bit averaged U1 (Rs top) */
    uint32_t adc2_raw;            /* 16-bit averaged U2 (Rs bottom) */
    uint8_t  load_freq_valid;     /* 1 if LM393 square wave measured under load */
    uint32_t load_freq_deci_hz;   /* LM393 frequency under load (0.1 Hz) */
} CableLoadInput;

typedef struct {
    CableLoadType type;
    uint8_t  used_measured_c0;    /* 1 = subtracted measured open_freq, 0 = subtracted c0 * L */
    uint32_t res_raw_mohm;        /* Uncompensated divider resistance (mOhm) */
    uint32_t res_net_mohm;        /* Net terminal resistance RL in mOhm */
    uint32_t total_cap_deci_pf;   /* Total capacitance relative to f_empty (0.1 pF) */
    uint32_t base_cap_deci_pf;    /* Baseline cable open capacitance C0 subtracted (0.1 pF) */
    int32_t  delta_cap_deci_pf;   /* Signed net delta C_total - C0 in 0.1 pF */
    uint32_t load_cap_deci_pf;    /* Net terminal capacitance CL in 0.1 pF */
} CableLoadResult;

typedef enum {
    CAL_STATE_NONE = 0,       /* Default uncalibrated parameters */
    CAL_STATE_SINGLE = 1,     /* Calibrated with 1 known open cable (fixed t0) */
    CAL_STATE_TWO_POINT = 2   /* Calibrated with 2 known open cables (t0 + vp) */
} CableCalState;

typedef struct {
    CableCalState state;
    uint8_t  cap_zero_cal;        /* Valid built-in or measured empty reference */
    uint8_t  cap_unit_cal;        /* 1 if c0_centi_pf_m was calibrated on open cable */
    uint8_t  empty_measured;      /* CALZERO succeeded since init/reset */

    /* Length / TDC calibration */
    uint32_t ref_len_mm;          /* Reference length for single-point cal (default 10000 mm) */
    uint32_t speed_m_s;           /* Wave propagation speed vp (m/s) */
    int64_t  t0_ps;               /* Fixed TDC hardware path delay t0 (ps) */
    uint32_t last_cal_tof_ps;     /* Last calibration round-trip time average (ps) */

    /* Capacitance / LM393 calibration */
    double   k_lc_pf_hz2;         /* Physical scale for open and load capacitance */
    double   k_len_pf_hz2;        /* CAL fits only this length scale */
    uint32_t f_empty_hz;          /* Open BNC port frequency (Hz) */
    uint32_t f_empty_deci_hz;     /* Open BNC port frequency (0.1 Hz) */
    uint32_t c0_centi_pf_m;        /* Cable unit capacitance (0.01 pF/m) */
    uint32_t last_cal_freq_hz;    /* Last calibrated cable LM393 frequency (Hz) */
    uint32_t last_cal_cap_deci_pf;/* Last calibrated cable open capacitance (0.1 pF) */

    /* DC Resistance divider parameters (Rs = 20 ohm) */
    uint32_t rs_mohm;             /* Standard resistor Rs (mOhm, default 20000) */
    uint32_t r_zero_mohm;         /* Residual board+relay+BNC resistance (mOhm) */
    uint32_t r0_mohm_m;           /* Cable loop DC resistance per meter (mOhm/m) */

    /* Two-point open calibration scratchpad */
    uint8_t  pt1_valid;
    uint32_t pt1_len_mm;
    int64_t  pt1_tof_ps;
    uint32_t pt1_freq_deci_hz;
} CableCal;

void cable_cal_init(CableCal *cal);

uint32_t cable_cal_ps_to_length_mm(const CableCal *cal, int64_t tof_ps);
int cable_cal_apply_single_tdc(CableCal *cal, uint32_t ref_len_mm, int64_t tof_ps);
int cable_cal_set_point1(CableCal *cal, uint32_t len_mm, int64_t tof_ps, uint32_t freq_deci_hz);
int cable_cal_finish_two_point(CableCal *cal, uint32_t len2_mm, int64_t tof2_ps, uint32_t freq2_deci_hz);

int cable_cal_set_empty_freq(CableCal *cal, uint32_t freq_deci_hz);
int cable_cal_freq_to_cap_deci_pf(const CableCal *cal, uint32_t freq_deci_hz, uint32_t *out_deci_pf);
int cable_cal_freq_diff_to_cap_deci_pf(const CableCal *cal, uint32_t f_open_deci_hz,
                                       uint32_t f_load_deci_hz, uint32_t *out_deci_pf);
int cable_cal_cap_to_length_mm(const CableCal *cal, uint32_t cap_deci_pf, uint32_t *out_mm);
int cable_cal_freq_to_raw_length_mm(const CableCal *cal, uint32_t freq_deci_hz, uint32_t *out_mm);
int cable_cal_short_fit_enabled(const CableCal *cal);
/* Apply the LM393 piecewise fit once, after converting open capacitance to mm. */
int cable_cal_correct_length_mm(const CableCal *cal, uint32_t raw_mm, uint32_t *out_mm);
int cable_cal_apply_known_cap_reference(CableCal *cal, uint32_t ref_len_mm, uint32_t freq_deci_hz);
int cable_cal_apply_single_cap(CableCal *cal, uint32_t ref_len_mm, uint32_t freq_deci_hz);

int cable_cal_adc_to_res_mohm(const CableCal *cal, uint32_t adc1_raw, uint32_t adc2_raw,
                              uint32_t length_mm, uint32_t *out_raw_mohm,
                              uint32_t *out_net_mohm, uint8_t *out_is_open);
int cable_cal_classify_load(const CableCal *cal, const CableLoadInput *in, CableLoadResult *out);

int cable_cal_set_speed(CableCal *cal, uint32_t speed_m_s);
int cable_cal_set_t0(CableCal *cal, int64_t t0_ps);
int cable_cal_set_c0(CableCal *cal, uint32_t c0_centi_pf_m);
int cable_cal_set_rs(CableCal *cal, uint32_t rs_mohm);
int cable_cal_set_r_zero(CableCal *cal, uint32_t r_zero_mohm);
int cable_cal_set_r0(CableCal *cal, uint32_t r0_mohm_m);

#endif
