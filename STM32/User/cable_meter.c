/* Production length acquisition via STM32 TIM5 synchronous single-pulse (400 ns)
 * on P1-31(PH10)->STA & P1-32(PH11)->Cable/Comp->SP1 (default FALL) + TDC-GP22 SPI2.
 * Fires 10 individual single pulses (1 ms apart, identical to `1 10` flow without
 * redundant self-test or UART error aborts), averages valid round-trip times,
 * updates screen reading, and reports measurement logs over USART1.
 */
#include "cable_meter.h"
#include "tdc_gp22_port.h"
#include "tdc_pulse_port.h"
#include <stdio.h>
#include <string.h>

#define SHOT_TOTAL      10U
#define MIN_VALID_SHOTS 1U
#define SHOT_GAP_MS     1U
#define WINDOW_MS       1200U
#define DEFAULT_SPEED_M_S 192750648UL /* 1.9275e8 m/s from 10.00m @ 103.761ns, uncal t0=0 */
#define OFFSET_PS         0U
#define MAX_VALID_PS      2000000L

typedef struct {
    int rc;
    uint8_t valid;
    TdcGp22Result hit;
    uint32_t length_mm;
} MeterShotLog;

CableReading meter;

static TdcGp22 tdc;
static uint32_t g_speed_m_s = DEFAULT_SPEED_M_S;
static MeterShotLog shots_log[SHOT_TOTAL];
static uint64_t sum_ps;
static uint32_t start_ms, last_shot_ms;
static uint32_t min_ps, max_ps, min_mm, max_mm;
static unsigned shot_idx, timeout_errs, hit_errs;
static uint8_t tim_ready, running, first_shot;

static void disable_start(void)
{
    if (tdc.bus.set_en_start) {
        tdc.bus.set_en_start(tdc.bus.ctx, 0U);
    }
}

static uint32_t ps_to_mm(uint32_t tof_ps)
{
    if (tof_ps <= OFFSET_PS) {
        return 0U;
    }
    return (uint32_t)((((uint64_t)(tof_ps - OFFSET_PS)) * g_speed_m_s + 1000000000ULL) / 2000000000ULL);
}

static void print_batch_report(MeterState result)
{
    unsigned i;

    for (i = 0U; i < shot_idx; ++i) {
        const MeterShotLog *s = &shots_log[i];
        if (s->valid) {
            unsigned long ps = (unsigned long)s->hit.tof_ps;
            unsigned long centi_ns = (ps + 5UL) / 10UL;
            unsigned long mm = (unsigned long)s->length_mm;
            printf("[MEAS] #%u/%u OK | dt=%lu.%02lu ns (%lu ps) | len=%lu.%lu cm (%lu.%03lu m, est) | raw=0x%08lX stat=0x%04X\r\n",
                   i + 1U, SHOT_TOTAL,
                   centi_ns / 100UL, centi_ns % 100UL, ps,
                   mm / 10UL, mm % 10UL, mm / 1000UL, mm % 1000UL,
                   (unsigned long)s->hit.raw_res0, (unsigned)s->hit.status);
        }
    }

    if (result == M_DONE) {
        unsigned long avg_ps = (unsigned long)meter.time_ps;
        unsigned long avg_cns = (avg_ps + 5UL) / 10UL;
        unsigned long avg_mm = (unsigned long)meter.length_mm;
        unsigned long p2p_ps = (unsigned long)(max_ps - min_ps);
        unsigned long p2p_mm = (unsigned long)(max_mm - min_mm);
        printf("[MEAS] STAT (%u/%u ok) | dt_avg=%lu.%02lu ns (%lu ps) | len_avg=%lu.%lu cm (%lu.%03lu m, est) | p2p=%lu ps (%lu.%lu cm)\r\n",
               meter.count, SHOT_TOTAL,
               avg_cns / 100UL, avg_cns % 100UL, avg_ps,
               avg_mm / 10UL, avg_mm % 10UL, avg_mm / 1000UL, avg_mm % 1000UL,
               p2p_ps, p2p_mm / 10UL, p2p_mm % 10UL);
    } else {
        uint8_t reg1_hi = 0U;
        (void)tdc_gp22_read_reg1_hi(&tdc, &reg1_hi);
        printf("[MEAS] No valid echo (0/%u, intn_wait=%u, no_stop1=%u, reg1=0x%02X)\r\n",
               SHOT_TOTAL, timeout_errs, hit_errs, (unsigned)reg1_hi);
    }
}

