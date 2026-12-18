/* STM32H743IIT6 CB V1.5 TIM5 dual-pin synchronous single-pulse (400 ns) TDR
 * driver, TDC-GP22 readback, length converter & USART1 CLI bridge.
 *
 * Pinout on Header P1:
 *   P1-31 (PH10, TIM5_CH1 AF2) -> TDC-GP22 STA (START)
 *   P1-32 (PH11, TIM5_CH2 AF2) -> OPA690 / 50 ohm + Coax + Comparator -> TDC-GP22 SP1
 *   P1-34..P1-40 (PB12..15, PD11..13) -> TDC-GP22 SPI2 + INT/RTN/DIS
 *   P1-1/3 (3.3V), P1-2/4 (GND)       -> TDC-GP22 VCC (STRICTLY 3.3V!), GND
 */
#include "tdc_pulse_port.h"
#include "tdc_pulse_test.h"
#include "tdc_gp22_port.h"
#include "cable_meter.h"
#include "coax_hw.h"
#include "hmi_app.h"
#include "./SYSTEM/usart/usart.h"
#include "stm32h7xx_hal.h"
#include <stdio.h>
#include <string.h>

#define CMD_RX_Q_SIZE   256U
#define CMD_RX_Q_MASK   (CMD_RX_Q_SIZE - 1U)

static TIM_HandleTypeDef g_pulse_tim;
static uint8_t g_tim5_hw_ready;
static TdcGp22 *g_tdc_dev;
static TdcCmdLine g_cmd_line;
static TdcSyncCtrl g_sync_ctrl;
static TdcSyncShot g_shots_buf[TDC_SYNC_MAX_REPEAT];

static volatile uint8_t g_cmd_rx_q[CMD_RX_Q_SIZE];
static volatile uint16_t g_cmd_rx_head;
static volatile uint16_t g_cmd_rx_tail;

static void port_delay_us(void *ctx, uint32_t us)
{
    uint32_t ms = us / 1000UL;
    uint32_t rem_us = us % 1000UL;
    volatile uint32_t cycles;

    (void)ctx;
    if (ms > 0UL) {
        HAL_Delay(ms);
    }
    if (rem_us > 0UL) {
        cycles = rem_us * 80UL; /* ~6 cycles/iter @ 480 MHz Cortex-M7 */
        while (cycles > 0UL) {
            cycles--;
        }
    }
}

static int port_reinit_tdc(void *ctx, TdcGp22 *dev)
{
    TdcGp22Config cfg;
    int rc;
    (void)ctx;
    tdc_gp22_config_default(&cfg);
    cfg.neg_stop1 = g_sync_ctrl.neg_stop1 ? 1U : 0U;
    cfg.div_clkhs = (g_sync_ctrl.div_clkhs == 2U) ? 2U : 1U;
    rc = tdc_gp22_port_configure(dev, &cfg);
    if (dev && dev->bus.set_en_start) {
        dev->bus.set_en_start(dev->bus.ctx, 0U);
    }
    return rc;
}

static int port_fire_single(void *ctx, const TdcOneShotPlan *plan)
{
    uint32_t guard;

    (void)ctx;
    if (!plan) {
        return -1;
    }

    TDC_PULSE_TIM_INSTANCE->CR1 &= ~(TIM_CR1_CEN | TIM_CR1_OPM);
    TDC_PULSE_TIM_INSTANCE->CNT = 0UL;
    TDC_PULSE_TIM_INSTANCE->CCR1 = plan->ccr1;
    TDC_PULSE_TIM_INSTANCE->CCR2 = plan->ccr2;
    TDC_PULSE_TIM_INSTANCE->ARR = plan->arr;
    TDC_PULSE_TIM_INSTANCE->SR = 0UL;
    __DSB();

    TDC_PULSE_TIM_INSTANCE->CR1 |= (TIM_CR1_OPM | TIM_CR1_CEN);

    guard = 200000UL;
    while (((TDC_PULSE_TIM_INSTANCE->CR1 & TIM_CR1_CEN) != 0UL) && (guard > 0UL)) {
        guard--;
    }
    TDC_PULSE_TIM_INSTANCE->CR1 &= ~(TIM_CR1_CEN | TIM_CR1_OPM);
    TDC_PULSE_TIM_INSTANCE->CNT = 0UL;
    return (guard > 0UL) ? 0 : -1;
}

static int port_stop_continuous(void *ctx)
{
    uint32_t primask;
    uint32_t guard;

    (void)ctx;
    primask = __get_PRIMASK();
    __disable_irq();

    if ((TDC_PULSE_TIM_INSTANCE->CR1 & TIM_CR1_CEN) != 0UL) {
        uint32_t ccr = TDC_PULSE_TIM_INSTANCE->CCR1;
        uint32_t safe_limit = (ccr > TDC_SYNC_MIN_LOW_TICKS)
                            ? (ccr - TDC_SYNC_MIN_LOW_TICKS)
                            : 0UL;

        if (TDC_PULSE_TIM_INSTANCE->CNT < safe_limit) {
            TDC_PULSE_TIM_INSTANCE->CR1 &= ~(TIM_CR1_CEN | TIM_CR1_OPM);
            TDC_PULSE_TIM_INSTANCE->CNT = 0UL;
            TDC_PULSE_TIM_INSTANCE->SR = 0UL;
            __DSB();
            __set_PRIMASK(primask);
            return 0;
        }

        TDC_PULSE_TIM_INSTANCE->CR1 |= TIM_CR1_OPM;
        __DSB();
        __set_PRIMASK(primask);

        guard = 100000UL;
        while (((TDC_PULSE_TIM_INSTANCE->CR1 & TIM_CR1_CEN) != 0UL) && (guard > 0UL)) {
            guard--;
        }
        TDC_PULSE_TIM_INSTANCE->CR1 &= ~(TIM_CR1_CEN | TIM_CR1_OPM);
        TDC_PULSE_TIM_INSTANCE->CNT = 0UL;
        TDC_PULSE_TIM_INSTANCE->SR = 0UL;
        __DSB();
        return (guard > 0UL) ? 0 : -1;
    }

    TDC_PULSE_TIM_INSTANCE->CR1 &= ~TIM_CR1_OPM;
    TDC_PULSE_TIM_INSTANCE->CNT = 0UL;
    TDC_PULSE_TIM_INSTANCE->SR = 0UL;
    __DSB();
    __set_PRIMASK(primask);
    return 0;
}

static int port_start_continuous(void *ctx, const TdcContPlan *plan)
{
    (void)ctx;
    if (!plan) {
        return -1;
    }

    TDC_PULSE_TIM_INSTANCE->CR1 &= ~(TIM_CR1_CEN | TIM_CR1_OPM);
    TDC_PULSE_TIM_INSTANCE->CCR1 = plan->ccr1;
    TDC_PULSE_TIM_INSTANCE->CCR2 = plan->ccr2;
    TDC_PULSE_TIM_INSTANCE->ARR = plan->arr;
    TDC_PULSE_TIM_INSTANCE->CNT = plan->start_cnt;
    TDC_PULSE_TIM_INSTANCE->SR = 0UL;
    __DSB();

    TDC_PULSE_TIM_INSTANCE->CR1 |= TIM_CR1_CEN;
    return 0;
}

