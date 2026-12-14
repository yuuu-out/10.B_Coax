/* STM32H743IIT6 CB V1.5 TIM5 dual-pin synchronous single-pulse (400 ns) TDR
 * driver, TDC-GP22 readback & USART1 CLI bridge.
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
#include "./SYSTEM/usart/usart.h"
#include "stm32h7xx_hal.h"
#include <stdio.h>

#define CMD_RX_Q_SIZE   256U
#define CMD_RX_Q_MASK   (CMD_RX_Q_SIZE - 1U)

static TIM_HandleTypeDef g_pulse_tim;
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
    int rc;
    (void)ctx;
    rc = tdc_gp22_port_init(dev, NULL);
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

    /* Stopped at CNT=0 (< CCR1=CCR2=24) so both pins start strictly LOW (0 V) */
    TDC_PULSE_TIM_INSTANCE->CR1 &= ~(TIM_CR1_CEN | TIM_CR1_OPM);
    TDC_PULSE_TIM_INSTANCE->CNT = 0UL;
    TDC_PULSE_TIM_INSTANCE->CCR1 = plan->ccr1;
    TDC_PULSE_TIM_INSTANCE->CCR2 = plan->ccr2;
    TDC_PULSE_TIM_INSTANCE->ARR = plan->arr;
    TDC_PULSE_TIM_INSTANCE->SR = 0UL;
    __DSB();

    /* Hardware One-Pulse pass: CH1 & CH2 rise together at CNT=24, hold HIGH for
     * 96 ticks (400.00 ns), fall together at ARR->0, and OPM auto-clears CEN. */
    TDC_PULSE_TIM_INSTANCE->CR1 |= (TIM_CR1_OPM | TIM_CR1_CEN);

    /* Keep SPI2/UART silent during the flight window */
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

    __HAL_RCC_GPIOH_CLK_ENABLE();
    __HAL_RCC_TIM5_CLK_ENABLE();

    /* Configure TIM5 in PWM Mode 2 + One-Pulse Mode while stopped (CNT=0 < CCR1/2 -> LOW)
     * before routing PH10/PH11 to AF2, guaranteeing zero power-on glitch pulses. */
    g_pulse_tim.Instance = TDC_PULSE_TIM_INSTANCE;
    g_pulse_tim.Init.Prescaler = 0U; /* 240 MHz timer clock (4.1667 ns/tick) */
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

    return 0;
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

static void print_help_banner(void)
{
    printf("[TDC-1SHOT] Wiring : P1-31(PH10)->TDC STA, P1-32(PH11)->Cable/Comp->TDC SP1, P1-34..40->SPI2/INT/RTN/DIS\r\n");
    printf("[TDC-1SHOT] Action : send 1 (or MEAS / START) -> fire ONE sync 400.00 ns pulse on both pins & return TDC dt\r\n");
    printf("[TDC-1SHOT] Extras : 1 10 (repeat 10 single shots) | SELF | EDGE RISE/FALL | RANGE 1000/2000 | CONT ON/OFF | HELP\r\n");
}

static void print_status_line(const char *tag)
{
    char w_ns[24];
    format_ps_as_ns((int64_t)g_sync_ctrl.shot_plan.actual_width_ps, w_ns);
    printf("[TDC-1SHOT] %s | pulse=%s ns (%lu ticks, sync) | SP1_edge=%s | range=<%u ns | cont=%s | tdc_init=%u\r\n",
           tag, w_ns, (unsigned long)g_sync_ctrl.shot_plan.width_ticks,
           g_sync_ctrl.neg_stop1 ? "FALL" : "RISE",
           (unsigned)((g_sync_ctrl.div_clkhs == 2U) ? 2000U : 1000U),
           g_sync_ctrl.cont_running ? "ON" : "OFF(LOW)",
           (unsigned)((g_tdc_dev && g_tdc_dev->initialized) ? 1U : 0U));
}

