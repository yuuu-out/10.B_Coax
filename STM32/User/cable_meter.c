/* LM393 capacitance length acquisition. No GP22 or TIM5 measurement calls. */
#include "cable_meter.h"
#include "coax_hw.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

CableReading meter;
static CableCal g_cal;
static uint8_t running;
static uint32_t start_ms, ref_mm;
static uint16_t wanted, attempted;
static uint16_t gate_ms = COAX_FREQ_DEFAULT_GATE_MS;
static double inv_sum;

static void clear_load_reading(void)
{
    meter.load_type = LOAD_TYPE_NONE;
    meter.load_res_mohm = meter.load_res_raw_mohm = 0UL;
    meter.load_cap_deci_pf = meter.load_total_cap_deci_pf = 0UL;
    meter.load_base_cap_deci_pf = meter.load_freq_hz = 0UL;
    meter.load_delta_cap_deci_pf = 0;
    meter.load_used_meas_c0 = 0U;
}

int meter_run_load_detect(uint8_t mode, uint32_t custom_len_mm)
{
    CoaxAdcSample adc;
    CoaxFreqSample fs;
    CableLoadInput in;
    CableLoadResult res;
    uint32_t len_mm = 0UL;
    /* Only an explicit LOAD <length> supplies a length for electrical correction. */
    const uint32_t manual_mm = mode == 2U ? custom_len_mm : 0UL;
    uint32_t open_f_deci = 0UL;
    uint32_t r_raw = 0UL, r_net = 0UL;
    uint8_t is_open = 0U;
    int arc;
    int frc;
    int rc;

    clear_load_reading();
    /* Mode 0 (Screen [Load] & PC "LOAD"): enforce open-circuit length pre-check guard! */
    if (mode == 0U) {
        if (!meter.length_valid || meter.length_mm == 0U || !meter.open_freq_deci_hz) {
            meter.state = M_NEED_LENGTH;
            return CAL_ERR_PARAM;
        }
        len_mm = meter.length_mm;
        open_f_deci = meter.open_freq_deci_hz;
    } else if (mode == 1U) {
        /* Mode 1 ("LOAD BARE" / "LOAD 0"): bare component directly on BNC (L=0, C0=0) */
        len_mm = 0UL;
        open_f_deci = 0UL;
    } else {
        /* A matching display length cannot identify the cable. */
        len_mm = custom_len_mm;
    }

    rc = CAL_ERR_NO_SIGNAL;

    /* Step 1 (CAP FIRST from 0V TDC): Switch K1=ON, K2=OFF -> LM393 frequency counter.
     * Measuring CAP before RES avoids pre-charging the cable/capacitor to +3.3 V via Rs
     * (which otherwise shocks LM393's 4.7 uF bias network, tau = 221 ms) and keeps K2
     * stationary on NC, matching the exact 0V TDC -> CAP transition used for f_open. */
    coax_hw_relay_set_path(COAX_PATH_CAP, COAX_CAP_SETTLE_MS);
    memset(&fs, 0, sizeof(fs));
    frc = coax_hw_freq_measure(COAX_FREQ_DEFAULT_GATE_MS, &fs);

    /* Step 2 (RES SECOND): Switch K1=ON, K2=ON -> Rs (20 ohm) DC divider & sample ADC1/ADC2 */
    coax_hw_relay_set_path(COAX_PATH_RES, COAX_LOAD_RES_SETTLE_MS);
    memset(&adc, 0, sizeof(adc));
    arc = coax_hw_adc_read(COAX_ADC_DEFAULT_SAMPLES, &adc);

    /* Step 3: Always park back to TDC (0,0) -> discharges cable to 0 V via 50 ohm -> PH11(LOW) */
    coax_hw_relay_set_path(COAX_PATH_TDC, COAX_RELAY_SETTLE_MS);

    if (arc != 0) {
        printf("[LOAD-ADC] ERR: hardware read failed rc=%d\r\n", arc);
    } else {
        rc = cable_cal_adc_to_res_mohm(&g_cal, adc.adc1_raw, adc.adc2_raw, manual_mm,
                                       &r_raw, &r_net, &is_open);
        if (rc != CAL_OK) {
            printf("[LOAD-ADC] N=%u | ADC1(PA5 U1)=%lu (%lu mV) | ADC2(PA7 U2)=%lu (%lu mV) | ERR: U1<500mV\r\n",
                   (unsigned)adc.samples,
                   (unsigned long)adc.adc1_raw, (unsigned long)adc.u1_mv,
                   (unsigned long)adc.adc2_raw, (unsigned long)adc.u2_mv);
        } else if (is_open) {
            printf("[LOAD-ADC] N=%u | ADC1(PA5 U1)=%lu (%lu mV) | ADC2(PA7 U2)=%lu (%lu mV) | DC=OPEN/CAP (Rs=%lu.%03lu ohm)\r\n",
                   (unsigned)adc.samples,
                   (unsigned long)adc.adc1_raw, (unsigned long)adc.u1_mv,
                   (unsigned long)adc.adc2_raw, (unsigned long)adc.u2_mv,
                   (unsigned long)(g_cal.rs_mohm / 1000UL), (unsigned long)(g_cal.rs_mohm % 1000UL));
        } else {
            printf("[LOAD-ADC] N=%u | ADC1(PA5 U1)=%lu (%lu mV) | ADC2(PA7 U2)=%lu (%lu mV) | R_raw=%lu.%03lu ohm (Rs=%lu.%03lu ohm)\r\n",
                   (unsigned)adc.samples,
                   (unsigned long)adc.adc1_raw, (unsigned long)adc.u1_mv,
                   (unsigned long)adc.adc2_raw, (unsigned long)adc.u2_mv,
                   (unsigned long)(r_raw / 1000UL), (unsigned long)(r_raw % 1000UL),
                   (unsigned long)(g_cal.rs_mohm / 1000UL), (unsigned long)(g_cal.rs_mohm % 1000UL));
        }
    }

    if (fs.valid) {
        if (open_f_deci > 0UL) {
            printf("[LOAD-FREQ] LM393(PA15) f_load=%lu.%lu Hz (%lu pulses / %lu us) | f_open=%lu.%lu Hz | f_empty=%lu.%lu Hz\r\n",
                   (unsigned long)(fs.freq_deci_hz / 10UL), (unsigned long)(fs.freq_deci_hz % 10UL),
                   (unsigned long)fs.pulses, (unsigned long)fs.gate_us,
                   (unsigned long)(open_f_deci / 10UL), (unsigned long)(open_f_deci % 10UL),
                   (unsigned long)(g_cal.f_empty_deci_hz / 10UL), (unsigned long)(g_cal.f_empty_deci_hz % 10UL));
        } else {
            printf("[LOAD-FREQ] LM393(PA15) f_load=%lu.%lu Hz (%lu pulses / %lu us) | f_open=--(c0*L) | f_empty=%lu.%lu Hz\r\n",
                   (unsigned long)(fs.freq_deci_hz / 10UL), (unsigned long)(fs.freq_deci_hz % 10UL),
                   (unsigned long)fs.pulses, (unsigned long)fs.gate_us,
                   (unsigned long)(g_cal.f_empty_deci_hz / 10UL), (unsigned long)(g_cal.f_empty_deci_hz % 10UL));
        }
    } else {
        printf("[LOAD-FREQ] LM393(PA15) NO SIGNAL (frc=%d, pulses=%lu / %lu us)\r\n",
               frc, (unsigned long)fs.pulses, (unsigned long)fs.gate_us);
    }

    if (arc != 0) {
        meter.state = M_LOAD_ERR_ADC;
        printf("[LOAD] FAIL: ADC hardware read error rc=%d\r\n", arc);
        return CAL_ERR_NO_SIGNAL;
    }
    if (rc != CAL_OK) {
        meter.state = M_LOAD_ERR_ADC;
        printf("[LOAD] FAIL: ADC1(PA5 U1)=%lu mV too low (check P1-3<->P1-5 VREF jumper & 3.3V)\r\n",
               (unsigned long)adc.u1_mv);
        return rc;
    }

    memset(&in, 0, sizeof(in));
    in.cable_len_mm = manual_mm;
    in.open_freq_deci_hz = open_f_deci;
    in.adc1_raw = adc.adc1_raw;
    in.adc2_raw = adc.adc2_raw;
    in.load_freq_valid = fs.valid;
    in.load_freq_deci_hz = fs.freq_deci_hz;

    rc = cable_cal_classify_load(&g_cal, &in, &res);
    if (rc != CAL_OK) {
        meter.state = M_LOAD_ERR_FREQ;
        printf("[LOAD] FAIL: LM393 capacitance measure failed rc=%d (check PA15/P2-43 & LM393 power)\r\n", rc);
        return rc;
    }

    if (res.type == LOAD_TYPE_RES) {
        unsigned long tenth_ohm = ((unsigned long)res.res_net_mohm + 50UL) / 100UL;
        meter.load_type = LOAD_TYPE_RES;
        meter.load_res_mohm = res.res_net_mohm;
        meter.load_res_raw_mohm = res.res_raw_mohm;
        meter.state = M_LOAD_DONE;
        printf("[LOAD] OK | Type=RES | RL=%lu.%03lu ohm (screen %lu.%lu ohm, raw=%lu.%03lu ohm) | U1=%lu mV U2=%lu mV | L=%lu.%lu cm\r\n",
               (unsigned long)(res.res_net_mohm / 1000UL),
               (unsigned long)(res.res_net_mohm % 1000UL),
               tenth_ohm / 10UL, tenth_ohm % 10UL,
               (unsigned long)(res.res_raw_mohm / 1000UL),
               (unsigned long)(res.res_raw_mohm % 1000UL),
               (unsigned long)adc.u1_mv, (unsigned long)adc.u2_mv,
               (unsigned long)(len_mm / 10UL), (unsigned long)(len_mm % 10UL));
        return CAL_OK;
    }

    meter.load_type = res.type;
    meter.load_cap_deci_pf = res.load_cap_deci_pf;
    meter.load_total_cap_deci_pf = res.total_cap_deci_pf;
    meter.load_base_cap_deci_pf = res.base_cap_deci_pf;
    meter.load_delta_cap_deci_pf = res.delta_cap_deci_pf;
    meter.load_freq_hz = fs.freq_hz;
    meter.load_used_meas_c0 = res.used_measured_c0;
    meter.state = M_LOAD_DONE;

    if (res.type == LOAD_TYPE_CAP) {
        printf("[LOAD] OK | Type=CAP | CL=%lu.%lu pF | C_tot=%lu.%lu - C0=%lu.%lu pF (%s) | f_load=%lu.%lu Hz | L=%lu.%lu cm\r\n",
               (unsigned long)(res.load_cap_deci_pf / 10UL),
               (unsigned long)(res.load_cap_deci_pf % 10UL),
               (unsigned long)(res.total_cap_deci_pf / 10UL),
               (unsigned long)(res.total_cap_deci_pf % 10UL),
               (unsigned long)(res.base_cap_deci_pf / 10UL),
               (unsigned long)(res.base_cap_deci_pf % 10UL),
               res.used_measured_c0 ? "meas" : "c0*L",
               (unsigned long)(fs.freq_deci_hz / 10UL),
               (unsigned long)(fs.freq_deci_hz % 10UL),
               (unsigned long)(len_mm / 10UL), (unsigned long)(len_mm % 10UL));
    } else {
        long d_abs = (res.delta_cap_deci_pf >= 0) ? (long)res.delta_cap_deci_pf : -(long)res.delta_cap_deci_pf;
        printf("[LOAD] OK | Type=OPEN | dC=%s%ld.%ld pF (<45.0 pF) | C_tot=%lu.%lu - C0=%lu.%lu pF (%s) | f_load=%lu.%lu Hz | L=%lu.%lu cm\r\n",
               (res.delta_cap_deci_pf < 0) ? "-" : "+",
               d_abs / 10L, d_abs % 10L,
               (unsigned long)(res.total_cap_deci_pf / 10UL),
               (unsigned long)(res.total_cap_deci_pf % 10UL),
               (unsigned long)(res.base_cap_deci_pf / 10UL),
               (unsigned long)(res.base_cap_deci_pf % 10UL),
               res.used_measured_c0 ? "meas" : "c0*L",
               (unsigned long)(fs.freq_deci_hz / 10UL),
               (unsigned long)(fs.freq_deci_hz % 10UL),
               (unsigned long)(len_mm / 10UL), (unsigned long)(len_mm % 10UL));
    }
    return CAL_OK;
}