static int port_tim5_init(const TdcOneShotPlan *init_plan)
{
    GPIO_InitTypeDef gpio = {0};
    TIM_OC_InitTypeDef oc = {0};

    if (!init_plan) {
        return -1;
    }
    if (g_tim5_hw_ready) {
        TDC_PULSE_TIM_INSTANCE->CR1 &= ~(TIM_CR1_CEN | TIM_CR1_OPM);
        TDC_PULSE_TIM_INSTANCE->CNT = 0UL;
        TDC_PULSE_TIM_INSTANCE->SR = 0UL;
        return 0;
    }

    __HAL_RCC_GPIOH_CLK_ENABLE();
    __HAL_RCC_TIM5_CLK_ENABLE();

    g_pulse_tim.Instance = TDC_PULSE_TIM_INSTANCE;
    g_pulse_tim.Init.Prescaler = 0U;
    g_pulse_tim.Init.CounterMode = TIM_COUNTERMODE_UP;
    g_pulse_tim.Init.Period = init_plan->arr;
    g_pulse_tim.Init.ClockDivision = TIM_CLOCKDIVISION_DIV1;
    g_pulse_tim.Init.RepetitionCounter = 0U;
    g_pulse_tim.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;
    if (HAL_TIM_PWM_Init(&g_pulse_tim) != HAL_OK) {
        return -1;
    }

    oc.OCMode = TIM_OCMODE_PWM2;
    oc.Pulse = init_plan->ccr1;
    oc.OCPolarity = TIM_OCPOLARITY_HIGH;
    oc.OCFastMode = TIM_OCFAST_DISABLE;
    if (HAL_TIM_PWM_ConfigChannel(&g_pulse_tim, &oc, TIM_CHANNEL_1) != HAL_OK) {
        return -1;
    }
    oc.Pulse = init_plan->ccr2;
    if (HAL_TIM_PWM_ConfigChannel(&g_pulse_tim, &oc, TIM_CHANNEL_2) != HAL_OK) {
        return -1;
    }

    __HAL_TIM_DISABLE_OCxPRELOAD(&g_pulse_tim, TIM_CHANNEL_1);
    __HAL_TIM_DISABLE_OCxPRELOAD(&g_pulse_tim, TIM_CHANNEL_2);

    TDC_PULSE_TIM_INSTANCE->CR1 &= ~TIM_CR1_CEN;
    TDC_PULSE_TIM_INSTANCE->CNT = 0UL;
    TDC_PULSE_TIM_INSTANCE->CR1 |= TIM_CR1_OPM;
    TDC_PULSE_TIM_INSTANCE->SR = 0UL;
    TDC_PULSE_TIM_INSTANCE->CCER |= (TIM_CCER_CC1E | TIM_CCER_CC2E);

    gpio.Pin = TDC_PULSE_START_GPIO_PIN | TDC_PULSE_STOP_GPIO_PIN;
    gpio.Mode = GPIO_MODE_AF_PP;
    gpio.Pull = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
    gpio.Alternate = GPIO_AF2_TIM5;
    HAL_GPIO_Init(GPIOH, &gpio);

    g_tim5_hw_ready = 1U;
    return 0;
}

int tdc_pulse_hw_init(void)
{
    TdcOneShotPlan plan;
    if (tdc_sync_calc_one_shot_plan(TDC_SYNC_DEFAULT_WIDTH_PS, TDC_PULSE_TIM_HZ, &plan) != TDC_GP22_OK) {
        return -1;
    }
    return port_tim5_init(&plan);
}

int tdc_pulse_hw_fire_one(void)
{
    TdcOneShotPlan plan;
    if (g_sync_ctrl.cont_running) {
        (void)port_stop_continuous(NULL);
        g_sync_ctrl.cont_running = 0U;
        port_delay_us(NULL, 1000U);
    }
    if (g_sync_ctrl.tim_hz != 0UL && g_sync_ctrl.shot_plan.width_ticks > 0UL) {
        return port_fire_single(NULL, &g_sync_ctrl.shot_plan);
    }
    plan.req_width_ps = TDC_SYNC_DEFAULT_WIDTH_PS;
    plan.actual_width_ps = TDC_SYNC_DEFAULT_WIDTH_PS;
    plan.width_ticks = 96UL; /* Exact 400.00 ns @ 240 MHz */
    plan.ccr1 = TDC_SYNC_LEAD_TICKS;
    plan.ccr2 = TDC_SYNC_LEAD_TICKS;
    plan.arr = TDC_SYNC_LEAD_TICKS + 96UL - 1UL;
    return port_fire_single(NULL, &plan);
}

void tdc_pulse_hw_stop(void)
{
    g_sync_ctrl.cont_running = 0U;
    TDC_PULSE_TIM_INSTANCE->CR1 &= ~(TIM_CR1_CEN | TIM_CR1_OPM);
    TDC_PULSE_TIM_INSTANCE->CNT = 0UL;
    TDC_PULSE_TIM_INSTANCE->SR = 0UL;
    __DSB();
}

void tdc_pulse_hw_delay_us(uint32_t us)
{
    port_delay_us(NULL, us);
}

static void format_ps_as_ns(int64_t ps, char *buf)
{
    uint64_t abs_ps;
    uint64_t centi_ns;
    const char *sign = "";

    if (ps < 0) {
        sign = "-";
        abs_ps = (uint64_t)(-ps);
    } else {
        abs_ps = (uint64_t)ps;
    }
    centi_ns = (abs_ps + 5ULL) / 10ULL;
    sprintf(buf, "%s%lu.%02lu", sign,
            (unsigned long)(centi_ns / 100ULL),
            (unsigned long)(centi_ns % 100ULL));
}

static void format_mm_as_cm_m(uint32_t mm, char *cm_buf, char *m_buf)
{
    sprintf(cm_buf, "%lu.%lu", (unsigned long)(mm / 10UL), (unsigned long)(mm % 10UL));
    sprintf(m_buf, "%lu.%03lu", (unsigned long)(mm / 1000UL), (unsigned long)(mm % 1000UL));
}

static const char *relay_path_name(CoaxRelayPath path)
{
    if (path == COAX_PATH_CAP) {
        return "CAP(LM393)";
    }
    if (path == COAX_PATH_RES) {
        return "RES(Rs=20)";
    }
    return "TDC(LEN)";
}

static const char *cal_state_name(CableCalState st)
{
    if (st == CAL_STATE_TWO_POINT) {
        return "2-POINT";
    }
    if (st == CAL_STATE_SINGLE) {
        return "SINGLE";
    }
    return "NONE";
}

static void sync_ctrl_from_cal(void)
{
    CableCal *cal = meter_get_cal();
    if (cal) {
        g_sync_ctrl.speed_m_s = cal->speed_m_s;
        g_sync_ctrl.offset_ps = cal->t0_ps;
    }
}