static void run_and_print_self_test(void)
{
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
    rc = port_reinit_tdc(NULL, g_tdc_dev);
    (void)tdc_gp22_read_reg1_hi(g_tdc_dev, &reg1_hi);
    if (rc == TDC_GP22_OK) {
        (void)tdc_gp22_read_stat(g_tdc_dev, &stat);
        printf("[TDC-1SHOT] SELF PASS (0x81/0xB5 OK, reg1_hi=0x%02X, stat=0x%04X)\r\n",
               (unsigned)reg1_hi, (unsigned)stat);
    } else {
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
        printf("FAIL rc=%d | pulse=%s ns | INTN timeout: STA not triggered (check P1-31->STA, P1-40->DIS, P1-38->INT)\r\n",
               s->rc, w_ns);
    } else if (s->rc == TDC_GP22_ERR_TDC_TIMEOUT) {
        printf("FAIL rc=%d stat=0x%04X | pulse=%s ns | TDC timeout: STA ok, SP1 missing (check P1-32->Cable->Comp->SP1 & Vref, dt must be >=3.5ns)\r\n",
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
        return;
    }
    if (type == TDC_CMD_SELF_TEST) {
        run_and_print_self_test();
        return;
    }
    if (type == TDC_CMD_ERR_RANGE) {
        printf("[TDC-1SHOT] ERR range \"%s\": repeat 1~%u, WIDTH 8~10000 ns, RANGE 1000/2000, CONT 10~200000 Hz\r\n",
               cmd_str, (unsigned)TDC_SYNC_MAX_REPEAT);
        return;
    }
    if (type == TDC_CMD_ERR_SYNTAX) {
        printf("[TDC-1SHOT] ERR cmd \"%s\": send 1 (or MEAS) to fire 1 sync 400ns pulse & read TDC, 1 10 for 10 shots, HELP\r\n",
               cmd_str);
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

    if (type != TDC_CMD_MEASURE) {
        rc = tdc_sync_apply_setting(&g_sync_ctrl, g_tdc_dev, &hw, &cmd);
        if (rc != TDC_GP22_OK) {
            printf("[TDC-1SHOT] ERR setting \"%s\" failed (rc=%d)\r\n", cmd_str, rc);
            return;
        }
        if (type == TDC_CMD_STOP) {
            printf("[TDC-1SHOT] OFF | P1-31(PH10) & P1-32(PH11) parked LOW (0 V)\r\n");
        } else if (type == TDC_CMD_CONT_ON) {
            printf("[TDC-1SHOT] CONT ON | %lu Hz continuous 400ns wave for scope tuning (send 0 to stop, or 1 to measure TDC)\r\n",
                   (unsigned long)g_sync_ctrl.cont_plan.actual_freq_hz);
        } else {
            print_status_line("CFG");
        }
        return;
    }

    (void)tdc_sync_run_batch(&g_sync_ctrl, g_tdc_dev, &hw, cmd.repeat_count,
                             g_shots_buf, TDC_SYNC_MAX_REPEAT, &stats);

    for (i = 0U; i < cmd.repeat_count; ++i) {
        const TdcSyncShot *s = &g_shots_buf[i];
        if (i > 0U && s->plan.width_ticks == 0UL && s->rc == 0) {
            break;
        }
        if (s->rc == TDC_GP22_OK) {
            char w_ns[24];
            char dt_ns[24];

            format_ps_as_ns((int64_t)s->plan.actual_width_ps, w_ns);
            format_ps_as_ns(s->tdc.tof_ps, dt_ns);

            if (cmd.repeat_count > 1U) {
                printf("[TDC-1SHOT] #%u/%u OK | pulse=%s ns (sync 1-shot) | dt=%s ns (%ld ps) | raw=0x%08lX stat=0x%04X hits=%u\r\n",
                       (unsigned)(i + 1U), (unsigned)cmd.repeat_count,
                       w_ns, dt_ns, (long)s->tdc.tof_ps,
                       (unsigned long)s->tdc.raw_res0, (unsigned)s->tdc.status,
                       (unsigned)s->tdc.hits_ch1);
            } else {
                printf("[TDC-1SHOT] OK | pulse=%s ns (sync 1-shot) | dt=%s ns (%ld ps) | raw=0x%08lX stat=0x%04X hits=%u\r\n",
                       w_ns, dt_ns, (long)s->tdc.tof_ps,
                       (unsigned long)s->tdc.raw_res0, (unsigned)s->tdc.status,
                       (unsigned)s->tdc.hits_ch1);
            }
        } else {
            print_shot_failure(i, cmd.repeat_count, s);
        }
    }

    if (cmd.repeat_count > 1U && stats.ok_count > 0U) {
        char avg_ns[24];
        format_ps_as_ns(stats.avg_tof_ps, avg_ns);
        printf("[TDC-1SHOT] STAT (%u/%u ok) | dt_avg=%s ns (%ld ps) | min=%ld ps | max=%ld ps | p2p=%ld ps\r\n",
               (unsigned)stats.ok_count, (unsigned)stats.total_count,
               avg_ns, (long)stats.avg_tof_ps,
               (long)stats.min_tof_ps, (long)stats.max_tof_ps, (long)stats.span_ps);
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

    /* Recover USART1 RX interrupt if an overrun/framing glitch occurred */
    if (__HAL_UART_GET_FLAG(&g_uart1_handle, UART_FLAG_ORE | UART_FLAG_FE | UART_FLAG_NE | UART_FLAG_PE)) {
        __HAL_UART_CLEAR_FLAG(&g_uart1_handle, UART_CLEAR_OREF | UART_CLEAR_FEF | UART_CLEAR_NEF | UART_CLEAR_PEF);
    }
    if (g_uart1_handle.RxState == HAL_UART_STATE_READY) {
        (void)HAL_UART_Receive_IT(&g_uart1_handle, (uint8_t *)g_rx_buffer, RXBUFFERSIZE);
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
