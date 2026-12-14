/* STM32H743IIT6 CB V1.5 TIM5 dual-pin One-Pulse port & USART1 CLI bridge.
 *
 * Pinout on Header P1:
 *   P1-31 (PH10, TIM5_CH1 AF2) -> TDC-GP22 STA (START)
 *   P1-32 (PH11, TIM5_CH2 AF2) -> TDC-GP22 SP1 (STOP1)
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
static TdcPulseShot g_shots_buf[TDC_PULSE_MAX_REPEAT];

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
    (void)ctx;
    return tdc_gp22_port_init(dev, NULL);
}

static int port_stage_and_fire(void *ctx, const TdcPulsePlan *plan)
{
    uint32_t guard;

    (void)ctx;
    if (!plan) {
        return -1;
    }

    /* Ensure counter is stopped at 0 so both PWM2 outputs stay LOW while staging */
    TDC_PULSE_TIM_INSTANCE->CR1 &= ~TIM_CR1_CEN;
    TDC_PULSE_TIM_INSTANCE->CNT = 0UL;
    TDC_PULSE_TIM_INSTANCE->CCR1 = plan->ccr1;
    TDC_PULSE_TIM_INSTANCE->CCR2 = plan->ccr2;
    TDC_PULSE_TIM_INSTANCE->ARR = plan->arr;
    TDC_PULSE_TIM_INSTANCE->SR = 0UL;
    __DSB();

    /* Start single hardware pass: CH1 rises at CCR1, CH2 rises at CCR2,
     * both fall back to LOW at ARR->0 update event and OPM clears CEN. */
    TDC_PULSE_TIM_INSTANCE->CR1 |= (TIM_CR1_OPM | TIM_CR1_CEN);

    /* Keep SPI2/UART quiet during the <= 2.4 us flight window */
    guard = 40000UL;
    while (((TDC_PULSE_TIM_INSTANCE->CR1 & TIM_CR1_CEN) != 0UL) && (guard > 0UL)) {
        guard--;
    }
    return (guard > 0UL) ? 0 : -1;
}