static void print_cal_info(void)
{
    const CableCal *cal = meter_get_cal();
    uint8_t k1 = 0U, k2 = 0U;
    CoaxHwStatus hw_st;
    char t0_ns[24];
    char ref_cm[24], ref_m[24];

    sync_ctrl_from_cal();
    coax_hw_relay_get_raw(&k1, &k2);
    coax_hw_get_status(&hw_st);
    format_ps_as_ns(cal->t0_ps, t0_ns);
    format_mm_as_cm_m(cal->ref_len_mm, ref_cm, ref_m);

    printf("[CAL] State=%s | ref=%s cm (%s m) | vp=%lu m/s | t0=%s ns (%ld ps)\r\n",
           cal_state_name(cal->state), ref_cm, ref_m,
           (unsigned long)cal->speed_m_s, t0_ns, (long)cal->t0_ps);
    printf("[CAL] Cap  : K_LC=2.6625e14 | f_empty=%lu.%lu Hz (%s) | c0=%lu.%02lu pF/m (%s)\r\n",
           (unsigned long)(cal->f_empty_deci_hz / 10UL),
           (unsigned long)(cal->f_empty_deci_hz % 10UL),
           cal->cap_zero_cal ? "cal" : "def",
           (unsigned long)(cal->c0_centi_pf_m / 100UL),
           (unsigned long)(cal->c0_centi_pf_m % 100UL),
           cal->cap_unit_cal ? "cal" : "def");
    printf("[CAL] Res  : Rs=%lu.%03lu ohm | R_zero=%lu.%03lu ohm | r0=%lu.%03lu ohm/m\r\n",
           (unsigned long)(cal->rs_mohm / 1000UL), (unsigned long)(cal->rs_mohm % 1000UL),
           (unsigned long)(cal->r_zero_mohm / 1000UL), (unsigned long)(cal->r_zero_mohm % 1000UL),
           (unsigned long)(cal->r0_mohm_m / 1000UL), (unsigned long)(cal->r0_mohm_m % 1000UL));
    printf("[HW]  Relay=%s (K1=%u K2=%u pol=%s) | ADC1=PA5(P1-18) ADC2=PA7(P1-20) [%s] | FREQ=PA15(P2-43) [%s]\r\n",
           relay_path_name(coax_hw_relay_get_path()),
           (unsigned)k1, (unsigned)k2,
           hw_st.relay_active_high ? "HIGH" : "LOW",
           hw_st.adc_ready ? "OK" : "ERR",
           hw_st.freq_ready ? "OK" : "ERR");
    if (cal->pt1_valid) {
        char p1_cm[24], p1_m[24];
        format_mm_as_cm_m(cal->pt1_len_mm, p1_cm, p1_m);
        printf("[CAL] Pending 2-pt P1: len=%s cm (%s m), dt=%ld ps -> send CALP2 <len>\r\n",
               p1_cm, p1_m, (long)cal->pt1_tof_ps);
    }
}

static void print_help_banner(void)
{
    sync_ctrl_from_cal();
    printf("[TDC-1SHOT] Wiring : P1-31(PH10)->STA(RISE), P1-32(PH11)->Cable/Comp->SP1(FALL)\r\n");
    printf("[TDC-1SHOT] HW     : K1=PD4(P2-37 NC=TDC,NO=K2) K2=PD5(P2-36 NC=CAP,NO=Rs) | ADC1=PA5(P1-18) ADC2=PA7(P1-20) FREQ=PA15(P2-43)\r\n");
    printf("[TDC-1SHOT] Length : 1 | 1 10 | SELF | SPEED <m/s> | EDGE FALL/RISE | RANGE 1000/2000 | CONT ON/OFF | 0 | STAT | RESET\r\n");
    printf("[TDC-1SHOT] Load   : LOAD (after open length) | LOAD BARE (L=0 on BNC) | LOAD <len> | CAP [1..64|OFF] (switch->LM393 & test freq)\r\n");
    printf("[TDC-1SHOT] Cal    : CAL [10m] | CALP1 <len> + CALP2 <len> | CALZERO | CALINFO | T0 <ps|ns> | C0 <pF/m> | RS <ohm> | RZERO <ohm>\r\n");
    printf("[TDC-1SHOT] Diag   : ADC [1..64] | FREQ [10..60ms] | RELAY [TDC|CAP|RES|RAW k1 k2|POL HIGH|LOW] | HELP\r\n");
}

static void print_status_line(const char *tag)
{
    char w_ns[24];
    char t0_ns[24];
    const CableCal *cal = meter_get_cal();

    sync_ctrl_from_cal();
    format_ps_as_ns((int64_t)g_sync_ctrl.shot_plan.actual_width_ps, w_ns);
    format_ps_as_ns(cal->t0_ps, t0_ns);
    printf("[TDC-1SHOT] %s | cal=%s | vp=%lu m/s | t0=%s ns (%ld ps) | pulse=%s ns | SP1=%s | range=<%u ns | cont=%s | relay=%s\r\n",
           tag, cal_state_name(cal->state),
           (unsigned long)cal->speed_m_s, t0_ns, (long)cal->t0_ps, w_ns,
           g_sync_ctrl.neg_stop1 ? "FALL" : "RISE",
           (unsigned)((g_sync_ctrl.div_clkhs == 2U) ? 2000U : 1000U),
           g_sync_ctrl.cont_running ? "ON" : "OFF(LOW)",
           relay_path_name(coax_hw_relay_get_path()));
}

static void run_and_print_self_test(void)
{
    TdcGp22Config cfg;
    int rc;
    uint8_t reg1_hi = 0U;
    uint16_t stat = 0U;

    if (!g_tdc_dev) {
        return;
    }
    if (g_sync_ctrl.cont_running) {
        (void)port_stop_continuous(NULL);
        g_sync_ctrl.cont_running = 0U;
    }
    tdc_gp22_config_default(&cfg);
    cfg.neg_stop1 = g_sync_ctrl.neg_stop1 ? 1U : 0U;
    cfg.div_clkhs = (g_sync_ctrl.div_clkhs == 2U) ? 2U : 1U;

    rc = tdc_gp22_port_init(g_tdc_dev, &cfg);
    (void)tdc_gp22_read_reg1_hi(g_tdc_dev, &reg1_hi);
    if (rc == TDC_GP22_OK) {
        (void)tdc_gp22_read_stat(g_tdc_dev, &stat);
        if (g_tdc_dev->bus.set_en_start) {
            g_tdc_dev->bus.set_en_start(g_tdc_dev->bus.ctx, 0U);
        }
        printf("[TDC-1SHOT] SELF PASS (0x81/0xB5 OK, reg1_hi=0x%02X, stat=0x%04X)\r\n",
               (unsigned)reg1_hi, (unsigned)stat);
    } else {
        /* Keep GP22 registers configured so subsequent measurements are not blocked */
        (void)tdc_gp22_port_configure(g_tdc_dev, &cfg);
        printf("[TDC-1SHOT] SELF FAIL rc=%d reg1_hi=0x%02X (check 3.3V/GND & P1-34..40 SPI2 wiring)\r\n",
               rc, (unsigned)reg1_hi);
    }
}