void meter_init(void)
{
    memset(&meter, 0, sizeof(meter));
    cable_cal_init(&g_cal);
    meter.state = M_IDLE;
    running = 0U;
}

CableCal *meter_get_cal(void) { return &g_cal; }
int meter_is_busy(void)
{
    return meter.state == M_BUSY || meter.state == M_CAL_BUSY ||
           meter.state == M_ZERO_BUSY || meter.state == M_LOAD_BUSY;
}

int meter_request(MeterState operation, uint16_t count, uint32_t reference_mm, uint16_t gate)
{
    if (meter_is_busy()) return CAL_ERR_PARAM;
    if (operation != M_BUSY && operation != M_CAL_BUSY && operation != M_ZERO_BUSY)
        return CAL_ERR_PARAM;
    if (count == 0U || count > 64U || gate < 10U || gate > 60U) return CAL_ERR_RANGE;
    if (operation == M_CAL_BUSY &&
        (reference_mm < CAL_MIN_LEN_MM || reference_mm > CAL_MAX_LEN_MM)) return CAL_ERR_RANGE;
    memset(&meter, 0, sizeof(meter));
    meter.state = operation;
    ref_mm = reference_mm;
    wanted = count;
    gate_ms = gate;
    attempted = 0U;
    inv_sum = 0.0;
    running = 0U;
    return CAL_OK;
}

