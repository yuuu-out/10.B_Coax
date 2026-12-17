/* Production length & 10 m open-circuit calibration acquisition via STM32 TIM5
 * synchronous single-pulse (400 ns) on P1-31(PH10)->STA & P1-32(PH11)->Cable/Comp->SP1
 * (default FALL) + TDC-GP22 SPI2, with relay switching (K1/K2) and LM393 open-circuit
 * capacitance frequency capture (PA15 TIM2_ETR).
 */
#include "cable_meter.h"
#include "tdc_gp22_port.h"
#include "tdc_pulse_port.h"
#include "coax_hw.h"
#include <stdio.h>
#include <string.h>

#define SHOT_TOTAL      10U
#define MIN_VALID_SHOTS 1U
#define SHOT_GAP_MS     1U
#define WINDOW_MS       1200U
#define MAX_VALID_PS    2000000L

typedef struct {
    int rc;
    uint8_t valid;
    TdcGp22Result hit;
    uint32_t length_mm;
} MeterShotLog;

CableReading meter;

static TdcGp22 tdc;
static CableCal g_cal;
static MeterShotLog shots_log[SHOT_TOTAL];
static uint64_t sum_ps;
static uint32_t start_ms, last_shot_ms;
static uint32_t min_ps, max_ps, min_mm, max_mm;
static unsigned shot_idx, timeout_errs, hit_errs;
static uint8_t tim_ready, running, first_shot, op_cal_mode, batch_allow_reinit;

static void disable_start(void)
{
    if (tdc.bus.set_en_start) {
        tdc.bus.set_en_start(tdc.bus.ctx, 0U);
    }
}

static uint32_t ps_to_mm(uint32_t tof_ps)
{
    return cable_cal_ps_to_length_mm(&g_cal, (int64_t)tof_ps);
}

static void print_batch_report(MeterState result)
{
    unsigned i;
    const char *tag = (g_cal.state != CAL_STATE_NONE) ? "cal" : "est";

    for (i = 0U; i < shot_idx; ++i) {
        const MeterShotLog *s = &shots_log[i];
        if (s->valid) {
            unsigned long ps = (unsigned long)s->hit.tof_ps;
            unsigned long centi_ns = (ps + 5UL) / 10UL;
            unsigned long mm = (unsigned long)s->length_mm;
            printf("[MEAS] #%u/%u OK | dt=%lu.%02lu ns (%lu ps) | len=%lu.%lu cm (%lu.%03lu m, %s) | raw=0x%08lX stat=0x%04X\r\n",
                   i + 1U, SHOT_TOTAL,
                   centi_ns / 100UL, centi_ns % 100UL, ps,
                   mm / 10UL, mm % 10UL, mm / 1000UL, mm % 1000UL, tag,
                   (unsigned long)s->hit.raw_res0, (unsigned)s->hit.status);
        }
    }

    if (result == M_DONE) {
        unsigned long avg_ps = (unsigned long)meter.time_ps;
        unsigned long avg_cns = (avg_ps + 5UL) / 10UL;
        unsigned long avg_mm = (unsigned long)meter.length_mm;
        unsigned long p2p_ps = (unsigned long)(max_ps - min_ps);
        unsigned long p2p_mm = (unsigned long)(max_mm - min_mm);
        printf("[MEAS] STAT (%u/%u ok) | dt_avg=%lu.%02lu ns (%lu ps) | len_avg=%lu.%lu cm (%lu.%03lu m, %s) | p2p=%lu ps (%lu.%lu cm) | vp=%lu m/s t0=%ld ps",
               meter.count, SHOT_TOTAL,
               avg_cns / 100UL, avg_cns % 100UL, avg_ps,
               avg_mm / 10UL, avg_mm % 10UL, avg_mm / 1000UL, avg_mm % 1000UL, tag,
               p2p_ps, p2p_mm / 10UL, p2p_mm % 10UL,
               (unsigned long)g_cal.speed_m_s, (long)g_cal.t0_ps);
        if (meter.cap_valid) {
            printf(" | f_open=%lu Hz C0=%lu.%lu pF\r\n",
                   (unsigned long)meter.freq_hz,
                   (unsigned long)(meter.cap_deci_pf / 10UL),
                   (unsigned long)(meter.cap_deci_pf % 10UL));
        } else {
            printf("\r\n");
        }
    } else {
        uint8_t reg1_hi = 0U;
        (void)tdc_gp22_read_reg1_hi(&tdc, &reg1_hi);
        printf("[MEAS] No valid echo (0/%u, intn_wait=%u, no_stop1=%u, reg1=0x%02X)\r\n",
               SHOT_TOTAL, timeout_errs, hit_errs, (unsigned)reg1_hi);
    }
}