static void print_shot_failure(uint16_t idx, uint16_t total, const TdcSyncShot *s)
{
    char w_ns[24];
    uint8_t reg1_hi = 0U;

    format_ps_as_ns((int64_t)s->plan.actual_width_ps, w_ns);
    if (total > 1U) {
        printf("[TDC-1SHOT] #%u/%u ", (unsigned)(idx + 1U), (unsigned)total);
    } else {
        printf("[TDC-1SHOT] ");
    }

    if (s->rc == TDC_GP22_ERR_SELF_TEST || s->rc == TDC_GP22_ERR_SPI) {
        if (g_tdc_dev) {
            (void)tdc_gp22_read_reg1_hi(g_tdc_dev, &reg1_hi);
        }
        printf("FAIL rc=%d reg1_hi=0x%02X | SPI2 offline: check 3.3V/GND & P1-34..40 then send SELF\r\n",
               s->rc, (unsigned)reg1_hi);
    } else if (s->rc == TDC_GP22_ERR_TIMEOUT) {
        uint16_t stat = 0U;
        if (g_tdc_dev) {
            (void)tdc_gp22_read_reg1_hi(g_tdc_dev, &reg1_hi);
            (void)tdc_gp22_read_stat(g_tdc_dev, &stat);
        }
        printf("FAIL rc=%d reg1=0x%02X stat=0x%04X | pulse=%s ns | INTN timeout (check P1-31->STA, P1-40->DIS, P1-38->INT)\r\n",
               s->rc, (unsigned)reg1_hi, (unsigned)stat, w_ns);
    } else if (s->rc == TDC_GP22_ERR_TDC_TIMEOUT) {
        printf("FAIL rc=%d stat=0x%04X | pulse=%s ns | TDC timeout: STA ok, SP1 missing (check P1-32->Cable->Comp->SP1 & Vref)\r\n",
               s->rc, (unsigned)s->tdc.status, w_ns);
    } else {
        printf("FAIL rc=%d stat=0x%04X raw=0x%08lX | pulse=%s ns\r\n",
               s->rc, (unsigned)s->tdc.status, (unsigned long)s->tdc.raw_res0, w_ns);
    }
}