void meter_key(int key)
{
    if (meter_is_busy()) return;
    if (key == 0) {
        (void)meter_request(M_BUSY, 10U, 0UL, COAX_FREQ_DEFAULT_GATE_MS);
    } else if (key == 1) {
        clear_load_reading();
        meter.state = meter.length_valid && meter.length_mm ? M_LOAD_BUSY : M_NEED_LENGTH;
    } else if (key == 2) {
        (void)meter_request(M_CAL_BUSY, 10U, CAL_DEFAULT_REF_LEN_MM, COAX_FREQ_DEFAULT_GATE_MS);
    }
}

void meter_abort(void)
{
    if (!meter_is_busy()) return;
    coax_hw_relay_set_path(COAX_PATH_TDC, COAX_RELAY_SETTLE_MS);
    memset(&meter, 0, sizeof(meter));
    running = 0U;
    meter.state = M_IDLE;
}

void meter_invalidate_reference(void)
{
    memset(&meter, 0, sizeof(meter));
    running = 0U;
}

static void finish_cap(void)
{
    uint32_t f = 0UL, cap = 0UL, raw_mm = 0UL, mm = 0UL;
    MeterState op = meter.state;
    CableCal previous = g_cal;
    int rc = CAL_ERR_NO_FREQ;
    coax_hw_relay_set_path(COAX_PATH_TDC, COAX_RELAY_SETTLE_MS);
    running = 0U;
    /* Averaging 1/f^2 is equivalent to averaging capacitance in the LC model. */
    if (meter.count == wanted && inv_sum > 0.0) {
        f = (uint32_t)(sqrt((double)meter.count / inv_sum) + 0.5);
        if (op == M_ZERO_BUSY) {
            rc = cable_cal_set_empty_freq(&g_cal, f);
        } else {
            if (op == M_CAL_BUSY) {
                rc = cable_cal_apply_known_cap_reference(&g_cal, ref_mm, f);
                if (rc == CAL_OK) cap = g_cal.last_cal_cap_deci_pf;
            } else {
                rc = cable_cal_freq_to_cap_deci_pf(&g_cal, f, &cap);
            }
            if (rc == CAL_OK) rc = cable_cal_freq_to_raw_length_mm(&g_cal, f, &raw_mm);
            if (rc == CAL_OK) {
                if (op == M_CAL_BUSY) mm = ref_mm;
                else rc = cable_cal_correct_length_mm(&g_cal, raw_mm, &mm);
            }
        }
    }
    if (rc == CAL_OK) {
        meter.freq_hz = (f + 5UL) / 10UL;
        if (op == M_ZERO_BUSY) {
            meter.state = M_ZERO_DONE;
        } else {
            meter.open_freq_deci_hz = f;
            meter.cap_deci_pf = cap;
            meter.cap_valid = meter.length_valid = 1U;
            meter.raw_length_mm = raw_mm;
            meter.length_mm = mm;
            meter.state = op == M_CAL_BUSY ? M_CAL_DONE : M_DONE;
        }
        printf("[CAP-LEN] OK %u/%u | f=%lu.%lu Hz | C=%lu.%lu pF | L=%lu.%lu cm | c0=%lu.%02lu pF/m | zero=%s\r\n",
               meter.count, wanted, (unsigned long)(f / 10UL), (unsigned long)(f % 10UL),
               (unsigned long)(cap / 10UL), (unsigned long)(cap % 10UL),
               (unsigned long)(mm / 10UL), (unsigned long)(mm % 10UL),
               (unsigned long)(g_cal.c0_centi_pf_m / 100UL),
               (unsigned long)(g_cal.c0_centi_pf_m % 100UL), g_cal.cap_zero_cal ? "cal" : "est");
        if (op != M_ZERO_BUSY) {
            const char *correction = "piecewise";
            if (op == M_CAL_BUSY) correction = "reference";
            else if (raw_mm <= 1000UL)
                correction = cable_cal_short_fit_enabled(&g_cal) ? "linear4" : "raw";
            printf("[CAP-LEN] raw_len=%lu.%lu cm | correction=%s\r\n",
                   (unsigned long)(raw_mm / 10UL), (unsigned long)(raw_mm % 10UL),
                   correction);
        }
    } else {
        g_cal = previous;
        meter.raw_length_mm = meter.length_mm = 0UL;
        meter.cap_deci_pf = meter.open_freq_deci_hz = meter.freq_hz = 0UL;
        meter.cap_valid = meter.length_valid = 0U;
        meter.state = op == M_ZERO_BUSY ? M_ZERO_FAIL : op == M_CAL_BUSY ? M_CAL_FAIL : M_CAP_ERR;
        printf("[CAP-LEN] FAIL rc=%d (%u/%u valid); check open end, LM393 and PA15\r\n",
               rc, meter.count, wanted);
    }
}