static void clear_load_reading(void)
{
    meter.load_type = LOAD_TYPE_NONE;
    meter.load_res_mohm = 0UL;
    meter.load_res_raw_mohm = 0UL;
    meter.load_cap_deci_pf = 0UL;
    meter.load_total_cap_deci_pf = 0UL;
    meter.load_base_cap_deci_pf = 0UL;
    meter.load_delta_cap_deci_pf = 0;
    meter.load_freq_hz = 0UL;
    meter.load_used_meas_c0 = 0U;
}

static void probe_open_cap(uint8_t update_c0, uint32_t ref_len_mm)
{
    CoaxFreqSample fs;
    uint32_t cap_dpf = 0UL;

    coax_hw_relay_set_path(COAX_PATH_CAP, COAX_CAP_SETTLE_MS);
    memset(&fs, 0, sizeof(fs));
    (void)coax_hw_freq_measure(COAX_FREQ_DEFAULT_GATE_MS, &fs);
    coax_hw_relay_set_path(COAX_PATH_TDC, COAX_RELAY_SETTLE_MS);

    if (fs.valid) {
        meter.open_freq_deci_hz = fs.freq_deci_hz;
        if (update_c0 && cable_cal_apply_single_cap(&g_cal, ref_len_mm, fs.freq_deci_hz) == CAL_OK) {
            meter.freq_hz = fs.freq_hz;
            meter.cap_deci_pf = g_cal.last_cal_cap_deci_pf;
            meter.cap_valid = 1U;
            return;
        }
        if (cable_cal_freq_to_cap_deci_pf(&g_cal, fs.freq_deci_hz, &cap_dpf) == CAL_OK) {
            meter.freq_hz = fs.freq_hz;
            meter.cap_deci_pf = cap_dpf;
            meter.cap_valid = 1U;
            return;
        }
    }
    meter.open_freq_deci_hz = 0UL;
    meter.freq_hz = 0UL;
    meter.cap_deci_pf = 0UL;
    meter.cap_valid = 0U;
}

void meter_probe_open_cap_external(void)
{
    if (meter_is_busy() || meter.length_mm == 0UL) {
        return;
    }
    probe_open_cap(0U, meter.length_mm);
}