static void finish(MeterState result)
{
    tdc_pulse_hw_stop();
    disable_start();
    running = 0U;

    if (result == M_DONE && meter.count > 0U) {
        meter.time_ps = (uint32_t)((sum_ps + (uint64_t)(meter.count / 2U)) / (uint64_t)meter.count);
        meter.length_mm = ps_to_mm(meter.time_ps);
    } else {
        meter.time_ps = 0U;
        meter.length_mm = 0U;
    }

    meter.state = result;
    print_batch_report(result);
}

void meter_init(void)
{
    uint8_t reg1_hi = 0U;

    memset(&meter, 0, sizeof(meter));
    g_speed_m_s = DEFAULT_SPEED_M_S;
    running = 0U;
    shot_idx = 0U;

    (void)tdc_gp22_port_configure(&tdc, NULL);
    (void)tdc_gp22_read_reg1_hi(&tdc, &reg1_hi);
    disable_start();

    tim_ready = (tdc_pulse_hw_init() == 0) ? 1U : 0U;
    printf("[MEAS] Ready: click screen [Length] or send PC cmd (1 / 1 10 / HELP) | vp=%lu m/s, SP1=FALL, reg1=0x%02X\r\n",
           (unsigned long)g_speed_m_s, (unsigned)reg1_hi);
}

TdcGp22 *meter_get_tdc(void)
{
    return &tdc;
}

void meter_set_speed(uint32_t speed_m_s)
{
    if (speed_m_s >= 10000000UL && speed_m_s <= 300000000UL) {
        g_speed_m_s = speed_m_s;
    }
}

void meter_set_external_result(uint32_t time_ps, uint32_t length_mm, unsigned count, MeterState state)
{
    if (meter.state == M_BUSY) {
        return;
    }
    if (state == M_DONE && count > 0U && time_ps > 0U) {
        meter.time_ps = time_ps;
        meter.length_mm = length_mm;
        meter.count = count;
        meter.state = M_DONE;
    } else {
        meter.time_ps = 0U;
        meter.length_mm = 0U;
        meter.count = 0U;
        meter.state = state;
    }
}

void meter_key(int key)
{
    if (meter.state == M_BUSY) {
        return;
    }
    if (key == 0) {
        memset(&meter, 0, sizeof(meter));
        running = 0U;
        shot_idx = 0U;
        meter.state = M_BUSY;
    } else if (key == 1) {
        meter.state = meter.time_ps ? M_LOAD_PENDING : M_NEED_LENGTH;
    } else if (key == 2) {
        meter.state = M_CAL_PENDING;
    }
}

void meter_abort(void)
{
    /* Screen UART transient noise no longer aborts measurement or overwrites reading. */
    if (meter.state == M_BUSY) {
        tdc_pulse_hw_stop();
        disable_start();
        running = 0U;
        meter.state = M_IDLE;
    }
}

static void run_one_shot(uint32_t now)
{
    MeterShotLog *s;
    int rc;

    last_shot_ms = now;
    first_shot = 0U;
    s = &shots_log[shot_idx];
    memset(s, 0, sizeof(*s));

    if (tdc.bus.set_en_start) {
        tdc.bus.set_en_start(tdc.bus.ctx, 1U);
    }
    (void)tdc_gp22_arm(&tdc);

    tdc_pulse_hw_delay_us(20U);
    if (tdc_pulse_hw_fire_one() == 0) {
        tdc_pulse_hw_delay_us(2U);
        rc = tdc_gp22_wait_and_read(&tdc, 15U, &s->hit);
    } else {
        rc = TDC_GP22_ERR_TIMEOUT;
    }
    disable_start();
    s->rc = rc;

    if (rc == TDC_GP22_OK && s->hit.hits_ch1 > 0U &&
        s->hit.tof_ps > (int64_t)OFFSET_PS && s->hit.tof_ps <= MAX_VALID_PS &&
        !(s->hit.status & (TDC_GP22_STAT_TIMEOUT_TDC | TDC_GP22_STAT_TIMEOUT_PRE))) {
        uint32_t ps = (uint32_t)s->hit.tof_ps;
        uint32_t mm = ps_to_mm(ps);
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
    if (meter.state != M_BUSY) {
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