void meter_poll(uint32_t now)
{
    CoaxFreqSample fs;
    int rc;
    if (!meter_is_busy()) return;
    if (meter.state == M_LOAD_BUSY) {
        (void)meter_run_load_detect(0U, 0UL);
        return;
    }
    if (!running) {
        /* Always return to discharged idle before starting the settling interval. */
        coax_hw_relay_set_path(COAX_PATH_TDC, 0UL);
        start_ms = now;
        running = 1U;
        return;
    }
    if (running == 1U) {
        if ((uint32_t)(now - start_ms) < COAX_RELAY_SETTLE_MS) return;
        coax_hw_relay_set_path(COAX_PATH_CAP, 0UL);
        start_ms = now;
        running = 2U;
        return;
    }
    if ((uint32_t)(now - start_ms) < COAX_CAP_SETTLE_MS) return;
    memset(&fs, 0, sizeof(fs));
    rc = coax_hw_freq_measure(gate_ms, &fs);
    if (rc == 0 && fs.valid && fs.freq_deci_hz >= CAL_MIN_FREQ_HZ * 10UL &&
        fs.freq_deci_hz <= CAL_MAX_FREQ_HZ * 10UL) {
        double f = (double)fs.freq_deci_hz;
        inv_sum += 1.0 / (f * f);
        ++meter.count;
    }
    ++attempted;
    if (attempted >= wanted) finish_cap();
}