int meter_run_load_detect(uint8_t mode, uint32_t custom_len_mm)
{
    CoaxAdcSample adc;
    CoaxFreqSample fs;
    CableLoadInput in;
    CableLoadResult res;
    uint32_t len_mm = 0UL;
    uint32_t open_f_deci = 0UL;
    uint32_t r_raw = 0UL, r_net = 0UL;
    uint8_t is_open = 0U;
    int arc;
    int frc;
    int rc;

    /* Mode 0 (Screen [Load] & PC "LOAD"): enforce open-circuit length pre-check guard! */
    if (mode == 0U) {
        if (meter.time_ps == 0U || meter.length_mm == 0U) {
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
        /* Mode 2 ("LOAD <len>"): explicit cable length */
        len_mm = custom_len_mm;
        open_f_deci = (custom_len_mm == meter.length_mm) ? meter.open_freq_deci_hz : 0UL;
    }

    clear_load_reading();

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
        rc = cable_cal_adc_to_res_mohm(&g_cal, adc.adc1_raw, adc.adc2_raw, len_mm,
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
    in.cable_len_mm = len_mm;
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

static void finish(MeterState result)
{
    uint32_t avg_ps = 0UL;

    tdc_pulse_hw_stop();
    disable_start();
    running = 0U;

    if (result == M_DONE && meter.count > 0U) {
        avg_ps = (uint32_t)((sum_ps + (uint64_t)(meter.count / 2U)) / (uint64_t)meter.count);
    }

    if (op_cal_mode) {
        uint32_t ref_mm = CAL_DEFAULT_REF_LEN_MM; /* Screen [Cal] always uses 10.00 m open cable */
        op_cal_mode = 0U;
        if (result == M_DONE && avg_ps > 0UL &&
            cable_cal_apply_single_tdc(&g_cal, ref_mm, (int64_t)avg_ps) == CAL_OK) {
            unsigned long avg_cns = ((unsigned long)avg_ps + 5UL) / 10UL;
            probe_open_cap(1U, ref_mm);
            meter.time_ps = avg_ps;
            meter.length_mm = ref_mm;
            meter.state = M_CAL_DONE;
            printf("[CAL] 10.00 m OK (%u/%u) | dt_avg=%lu.%02lu ns (%lu ps) | vp=%lu m/s | t0=%ld ps",
                   meter.count, SHOT_TOTAL,
                   avg_cns / 100UL, avg_cns % 100UL, (unsigned long)avg_ps,
                   (unsigned long)g_cal.speed_m_s, (long)g_cal.t0_ps);
            if (meter.cap_valid) {
                printf(" | f_open=%lu Hz | C0=%lu.%lu pF | c0=%lu.%lu pF/m\r\n",
                       (unsigned long)meter.freq_hz,
                       (unsigned long)(meter.cap_deci_pf / 10UL),
                       (unsigned long)(meter.cap_deci_pf % 10UL),
                       (unsigned long)(g_cal.c0_deci_pf_m / 10UL),
                       (unsigned long)(g_cal.c0_deci_pf_m % 10UL));
            } else {
                printf(" | LM393=no signal (c0=%lu.%lu pF/m kept)\r\n",
                       (unsigned long)(g_cal.c0_deci_pf_m / 10UL),
                       (unsigned long)(g_cal.c0_deci_pf_m % 10UL));
            }
        } else {
            meter.time_ps = 0U;
            meter.length_mm = 0U;
            meter.cap_valid = 0U;
            meter.state = M_CAL_FAIL;
            printf("[CAL] 10.00 m FAIL (%u/%u ok, dt_avg=%lu ps) -> previous cal kept\r\n",
                   meter.count, SHOT_TOTAL, (unsigned long)avg_ps);
        }
        return;
    }

    if (result == M_DONE && avg_ps > 0UL) {
        meter.time_ps = avg_ps;
        meter.length_mm = ps_to_mm(avg_ps);
        probe_open_cap(0U, meter.length_mm);
    } else {
        meter.time_ps = 0U;
        meter.length_mm = 0U;
        meter.cap_valid = 0U;
        meter.freq_hz = 0UL;
        meter.cap_deci_pf = 0UL;
    }

    meter.state = result;
    print_batch_report(result);
}

void meter_init(void)
{
    uint8_t reg1_hi = 0U;

    memset(&meter, 0, sizeof(meter));
    cable_cal_init(&g_cal);
    running = 0U;
    op_cal_mode = 0U;
    shot_idx = 0U;

    coax_hw_relay_set_path(COAX_PATH_TDC, 0U);
    (void)tdc_gp22_port_configure(&tdc, NULL);
    (void)tdc_gp22_read_reg1_hi(&tdc, &reg1_hi);
    disable_start();

    tim_ready = (tdc_pulse_hw_init() == 0) ? 1U : 0U;
    printf("[MEAS] Ready: click screen [Length]/[Load]/[Cal 10m] or send PC cmd (1 10 / LOAD / CAL / HELP)\r\n");
    printf("[MEAS] Defaults: vp=%lu m/s, t0=%ld ps, Rs=%lu.%03lu ohm, f_empty=%lu Hz, SP1=FALL, reg1=0x%02X\r\n",
           (unsigned long)g_cal.speed_m_s, (long)g_cal.t0_ps,
           (unsigned long)(g_cal.rs_mohm / 1000UL), (unsigned long)(g_cal.rs_mohm % 1000UL),
           (unsigned long)g_cal.f_empty_hz, (unsigned)reg1_hi);
}

int meter_is_busy(void)
{
    return (meter.state == M_BUSY || meter.state == M_CAL_BUSY || meter.state == M_LOAD_BUSY) ? 1 : 0;
}

TdcGp22 *meter_get_tdc(void)
{
    return &tdc;
}

CableCal *meter_get_cal(void)
{
    return &g_cal;
}

void meter_set_speed(uint32_t speed_m_s)
{
    (void)cable_cal_set_speed(&g_cal, speed_m_s);
}

void meter_set_t0(int64_t t0_ps)
{
    (void)cable_cal_set_t0(&g_cal, t0_ps);
}

void meter_set_external_result(uint32_t time_ps, uint32_t length_mm, unsigned count, MeterState state)
{
    if (meter_is_busy()) {
        return;
    }
    clear_load_reading();
    meter.open_freq_deci_hz = 0UL;
    if ((state == M_DONE || state == M_CAL_DONE) && count > 0U && time_ps > 0U) {
        meter.time_ps = time_ps;
        meter.length_mm = length_mm;
        meter.count = count;
        meter.state = state;
    } else {
        meter.time_ps = 0U;
        meter.length_mm = 0U;
        meter.count = 0U;
        meter.cap_valid = 0U;
        meter.freq_hz = 0UL;
        meter.cap_deci_pf = 0UL;
        meter.state = state;
    }
}

void meter_set_external_cap(uint32_t freq_hz, uint32_t cap_deci_pf, uint8_t valid)
{
    if (meter_is_busy()) {
        return;
    }
    meter.freq_hz = valid ? freq_hz : 0UL;
    meter.open_freq_deci_hz = valid ? (freq_hz * 10UL) : 0UL;
    meter.cap_deci_pf = valid ? cap_deci_pf : 0UL;
    meter.cap_valid = valid ? 1U : 0U;
}

void meter_key(int key)
{
    if (meter_is_busy()) {
        return;
    }
    if (key == 0) {
        memset(&meter, 0, sizeof(meter));
        running = 0U;
        op_cal_mode = 0U;
        shot_idx = 0U;
        meter.state = M_BUSY;
    } else if (key == 1) {
        if (!meter.time_ps || !meter.length_mm) {
            meter.state = M_NEED_LENGTH;
        } else {
            clear_load_reading();
            meter.state = M_LOAD_BUSY;
        }
    } else if (key == 2) {
        memset(&meter, 0, sizeof(meter));
        running = 0U;
        op_cal_mode = 1U;
        shot_idx = 0U;
        meter.state = M_CAL_BUSY;
    }
}

void meter_abort(void)
{
    if (meter_is_busy()) {
        tdc_pulse_hw_stop();
        disable_start();
        running = 0U;
        op_cal_mode = 0U;
        meter.state = M_IDLE;
    }
}

static int fire_and_read_once(TdcGp22Result *hit)
{
    uint16_t dummy_stat = 0U;
    int rc;

    /* Keep EN_START LOW during 0x70 INIT SPI transfer to block crosstalk onto STA */
    disable_start();
    (void)tdc_gp22_arm(&tdc);
    if (tdc.bus.read_intn && tdc.bus.read_intn(tdc.bus.ctx) == 0U) {
        (void)tdc_gp22_read_stat(&tdc, &dummy_stat);
        (void)tdc_gp22_arm(&tdc);
    }

    tdc_pulse_hw_delay_us(10U);
    if (tdc.bus.set_en_start) {
        tdc.bus.set_en_start(tdc.bus.ctx, 1U);
    }
    tdc_pulse_hw_delay_us(5U);

    if (tdc_pulse_hw_fire_one() == 0) {
        tdc_pulse_hw_delay_us(2U);
        rc = tdc_gp22_wait_and_read(&tdc, 15U, hit);
    } else {
        disable_start();
        return -100; /* Hardware pulse timer failed */
    }
    disable_start();
    return rc;
}

static void reinit_tdc_preserve_cfg(void)
{
    TdcGp22Config prev_cfg = tdc.cfg;
    uint8_t had_cfg = tdc.initialized;
    (void)tdc_gp22_port_configure(&tdc, had_cfg ? &prev_cfg : NULL);
    disable_start();
}

static void run_one_shot(uint32_t now)
{
    MeterShotLog *s;
    uint8_t expected_hi;
    uint8_t reg1_hi = 0U;
    uint8_t recovered_here = 0U;
    int rc;

    last_shot_ms = now;
    first_shot = 0U;
    s = &shots_log[shot_idx];
    memset(s, 0, sizeof(*s));

    expected_hi = (uint8_t)((tdc.regs[1] >> 24) & 0xFFU);
    if (batch_allow_reinit &&
        tdc_gp22_read_reg1_hi(&tdc, &reg1_hi) == TDC_GP22_OK && reg1_hi != expected_hi) {
        batch_allow_reinit = 0U;
        recovered_here = 1U;
        reinit_tdc_preserve_cfg();
    }

    rc = fire_and_read_once(&s->hit);
    if (rc == TDC_GP22_ERR_TIMEOUT && !recovered_here && batch_allow_reinit) {
        batch_allow_reinit = 0U;
        reinit_tdc_preserve_cfg();
        rc = fire_and_read_once(&s->hit);
    }
    if (rc == -100) {
        rc = TDC_GP22_ERR_TIMEOUT;
    }
    s->rc = rc;

    if (rc == TDC_GP22_OK && s->hit.hits_ch1 > 0U &&
        s->hit.tof_ps > g_cal.t0_ps && s->hit.tof_ps <= MAX_VALID_PS &&
        !(s->hit.status & (TDC_GP22_STAT_TIMEOUT_TDC | TDC_GP22_STAT_TIMEOUT_PRE))) {
        uint32_t ps = (uint32_t)s->hit.tof_ps;
        uint32_t mm = ps_to_mm(ps);
        batch_allow_reinit = 1U;
        s->valid = 1U;
        s->length_mm = mm;
        if (meter.count == 0U) {
            min_ps = max_ps = ps;
            min_mm = max_mm = mm;
        } else {
            if (ps < min_ps) min_ps = ps;
            if (ps > max_ps) max_ps = ps;
            if (mm < min_mm) min_mm = mm;
            if (mm > max_mm) max_mm = mm;
        }
        sum_ps += ps;
        meter.count++;
    } else {
        if (s->rc == TDC_GP22_OK) {
            s->rc = TDC_GP22_ERR_NO_HIT;
        }
        if (s->rc == TDC_GP22_ERR_TIMEOUT) {
            timeout_errs++;
        } else {
            hit_errs++;
        }
    }

    shot_idx++;
    if (shot_idx >= SHOT_TOTAL) {
        if (meter.count >= MIN_VALID_SHOTS) {
            finish(M_DONE);
        } else {
            finish((hit_errs > 0U) ? M_NO_HIT : M_TIMEOUT);
        }
    }
}

static void begin(uint32_t now)
{
    memset(shots_log, 0, sizeof(shots_log));
    sum_ps = 0ULL;
    min_ps = max_ps = 0U;
    min_mm = max_mm = 0U;
    timeout_errs = 0U;
    hit_errs = 0U;
    shot_idx = 0U;
    batch_allow_reinit = 1U;

    coax_hw_relay_set_path(COAX_PATH_TDC, COAX_RELAY_SETTLE_MS);

    if (!tim_ready) {
        tim_ready = (tdc_pulse_hw_init() == 0) ? 1U : 0U;
    }

    if (!tdc.initialized) {
        (void)tdc_gp22_port_configure(&tdc, NULL);
    } else {
        /* Refresh REG0 (SP1=FALL) directly without resetting 4 MHz crystal */
        (void)tdc_gp22_write_reg(&tdc, 0U, tdc.regs[0]);
    }
    disable_start();

    first_shot = 1U;
    running = 1U;
    start_ms = last_shot_ms = now;
    run_one_shot(now);
}

void meter_poll(uint32_t now)
{
    if (!meter_is_busy()) {
        return;
    }
    if (meter.state == M_LOAD_BUSY) {
        (void)meter_run_load_detect(0U, 0UL);
        return;
    }
    if (!running) {
        begin(now);
        return;
    }
    if ((uint32_t)(now - start_ms) >= WINDOW_MS) {
        if (meter.count >= MIN_VALID_SHOTS) {
            finish(M_DONE);
        } else {
            finish((hit_errs > 0U) ? M_NO_HIT : M_TIMEOUT);
        }
        return;
    }
    if (!first_shot && (uint32_t)(now - last_shot_ms) < SHOT_GAP_MS) {
        return;
    }
    run_one_shot(now);
}