static void handle_command_line(const char *cmd_str)
{
    TdcSyncCmd cmd;
    TdcCmdType type;
    TdcSyncHw hw;
    TdcSyncBatchStats stats;
    uint16_t i;
    int rc;

    type = tdc_sync_parse_cmd(cmd_str, &cmd);
    if (type == TDC_CMD_NONE) {
        return;
    }
    if (type == TDC_CMD_HELP) {
        print_help_banner();
        print_status_line("STAT");
        return;
    }
    if (type == TDC_CMD_STATUS) {
        print_status_line("STAT");
        print_cal_info();
        return;
    }
    if (type == TDC_CMD_CAL_INFO) {
        print_cal_info();
        return;
    }
    if (type == TDC_CMD_SELF_TEST) {
        run_and_print_self_test();
        return;
    }
    if (type == TDC_CMD_ERR_RANGE) {
        printf("[TDC-1SHOT] ERR range \"%s\": rep 1~%u, SPEED 1e7~3e8, T0 -100~200ns, CAL 0.1~50m, RS 1~1000ohm, GATE 10~60ms\r\n",
               cmd_str, (unsigned)TDC_SYNC_MAX_REPEAT);
        return;
    }
    if (type == TDC_CMD_ERR_SYNTAX) {
        printf("[TDC-1SHOT] ERR cmd \"%s\": try 1, 1 10, LOAD, CAP, CAP 10, CAP OFF, CAL, CALZERO, CALINFO, ADC, FREQ, RELAY, HELP\r\n",
               cmd_str);
        return;
    }

    /* Hardware diagnostic & relay commands do not require TDC */
    if (type == TDC_CMD_RELAY) {
        uint8_t k1 = 0U, k2 = 0U;
        if (cmd.relay_act == TDC_RELAY_ACT_TDC) {
            coax_hw_relay_set_path(COAX_PATH_TDC, COAX_RELAY_SETTLE_MS);
        } else if (cmd.relay_act == TDC_RELAY_ACT_CAP) {
            coax_hw_relay_set_path(COAX_PATH_CAP, COAX_CAP_SETTLE_MS);
        } else if (cmd.relay_act == TDC_RELAY_ACT_RES) {
            coax_hw_relay_set_path(COAX_PATH_RES, COAX_RELAY_SETTLE_MS);
        } else if (cmd.relay_act == TDC_RELAY_ACT_RAW) {
            coax_hw_relay_set_raw(cmd.relay_k1, cmd.relay_k2, COAX_RELAY_SETTLE_MS);
        } else if (cmd.relay_act == TDC_RELAY_ACT_POL) {
            coax_hw_relay_set_polarity(cmd.relay_active_high);
        }
        coax_hw_relay_get_raw(&k1, &k2);
        printf("[RELAY] Path=%s | K1(PD4)=%s K2(PD5)=%s | active=%s\r\n",
               relay_path_name(coax_hw_relay_get_path()),
               k1 ? "ON(NO)" : "OFF(NC)",
               k2 ? "ON(NO)" : "OFF(NC)",
               coax_hw_relay_get_polarity() ? "HIGH" : "LOW");
        return;
    }
    if (type == TDC_CMD_READ_ADC) {
        CoaxAdcSample adc;
        const CableCal *cal = meter_get_cal();
        uint32_t r_raw = 0UL, r_net = 0UL;
        uint8_t is_open = 0U;
        int arc = coax_hw_adc_read(cmd.adc_samples, &adc);
        if (arc != 0) {
            printf("[ADC] ERR read failed rc=%d\r\n", arc);
            return;
        }
        printf("[ADC] Path=%s | N=%u | ADC1(PA5 U1)=%lu (%lu mV) | ADC2(PA7 U2)=%lu (%lu mV)",
               relay_path_name(coax_hw_relay_get_path()),
               (unsigned)adc.samples,
               (unsigned long)adc.adc1_raw, (unsigned long)adc.u1_mv,
               (unsigned long)adc.adc2_raw, (unsigned long)adc.u2_mv);
        if (adc.u1_mv < 500UL) {
            printf(" | WARN: U1<500mV (check P1-3<->P1-5 VREF jumper & 3.3V)\r\n");
            return;
        }
        if (cable_cal_adc_to_res_mohm(cal, adc.adc1_raw, adc.adc2_raw, meter.length_mm,
                                      &r_raw, &r_net, &is_open) == CAL_OK) {
            if (is_open) {
                printf(" | R=OPEN/CAP (Rs=%lu.%03lu ohm)\r\n",
                       (unsigned long)(cal->rs_mohm / 1000UL),
                       (unsigned long)(cal->rs_mohm % 1000UL));
            } else {
                printf(" | R_raw=%lu.%03lu ohm | R_net=%lu.%03lu ohm\r\n",
                       (unsigned long)(r_raw / 1000UL), (unsigned long)(r_raw % 1000UL),
                       (unsigned long)(r_net / 1000UL), (unsigned long)(r_net % 1000UL));
            }
        } else {
            printf("\r\n");
        }
        return;
    }
    if (type == TDC_CMD_READ_FREQ) {
        CoaxFreqSample fs;
        const CableCal *cal = meter_get_cal();
        uint32_t cap_dpf = 0UL;
        int frc = coax_hw_freq_measure(cmd.gate_ms, &fs);
        if (frc != 0 || !fs.valid) {
            printf("[FREQ] Path=%s | NO SIGNAL on PA15(P2-43 TIM2_ETR) rc=%d (try RELAY CAP if measuring cable)\r\n",
                   relay_path_name(coax_hw_relay_get_path()), frc);
            return;
        }
        printf("[FREQ] Path=%s | f=%lu.%lu Hz | pulses=%lu in %lu us",
               relay_path_name(coax_hw_relay_get_path()),
               (unsigned long)(fs.freq_deci_hz / 10UL),
               (unsigned long)(fs.freq_deci_hz % 10UL),
               (unsigned long)fs.pulses, (unsigned long)fs.gate_us);
        if (cable_cal_freq_to_cap_deci_pf(cal, fs.freq_deci_hz, &cap_dpf) == CAL_OK) {
            printf(" | Cx=%lu.%lu pF (vs f_empty=%lu Hz)\r\n",
                   (unsigned long)(cap_dpf / 10UL), (unsigned long)(cap_dpf % 10UL),
                   (unsigned long)cal->f_empty_hz);
        } else {
            printf(" | Cx=out-of-range (vs f_empty=%lu Hz)\r\n",
                   (unsigned long)cal->f_empty_hz);
        }
        return;
    }
    if (type == TDC_CMD_TEST_CAP) {
        const CableCal *cal = meter_get_cal();
        uint8_t k1 = 0U, k2 = 0U;
        uint8_t was_cap;
        uint16_t ok_cnt = 0U;
        uint64_t sum_f_deci = 0ULL;
        uint32_t min_f_deci = 0UL, max_f_deci = 0UL;

        if (cmd.cap_off) {
            coax_hw_relay_set_path(COAX_PATH_TDC, COAX_RELAY_SETTLE_MS);
            coax_hw_relay_get_raw(&k1, &k2);
            printf("[CAP] OFF -> Relay parked back to TDC | K1(PD4)=%s K2(PD5)=%s\r\n",
                   k1 ? "ON(NO)" : "OFF(NC)", k2 ? "ON(NO)" : "OFF(NC)");
            return;
        }

        if (g_sync_ctrl.cont_running) {
            (void)port_stop_continuous(NULL);
            g_sync_ctrl.cont_running = 0U;
        }
        was_cap = (coax_hw_relay_get_path() == COAX_PATH_CAP) ? 1U : 0U;
        coax_hw_relay_set_path(COAX_PATH_CAP, COAX_CAP_SETTLE_MS);
        coax_hw_relay_get_raw(&k1, &k2);
        if (was_cap) {
            printf("[CAP] Relay=CAP(LM393 HELD) | K1(PD4)=%s K2(PD5)=%s | send \"CAP OFF\" to return TDC\r\n",
                   k1 ? "ON(NO)" : "OFF(NC)", k2 ? "ON(NO)" : "OFF(NC)");
        } else {
            printf("[CAP] Relay=CAP(LM393 HELD) | K1(PD4)=%s K2(PD5)=%s (settled %u ms) | send \"CAP OFF\" to return TDC\r\n",
                   k1 ? "ON(NO)" : "OFF(NC)", k2 ? "ON(NO)" : "OFF(NC)",
                   (unsigned)COAX_CAP_SETTLE_MS);
        }

        for (i = 0U; i < cmd.repeat_count; ++i) {
            CoaxFreqSample fs;
            uint32_t cap_dpf = 0UL;
            int frc = coax_hw_freq_measure(cmd.gate_ms, &fs);

            if (cmd.repeat_count > 1U) {
                printf("[CAP] #%u/%u ", (unsigned)(i + 1U), (unsigned)cmd.repeat_count);
            } else {
                printf("[CAP] ");
            }

            if (frc != 0 || !fs.valid) {
                printf("FAIL rc=%d | NO SIGNAL on PA15(P2-43 / silkscreen A15) - check LM393 power & output wire\r\n", frc);
            } else {
                if (ok_cnt == 0U) {
                    min_f_deci = max_f_deci = fs.freq_deci_hz;
                } else {
                    if (fs.freq_deci_hz < min_f_deci) min_f_deci = fs.freq_deci_hz;
                    if (fs.freq_deci_hz > max_f_deci) max_f_deci = fs.freq_deci_hz;
                }
                sum_f_deci += fs.freq_deci_hz;
                ok_cnt++;

                printf("OK | f=%lu.%04lu kHz (%lu.%lu Hz) | pulses=%lu / %lu us",
                       (unsigned long)(fs.freq_deci_hz / 10000UL),
                       (unsigned long)(fs.freq_deci_hz % 10000UL),
                       (unsigned long)(fs.freq_deci_hz / 10UL),
                       (unsigned long)(fs.freq_deci_hz % 10UL),
                       (unsigned long)fs.pulses, (unsigned long)fs.gate_us);
                if (cable_cal_freq_to_cap_deci_pf(cal, fs.freq_deci_hz, &cap_dpf) == CAL_OK) {
                    printf(" | Cx=%lu.%lu pF (vs f_empty=%lu.%lu kHz)\r\n",
                           (unsigned long)(cap_dpf / 10UL), (unsigned long)(cap_dpf % 10UL),
                           (unsigned long)(cal->f_empty_deci_hz / 10000UL),
                           (unsigned long)((cal->f_empty_deci_hz % 10000UL) / 1000UL));
                } else if (fs.freq_deci_hz > cal->f_empty_deci_hz) {
                    printf(" | Cx=0.0 pF (f > f_empty=%lu.%lu kHz, send CALZERO on empty port)\r\n",
                           (unsigned long)(cal->f_empty_deci_hz / 10000UL),
                           (unsigned long)((cal->f_empty_deci_hz % 10000UL) / 1000UL));
                } else {
                    printf(" | Cx=out-of-range (vs f_empty=%lu Hz)\r\n",
                           (unsigned long)cal->f_empty_hz);
                }
            }
            if ((uint16_t)(i + 1U) < cmd.repeat_count) {
                HAL_Delay(10U);
            }
        }

        if (cmd.repeat_count > 1U && ok_cnt > 0U) {
            uint32_t avg_f_deci = (uint32_t)((sum_f_deci + (uint64_t)(ok_cnt / 2U)) / (uint64_t)ok_cnt);
            uint32_t p2p_f_deci = max_f_deci - min_f_deci;
            uint32_t avg_cap_dpf = 0UL;
            printf("[CAP] STAT (%u/%u ok) | f_avg=%lu.%04lu kHz (%lu.%lu Hz) | f_p2p=%lu.%lu Hz",
                   (unsigned)ok_cnt, (unsigned)cmd.repeat_count,
                   (unsigned long)(avg_f_deci / 10000UL),
                   (unsigned long)(avg_f_deci % 10000UL),
                   (unsigned long)(avg_f_deci / 10UL),
                   (unsigned long)(avg_f_deci % 10UL),
                   (unsigned long)(p2p_f_deci / 10UL),
                   (unsigned long)(p2p_f_deci % 10UL));
            if (cable_cal_freq_to_cap_deci_pf(cal, avg_f_deci, &avg_cap_dpf) == CAL_OK) {
                printf(" | Cx_avg=%lu.%lu pF\r\n",
                       (unsigned long)(avg_cap_dpf / 10UL), (unsigned long)(avg_cap_dpf % 10UL));
            } else {
                printf("\r\n");
            }
        }
        return;
    }
    if (type == TDC_CMD_CAL_ZERO) {
        CoaxFreqSample fs;
        CableCal *cal = meter_get_cal();
        int frc;
        coax_hw_relay_set_path(COAX_PATH_CAP, COAX_CAP_SETTLE_MS);
        frc = coax_hw_freq_measure(COAX_FREQ_DEFAULT_GATE_MS, &fs);
        coax_hw_relay_set_path(COAX_PATH_TDC, COAX_RELAY_SETTLE_MS);
        if (frc != 0 || !fs.valid || cable_cal_set_empty_freq(cal, fs.freq_deci_hz) != CAL_OK) {
            printf("[CAL-ZERO] FAIL rc=%d | no valid LM393 signal on PA15(P2-43)\r\n", frc);
            return;
        }
        printf("[CAL-ZERO] OK | f_empty=%lu.%lu Hz (%lu pulses / %lu us) saved -> relay parked TDC\r\n",
               (unsigned long)(cal->f_empty_deci_hz / 10UL),
               (unsigned long)(cal->f_empty_deci_hz % 10UL),
               (unsigned long)fs.pulses, (unsigned long)fs.gate_us);
        hmi_app_mark_dirty();
        return;
    }
    if (type == TDC_CMD_SET_C0) {
        CableCal *cal = meter_get_cal();
        if (cable_cal_set_c0(cal, cmd.c0_centi_pf_m) != CAL_OK) {
            printf("[CAL] ERR C0 out of range (10.0~500.0 pF/m)\r\n");
            return;
        }
        printf("[CAL] CFG c0=%lu.%02lu pF/m\r\n",
               (unsigned long)(cal->c0_centi_pf_m / 100UL),
               (unsigned long)(cal->c0_centi_pf_m % 100UL));
        hmi_app_mark_dirty();
        return;
    }
    if (type == TDC_CMD_SET_RS) {
        CableCal *cal = meter_get_cal();
        if (cable_cal_set_rs(cal, cmd.res_mohm) != CAL_OK) {
            printf("[CAL] ERR RS out of range (1~1000 ohm)\r\n");
            return;
        }
        printf("[CAL] CFG Rs=%lu.%03lu ohm\r\n",
               (unsigned long)(cal->rs_mohm / 1000UL),
               (unsigned long)(cal->rs_mohm % 1000UL));
        return;
    }
    if (type == TDC_CMD_SET_RZERO) {
        CableCal *cal = meter_get_cal();
        if (cable_cal_set_r_zero(cal, cmd.res_mohm) != CAL_OK) {
            printf("[CAL] ERR RZERO out of range (0~20 ohm)\r\n");
            return;
        }
        printf("[CAL] CFG R_zero=%lu.%03lu ohm\r\n",
               (unsigned long)(cal->r_zero_mohm / 1000UL),
               (unsigned long)(cal->r_zero_mohm % 1000UL));
        return;
    }
    if (type == TDC_CMD_LOAD) {
        if (g_sync_ctrl.cont_running) {
            (void)port_stop_continuous(NULL);
            g_sync_ctrl.cont_running = 0U;
        }
        if (cmd.load_mode == 0U && (meter.time_ps == 0U || meter.length_mm == 0U)) {
            meter_key(1);
            hmi_app_mark_dirty();
            printf("[LOAD] GUARD: length not measured! Connect open cable & send \"1 10\" first (or \"LOAD BARE\" / \"LOAD 10m\")\r\n");
            return;
        }
        (void)meter_run_load_detect(cmd.load_mode, cmd.cal_len_mm);
        hmi_app_mark_dirty();
        return;
    }

    if (!g_tdc_dev) {
        return;
    }

    hw.ctx = NULL;
    hw.fire_single = port_fire_single;
    hw.start_continuous = port_start_continuous;
    hw.stop_continuous = port_stop_continuous;
    hw.reinit_tdc = port_reinit_tdc;
    hw.delay_us = port_delay_us;

    /* Open-circuit calibration via PC serial: CAL [10m], CALP1 <len>, CALP2 <len> */
    if (type == TDC_CMD_CAL_SINGLE || type == TDC_CMD_CAL_PT1 || type == TDC_CMD_CAL_PT2) {
        CableCal *cal = meter_get_cal();
        CoaxFreqSample fs;
        char len_cm[24], len_m[24], dt_ns[24], t0_ns[24];
        int cal_rc;

        sync_ctrl_from_cal();
        coax_hw_relay_set_path(COAX_PATH_TDC, COAX_RELAY_SETTLE_MS);
        (void)tdc_sync_run_batch(&g_sync_ctrl, g_tdc_dev, &hw, 10U,
                                 g_shots_buf, TDC_SYNC_MAX_REPEAT, &stats);
        format_mm_as_cm_m(cmd.cal_len_mm, len_cm, len_m);
        if (stats.ok_count == 0U || stats.avg_tof_ps <= 0) {
            printf("[CAL] FAIL (%s m): no valid TDC echo (0/10, last_rc=%d)\r\n",
                   len_m, stats.last_err_rc);
            return;
        }

        coax_hw_relay_set_path(COAX_PATH_CAP, COAX_CAP_SETTLE_MS);
        memset(&fs, 0, sizeof(fs));
        (void)coax_hw_freq_measure(COAX_FREQ_DEFAULT_GATE_MS, &fs);
        coax_hw_relay_set_path(COAX_PATH_TDC, COAX_RELAY_SETTLE_MS);

        format_ps_as_ns(stats.avg_tof_ps, dt_ns);

        if (type == TDC_CMD_CAL_PT1) {
            cal_rc = cable_cal_set_point1(cal, cmd.cal_len_mm, stats.avg_tof_ps,
                                          fs.valid ? fs.freq_deci_hz : 0UL);
            if (cal_rc != CAL_OK) {
                printf("[CAL-P1] FAIL rc=%d\r\n", cal_rc);
                return;
            }
            printf("[CAL-P1] OK (%u/10) | len=%s cm (%s m) | dt_avg=%s ns (%ld ps) | p2p=%ld ps",
                   (unsigned)stats.ok_count, len_cm, len_m, dt_ns,
                   (long)stats.avg_tof_ps, (long)stats.span_ps);
            if (fs.valid) {
                printf(" | f_open=%lu.%lu Hz\r\n",
                       (unsigned long)(fs.freq_deci_hz / 10UL),
                       (unsigned long)(fs.freq_deci_hz % 10UL));
            } else {
                printf(" | LM393=no signal\r\n");
            }
            printf("[CAL-P1] Connect open cable 2 (different length, same material) and send: CALP2 <len>\r\n");
            return;
        }

        if (type == TDC_CMD_CAL_PT2) {
            cal_rc = cable_cal_finish_two_point(cal, cmd.cal_len_mm, stats.avg_tof_ps,
                                                fs.valid ? fs.freq_deci_hz : 0UL);
            if (cal_rc == CAL_ERR_NO_PT1) {
                printf("[CAL-P2] ERR: run CALP1 <len1> first!\r\n");
                return;
            }
            if (cal_rc != CAL_OK) {
                printf("[CAL-P2] FAIL rc=%d (dt2=%s ns, len2=%s m) -> previous cal kept\r\n",
                       cal_rc, dt_ns, len_m);
                return;
            }
            sync_ctrl_from_cal();
            format_ps_as_ns(cal->t0_ps, t0_ns);
            printf("[CAL-2PT] OK (%u/10) | len2=%s m | dt2=%s ns | SOLVED vp=%lu m/s | t0=%s ns (%ld ps) | c0=%lu.%02lu pF/m\r\n",
                   (unsigned)stats.ok_count, len_m, dt_ns,
                   (unsigned long)cal->speed_m_s, t0_ns, (long)cal->t0_ps,
                   (unsigned long)(cal->c0_centi_pf_m / 100UL),
                   (unsigned long)(cal->c0_centi_pf_m % 100UL));
            meter_set_external_result((uint32_t)stats.avg_tof_ps, cmd.cal_len_mm,
                                      (unsigned)stats.ok_count, M_CAL_DONE);
            if (fs.valid) {
                uint32_t cap_dpf = 0UL;
                if (cable_cal_freq_to_cap_deci_pf(cal, fs.freq_deci_hz, &cap_dpf) == CAL_OK) {
                    meter_set_external_cap(fs.freq_hz, cap_dpf, 1U);
                    meter.open_freq_deci_hz = fs.freq_deci_hz;
                }
            }
            hmi_app_mark_dirty();
            return;
        }

        /* Single-point open calibration (default 10.00 m) */
        cal_rc = cable_cal_apply_single_tdc(cal, cmd.cal_len_mm, stats.avg_tof_ps);
        if (cal_rc != CAL_OK) {
            printf("[CAL] FAIL rc=%d (len=%s m, dt_avg=%s ns, t0=%ld ps) -> previous cal kept\r\n",
                   cal_rc, len_m, dt_ns, (long)cal->t0_ps);
            return;
        }
        sync_ctrl_from_cal();
        format_ps_as_ns(cal->t0_ps, t0_ns);
        printf("[CAL] %s m OK (%u/10) | dt_avg=%s ns (%ld ps) | p2p=%ld ps | vp=%lu m/s | t0=%s ns (%ld ps)",
               len_m, (unsigned)stats.ok_count, dt_ns,
               (long)stats.avg_tof_ps, (long)stats.span_ps,
               (unsigned long)cal->speed_m_s, t0_ns, (long)cal->t0_ps);
        meter_set_external_result((uint32_t)stats.avg_tof_ps, cmd.cal_len_mm,
                                  (unsigned)stats.ok_count, M_CAL_DONE);
        if (fs.valid && cable_cal_apply_single_cap(cal, cmd.cal_len_mm, fs.freq_deci_hz) == CAL_OK) {
            printf(" | f_open=%lu.%lu Hz | C0=%lu.%lu pF | c0=%lu.%02lu pF/m\r\n",
                   (unsigned long)(fs.freq_deci_hz / 10UL),
                   (unsigned long)(fs.freq_deci_hz % 10UL),
                   (unsigned long)(cal->last_cal_cap_deci_pf / 10UL),
                   (unsigned long)(cal->last_cal_cap_deci_pf % 10UL),
                   (unsigned long)(cal->c0_centi_pf_m / 100UL),
                   (unsigned long)(cal->c0_centi_pf_m % 100UL));
            meter_set_external_cap(fs.freq_hz, cal->last_cal_cap_deci_pf, 1U);
            meter.open_freq_deci_hz = fs.freq_deci_hz;
        } else {
            printf(" | LM393=%s (c0=%lu.%02lu pF/m kept)\r\n",
                   fs.valid ? "cap-range" : "no signal",
                   (unsigned long)(cal->c0_centi_pf_m / 100UL),
                   (unsigned long)(cal->c0_centi_pf_m % 100UL));
            meter_set_external_cap(0UL, 0UL, 0U);
        }
        hmi_app_mark_dirty();
        return;
    }

    if (type != TDC_CMD_MEASURE) {
        if (type == TDC_CMD_CONT_ON) {
            coax_hw_relay_set_path(COAX_PATH_TDC, COAX_RELAY_SETTLE_MS);
        }
        rc = tdc_sync_apply_setting(&g_sync_ctrl, g_tdc_dev, &hw, &cmd);
        if (rc != TDC_GP22_OK) {
            printf("[TDC-1SHOT] ERR setting \"%s\" failed (rc=%d)\r\n", cmd_str, rc);
            return;
        }
        if (type == TDC_CMD_SET_SPEED) {
            meter_set_speed(g_sync_ctrl.speed_m_s);
            hmi_app_mark_dirty();
        } else if (type == TDC_CMD_SET_T0) {
            meter_set_t0(g_sync_ctrl.offset_ps);
            hmi_app_mark_dirty();
        } else if (type == TDC_CMD_RESET) {
            cable_cal_init(meter_get_cal());
            sync_ctrl_from_cal();
            hmi_app_mark_dirty();
        }
        if (type == TDC_CMD_STOP) {
            printf("[TDC-1SHOT] OFF | P1-31(PH10) & P1-32(PH11) parked LOW (0 V)\r\n");
        } else if (type == TDC_CMD_CONT_ON) {
            char cw_ns[24];
            format_ps_as_ns((int64_t)g_sync_ctrl.cont_plan.actual_width_ps, cw_ns);
            printf("[TDC-1SHOT] CONT ON | %lu Hz continuous %s ns wave for scope tuning (send 0 to stop, or 1 to measure)\r\n",
                   (unsigned long)g_sync_ctrl.cont_plan.actual_freq_hz, cw_ns);
        } else {
            print_status_line("CFG");
        }
        return;
    }

    /* Length measurement via PC serial (1 / 1 10 / MEAS): auto-route relay to TDC and use live cal */
    {
        const CableCal *cal = meter_get_cal();
        const char *tag = (cal->state != CAL_STATE_NONE) ? "cal" : "est";
        sync_ctrl_from_cal();
        coax_hw_relay_set_path(COAX_PATH_TDC, COAX_RELAY_SETTLE_MS);
        (void)tdc_sync_run_batch(&g_sync_ctrl, g_tdc_dev, &hw, cmd.repeat_count,
                                 g_shots_buf, TDC_SYNC_MAX_REPEAT, &stats);

        for (i = 0U; i < cmd.repeat_count; ++i) {
            const TdcSyncShot *s = &g_shots_buf[i];
            if (i > 0U && s->plan.width_ticks == 0UL && s->rc == 0) {
                break;
            }
            if (s->rc == TDC_GP22_OK) {
                char dt_ns[24];
                char len_cm[24];
                char len_m[24];

                format_ps_as_ns(s->tdc.tof_ps, dt_ns);
                format_mm_as_cm_m(s->length_mm, len_cm, len_m);

                if (cmd.repeat_count > 1U) {
                    printf("[TDC-1SHOT] #%u/%u OK | dt=%s ns (%ld ps) | len=%s cm (%s m, %s) | raw=0x%08lX stat=0x%04X\r\n",
                           (unsigned)(i + 1U), (unsigned)cmd.repeat_count,
                           dt_ns, (long)s->tdc.tof_ps,
                           len_cm, len_m, tag,
                           (unsigned long)s->tdc.raw_res0, (unsigned)s->tdc.status);
                } else {
                    printf("[TDC-1SHOT] OK | dt=%s ns (%ld ps) | len=%s cm (%s m, %s) | raw=0x%08lX stat=0x%04X\r\n",
                           dt_ns, (long)s->tdc.tof_ps,
                           len_cm, len_m, tag,
                           (unsigned long)s->tdc.raw_res0, (unsigned)s->tdc.status);
                }
            } else {
                print_shot_failure(i, cmd.repeat_count, s);
            }
        }

        if (cmd.repeat_count > 1U && stats.ok_count > 0U) {
            char avg_ns[24];
            char avg_cm[24];
            char avg_m[24];
            char span_cm[24];
            char span_m[24];

            format_ps_as_ns(stats.avg_tof_ps, avg_ns);
            format_mm_as_cm_m(stats.avg_length_mm, avg_cm, avg_m);
            format_mm_as_cm_m(stats.span_length_mm, span_cm, span_m);
            (void)span_m;
            printf("[TDC-1SHOT] STAT (%u/%u ok) | dt_avg=%s ns (%ld ps) | len_avg=%s cm (%s m, %s) | p2p=%ld ps (%s cm) | vp=%lu m/s t0=%ld ps\r\n",
                   (unsigned)stats.ok_count, (unsigned)stats.total_count,
                   avg_ns, (long)stats.avg_tof_ps,
                   avg_cm, avg_m, tag,
                   (long)stats.span_ps, span_cm,
                   (unsigned long)cal->speed_m_s, (long)cal->t0_ps);
        }

        if (stats.ok_count > 0U && stats.avg_tof_ps > 0) {
            meter_set_external_result((uint32_t)stats.avg_tof_ps, stats.avg_length_mm,
                                      (unsigned)stats.ok_count, M_DONE);
            meter_probe_open_cap_external();
            if (meter.cap_valid) {
                printf("[TDC-1SHOT] OPEN-CAP | f_open=%lu.%lu Hz | C0=%lu.%lu pF\r\n",
                       (unsigned long)(meter.open_freq_deci_hz / 10UL),
                       (unsigned long)(meter.open_freq_deci_hz % 10UL),
                       (unsigned long)(meter.cap_deci_pf / 10UL),
                       (unsigned long)(meter.cap_deci_pf % 10UL));
            }
            hmi_app_mark_dirty();
        } else {
            meter_set_external_result(0U, 0U, 0U,
                                      (stats.last_err_rc == TDC_GP22_ERR_TIMEOUT) ? M_TIMEOUT : M_NO_HIT);
            hmi_app_mark_dirty();
        }
    }
}