static int port_tim5_init(void)
{
    GPIO_InitTypeDef gpio = {0};
    TIM_OC_InitTypeDef oc = {0};

    __HAL_RCC_GPIOH_CLK_ENABLE();
    __HAL_RCC_TIM5_CLK_ENABLE();

    /* Configure TIM5 in PWM Mode 2 + One-Pulse Mode while stopped (CNT=0 < CCRx -> LOW)
     * before routing PH10/PH11 to AF2, guaranteeing zero startup glitch pulses. */
    g_pulse_tim.Instance = TDC_PULSE_TIM_INSTANCE;
    g_pulse_tim.Init.Prescaler = 0U; /* 240 MHz timer clock (4.1667 ns/tick) */
    g_pulse_tim.Init.CounterMode = TIM_COUNTERMODE_UP;
    g_pulse_tim.Init.Period = TDC_PULSE_LEAD_TICKS + 24UL + TDC_PULSE_WIDTH_TICKS - 1UL;
    g_pulse_tim.Init.ClockDivision = TIM_CLOCKDIVISION_DIV1;
    g_pulse_tim.Init.RepetitionCounter = 0U;
    g_pulse_tim.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;
    if (HAL_TIM_PWM_Init(&g_pulse_tim) != HAL_OK) {
        return -1;
    }

    oc.OCMode = TIM_OCMODE_PWM2;
    oc.Pulse = TDC_PULSE_LEAD_TICKS;
    oc.OCPolarity = TIM_OCPOLARITY_HIGH;
    oc.OCFastMode = TIM_OCFAST_DISABLE;
    if (HAL_TIM_PWM_ConfigChannel(&g_pulse_tim, &oc, TIM_CHANNEL_1) != HAL_OK) {
        return -1;
    }
    oc.Pulse = TDC_PULSE_LEAD_TICKS + 24UL;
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

static void format_ps_as_ns(int64_t ps, int force_plus, char *buf)
{
    uint64_t abs_ps;
    uint64_t centi_ns;
    unsigned long whole;
    unsigned long frac;
    const char *sign = "";

    if (ps < 0) {
        sign = "-";
        abs_ps = (uint64_t)(-ps);
    } else {
        if (force_plus) {
            sign = "+";
        }
        abs_ps = (uint64_t)ps;
    }

    centi_ns = (abs_ps + 5ULL) / 10ULL; /* Round to 0.01 ns (10 ps) */
    whole = (unsigned long)(centi_ns / 100ULL);
    frac = (unsigned long)(centi_ns % 100ULL);
    sprintf(buf, "%s%lu.%02lu", sign, whole, frac);
}

static void print_help_banner(void)
{
    printf("[TDC-TEST] Wiring : P1-31(PH10)->STA, P1-32(PH11)->SP1, P1-34..40->SPI2/INT/RTN/DIS, 3.3V/GND\r\n");
    printf("[TDC-TEST] Usage  : send interval in ns (range 4 ~ 1900 ns, step 4.17 ns)\r\n");
    printf("[TDC-TEST] Example: 100 | 250ns | 12.5 | 1.2us | 100 10 (10 shots) | SELF | HELP\r\n");
}

static void run_and_print_self_test(void)
{
    int rc;
    uint8_t reg1_hi = 0U;
    uint16_t stat = 0U;

    if (!g_tdc_dev) {
        return;
    }
    rc = tdc_gp22_port_init(g_tdc_dev, NULL);
    (void)tdc_gp22_read_reg1_hi(g_tdc_dev, &reg1_hi);
    if (rc == TDC_GP22_OK) {
        (void)tdc_gp22_read_stat(g_tdc_dev, &stat);
        printf("[TDC-TEST] SELF PASS (0x81/0xB5 OK, reg1_hi=0x%02X, stat=0x%04X)\r\n",
               (unsigned)reg1_hi, (unsigned)stat);
    } else {
        printf("[TDC-TEST] SELF FAIL rc=%d reg1_hi=0x%02X (check 3.3V/GND & P1-34..40 SPI2 wiring)\r\n",
               rc, (unsigned)reg1_hi);
    }
}

static void print_shot_failure(uint16_t idx, uint16_t total, const TdcPulseShot *s)
{
    char req_ns[24];
    char out_ns[24];
    uint8_t reg1_hi = 0U;

    format_ps_as_ns((int64_t)s->plan.req_ps, 0, req_ns);
    format_ps_as_ns((int64_t)s->plan.actual_ps, 0, out_ns);

    if (total > 1U) {
        printf("[TDC-TEST] #%u/%u ", (unsigned)(idx + 1U), (unsigned)total);
    } else {
        printf("[TDC-TEST] ");
    }

    if (s->rc == TDC_GP22_ERR_SELF_TEST || s->rc == TDC_GP22_ERR_SPI) {
        if (g_tdc_dev) {
            (void)tdc_gp22_read_reg1_hi(g_tdc_dev, &reg1_hi);
        }
        printf("FAIL rc=%d reg1_hi=0x%02X | SPI2 offline, check 3.3V/GND & P1-34..40 then send SELF\r\n",
               s->rc, (unsigned)reg1_hi);
    } else if (s->rc == TDC_GP22_ERR_TIMEOUT) {
        printf("FAIL rc=%d | set=%s ns (out=%s ns) | INTN timeout: START not triggered (check P1-31->STA, P1-40->DIS, P1-38->INT)\r\n",
               s->rc, req_ns, out_ns);
    } else if (s->rc == TDC_GP22_ERR_TDC_TIMEOUT) {
        printf("FAIL rc=%d stat=0x%04X | set=%s ns (out=%s ns) | TDC timeout: STA ok, SP1 missing (check P1-32->SP1)\r\n",
               s->rc, (unsigned)s->tdc.status, req_ns, out_ns);
    } else {
        printf("FAIL rc=%d stat=0x%04X raw=0x%08lX | set=%s ns (out=%s ns)\r\n",
               s->rc, (unsigned)s->tdc.status, (unsigned long)s->tdc.raw_res0, req_ns, out_ns);
    }
}

static void handle_command_line(const char *cmd_str)
{
    TdcPulseCmd cmd;
    TdcCmdType type;
    TdcPulseHw hw;
    TdcPulseBatchStats stats;
    uint16_t i;

    type = tdc_pulse_parse_cmd(cmd_str, &cmd);
    if (type == TDC_CMD_NONE) {
        return;
    }
    if (type == TDC_CMD_HELP) {
        print_help_banner();
        return;
    }
    if (type == TDC_CMD_SELF_TEST) {
        run_and_print_self_test();
        return;
    }
    if (type == TDC_CMD_ERR_RANGE) {
        char req_ns[24];
        format_ps_as_ns((int64_t)cmd.interval_ps, 0, req_ns);
        printf("[TDC-TEST] ERR range (%s ns): allowed 4 ~ 1900 ns, repeat 1 ~ %u (e.g. 100, 250ns, 1.5us, 100 10)\r\n",
               req_ns, (unsigned)TDC_PULSE_MAX_REPEAT);
        return;
    }
    if (type != TDC_CMD_MEASURE) {
        printf("[TDC-TEST] ERR syntax \"%s\": send interval in ns (e.g. 100, 250ns, 100 10, SELF, HELP)\r\n",
               cmd_str);
        return;
    }
    if (!g_tdc_dev) {
        return;
    }

    hw.ctx = NULL;
    hw.stage_and_fire = port_stage_and_fire;
    hw.reinit_tdc = port_reinit_tdc;
    hw.delay_us = port_delay_us;

    (void)tdc_pulse_run_batch(g_tdc_dev, &hw, cmd.interval_ps, cmd.repeat_count,
                              TDC_PULSE_TIM_HZ, g_shots_buf, TDC_PULSE_MAX_REPEAT, &stats);

    for (i = 0U; i < cmd.repeat_count; ++i) {
        const TdcPulseShot *s = &g_shots_buf[i];
        /* If batch aborted early due to SPI offline, stop printing unexecuted slots */
        if (i > 0U && s->plan.delta_ticks == 0UL && s->rc == 0) {
            break;
        }
        if (s->rc == TDC_GP22_OK) {
            char req_ns[24];
            char out_ns[24];
            char meas_ns[24];
            char diff_ns[24];

            format_ps_as_ns((int64_t)s->plan.req_ps, 0, req_ns);
            format_ps_as_ns((int64_t)s->plan.actual_ps, 0, out_ns);
            format_ps_as_ns(s->tdc.tof_ps, 0, meas_ns);
            format_ps_as_ns(s->diff_ps, 1, diff_ns);

            if (cmd.repeat_count > 1U) {
                printf("[TDC-TEST] #%u/%u OK | set=%s ns (out=%s ns, %lu ticks) | tdc=%s ns (%ld ps) | diff=%s ns (%+ld ps) | raw=0x%08lX stat=0x%04X\r\n",
                       (unsigned)(i + 1U), (unsigned)cmd.repeat_count,
                       req_ns, out_ns, (unsigned long)s->plan.delta_ticks,
                       meas_ns, (long)s->tdc.tof_ps,
                       diff_ns, (long)s->diff_ps,
                       (unsigned long)s->tdc.raw_res0, (unsigned)s->tdc.status);
            } else {
                printf("[TDC-TEST] OK | set=%s ns (out=%s ns, %lu ticks) | tdc=%s ns (%ld ps) | diff=%s ns (%+ld ps) | raw=0x%08lX stat=0x%04X\r\n",
                       req_ns, out_ns, (unsigned long)s->plan.delta_ticks,
                       meas_ns, (long)s->tdc.tof_ps,
                       diff_ns, (long)s->diff_ps,
                       (unsigned long)s->tdc.raw_res0, (unsigned)s->tdc.status);
            }
        } else {
            print_shot_failure(i, cmd.repeat_count, s);
        }
    }

    if (cmd.repeat_count > 1U && stats.ok_count > 0U) {
        char avg_ns[24];
        char avg_diff_ns[24];

        format_ps_as_ns(stats.avg_tof_ps, 0, avg_ns);
        format_ps_as_ns(stats.avg_diff_ps, 1, avg_diff_ns);
        printf("[TDC-TEST] STAT (%u/%u ok) | avg=%s ns (%ld ps) | diff_avg=%s ns (%+ld ps) | min=%ld ps | max=%ld ps | p2p=%ld ps\r\n",
               (unsigned)stats.ok_count, (unsigned)stats.total_count,
               avg_ns, (long)stats.avg_tof_ps,
               avg_diff_ns, (long)stats.avg_diff_ps,
               (long)stats.min_tof_ps, (long)stats.max_tof_ps, (long)stats.span_ps);
    }
}

int tdc_pulse_port_init(TdcGp22 *tdc_dev)
{
    g_tdc_dev = tdc_dev;
    g_cmd_rx_head = 0U;
    g_cmd_rx_tail = 0U;
    tdc_cmd_line_init(&g_cmd_line);

    if (port_tim5_init() != 0) {
        printf("[TDC-TEST] ERROR: TIM5 dual-pulse init failed\r\n");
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
            printf("[TDC-TEST] ERR: command too long (max 63 chars)\r\n");
        }
    }

    ready = tdc_cmd_line_poll_timeout(&g_cmd_line, now_ms, line_str, sizeof(line_str));
    if (ready > 0) {
        handle_command_line(line_str);
    } else if (ready < 0) {
        printf("[TDC-TEST] ERR: command too long (max 63 chars)\r\n");
    }
}