int tdc_pulse_port_init(TdcGp22 *tdc_dev)
{
    g_tdc_dev = tdc_dev;
    g_cmd_rx_head = 0U;
    g_cmd_rx_tail = 0U;
    tdc_cmd_line_init(&g_cmd_line);
    (void)tdc_sync_ctrl_init(&g_sync_ctrl, TDC_PULSE_TIM_HZ);

    if (g_tdc_dev && g_tdc_dev->bus.set_en_start) {
        g_tdc_dev->bus.set_en_start(g_tdc_dev->bus.ctx, 0U);
    }

    if (port_tim5_init(&g_sync_ctrl.shot_plan) != 0) {
        printf("[TDC-1SHOT] ERROR: TIM5 synchronous single-pulse init failed\r\n");
        return -1;
    }

    print_help_banner();
    return 0;
}

void tdc_pulse_port_uart_rx_byte(uint8_t byte)
{
    uint16_t next = (uint16_t)((g_cmd_rx_head + 1U) & CMD_RX_Q_MASK);
    if (next != g_cmd_rx_tail) {
        g_cmd_rx_q[g_cmd_rx_head] = byte;
        __DMB();
        g_cmd_rx_head = next;
    }
}

void tdc_pulse_port_task(void)
{
    uint32_t now_ms = HAL_GetTick();
    char line_str[TDC_PULSE_CMD_BUF_LEN];
    int ready;

    if (__HAL_UART_GET_FLAG(&g_uart1_handle, UART_FLAG_ORE | UART_FLAG_FE | UART_FLAG_NE | UART_FLAG_PE)) {
        __HAL_UART_CLEAR_FLAG(&g_uart1_handle, UART_CLEAR_OREF | UART_CLEAR_FEF | UART_CLEAR_NEF | UART_CLEAR_PEF);
    }
    if (g_uart1_handle.RxState == HAL_UART_STATE_READY) {
        (void)HAL_UART_Receive_IT(&g_uart1_handle, (uint8_t *)g_rx_buffer, RXBUFFERSIZE);
    }

    /* Defer PC command execution while a screen measurement or calibration is in flight */
    if (meter_is_busy()) {
        return;
    }

    while (g_cmd_rx_tail != g_cmd_rx_head) {
        uint8_t b = g_cmd_rx_q[g_cmd_rx_tail];
        g_cmd_rx_tail = (uint16_t)((g_cmd_rx_tail + 1U) & CMD_RX_Q_MASK);

        ready = tdc_cmd_line_push_byte(&g_cmd_line, b, now_ms, line_str, sizeof(line_str));
        if (ready > 0) {
            handle_command_line(line_str);
        } else if (ready < 0) {
            printf("[TDC-1SHOT] ERR: command too long (max 63 chars)\r\n");
        }
    }

    ready = tdc_cmd_line_poll_timeout(&g_cmd_line, now_ms, line_str, sizeof(line_str));
    if (ready > 0) {
        handle_command_line(line_str);
    } else if (ready < 0) {
        printf("[TDC-1SHOT] ERR: command too long (max 63 chars)\r\n");
    }
}
