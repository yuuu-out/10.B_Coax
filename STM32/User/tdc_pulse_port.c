/* STM32H743IIT6 CB V1.5 TIM5 dual-pin synchronous continuous 400 ns pulse
 * generator & USART1 CLI bridge.
 *
 * Pinout on Header P1:
 *   P1-31 (PH10, TIM5_CH1 AF2) -> Sync pulse output 1 (e.g. Scope CH1 / TDC STA)
 *   P1-32 (PH11, TIM5_CH2 AF2) -> Sync pulse output 2 (e.g. OPA690 / Cable TDR input)
 *
 * Both channels share TIM5->CNT in PWM Mode 2 with identical CCR1 == CCR2,
 * producing simultaneous 400.00 ns (96-tick) positive pulses at 1.000 kHz
 * (240,000 ticks = 1.000 ms) upon receiving a UART start command, and parking
 * strictly LOW (0 V) at boot and upon STOP without truncating an in-flight pulse.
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
static TdcCmdLine g_cmd_line;
static TdcSyncCtrl g_sync_ctrl;

static volatile uint8_t g_cmd_rx_q[CMD_RX_Q_SIZE];
static volatile uint16_t g_cmd_rx_head;
static volatile uint16_t g_cmd_rx_tail;

/* Keep TDC-GP22 EN_START (DIS) safely LOW and SSN/RSTN idle HIGH if CJMCU-22
 * remains plugged into P1-34..40 while testing cable waveforms on the scope. */
static void port_park_gp22_quiet(void)
{
    GPIO_InitTypeDef gpio = {0};

    __HAL_RCC_GPIOB_CLK_ENABLE();
    __HAL_RCC_GPIOD_CLK_ENABLE();

    HAL_GPIO_WritePin(TDC_GP22_SSN_PORT, TDC_GP22_SSN_PIN, GPIO_PIN_SET);
    HAL_GPIO_WritePin(TDC_GP22_RSTN_PORT, TDC_GP22_RSTN_PIN, GPIO_PIN_SET);
    HAL_GPIO_WritePin(TDC_GP22_EN_START_PORT, TDC_GP22_EN_START_PIN, GPIO_PIN_RESET);

    gpio.Pin = TDC_GP22_SSN_PIN;
    gpio.Mode = GPIO_MODE_OUTPUT_PP;
    gpio.Pull = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(TDC_GP22_SSN_PORT, &gpio);

    gpio.Pin = TDC_GP22_RSTN_PIN | TDC_GP22_EN_START_PIN;
    HAL_GPIO_Init(GPIOD, &gpio);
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
            /* Strictly inside LOW phase with >= 200 ns margin: stop immediately at LOW */
            TDC_PULSE_TIM_INSTANCE->CR1 &= ~(TIM_CR1_CEN | TIM_CR1_OPM);
            TDC_PULSE_TIM_INSTANCE->CNT = 0UL;
            TDC_PULSE_TIM_INSTANCE->SR = 0UL;
            __DSB();
            __set_PRIMASK(primask);
            return 0;
        }

        /* Near or inside the 400 ns HIGH pulse: arm OPM so hardware completes
         * the full pulse width and auto-clears CEN on the ARR->0 falling edge. */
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

static int port_start_continuous(void *ctx, const TdcSyncPlan *plan)
{
    (void)ctx;
    if (!plan) {
        return -1;
    }

    TDC_PULSE_TIM_INSTANCE->CR1 &= ~(TIM_CR1_CEN | TIM_CR1_OPM);
    TDC_PULSE_TIM_INSTANCE->CCR1 = plan->ccr1;
    TDC_PULSE_TIM_INSTANCE->CCR2 = plan->ccr2;
    TDC_PULSE_TIM_INSTANCE->ARR = plan->arr;
    TDC_PULSE_TIM_INSTANCE->CNT = plan->start_cnt; /* < CCR1/CCR2 -> starts LOW, 1st pulse in 100 ns */
    TDC_PULSE_TIM_INSTANCE->SR = 0UL;
    __DSB();

    TDC_PULSE_TIM_INSTANCE->CR1 |= TIM_CR1_CEN;
    return 0;
}

static int port_fire_single(void *ctx, const TdcSyncPlan *plan)
{
    uint32_t guard;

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

    TDC_PULSE_TIM_INSTANCE->CR1 |= (TIM_CR1_OPM | TIM_CR1_CEN);

    guard = 200000UL;
    while (((TDC_PULSE_TIM_INSTANCE->CR1 & TIM_CR1_CEN) != 0UL) && (guard > 0UL)) {
        guard--;
    }
    TDC_PULSE_TIM_INSTANCE->CR1 &= ~(TIM_CR1_CEN | TIM_CR1_OPM);
    TDC_PULSE_TIM_INSTANCE->CNT = 0UL;
    return (guard > 0UL) ? 0 : -1;
}

static int port_tim5_init(const TdcSyncPlan *init_plan)
{
    GPIO_InitTypeDef gpio = {0};
    TIM_OC_InitTypeDef oc = {0};

    if (!init_plan) {
        return -1;
    }

    __HAL_RCC_GPIOH_CLK_ENABLE();
    __HAL_RCC_TIM5_CLK_ENABLE();

    /* Configure TIM5 in PWM Mode 2 while stopped (CNT=0 < CCR1/CCR2 -> both LOW)
     * before routing PH10/PH11 to AF2, guaranteeing zero power-on glitch. */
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

    TDC_PULSE_TIM_INSTANCE->CR1 &= ~(TIM_CR1_CEN | TIM_CR1_OPM);
    TDC_PULSE_TIM_INSTANCE->CNT = 0UL;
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

static void format_ps_as_ns(uint32_t ps, char *buf)
{
    uint32_t centi_ns = (ps + 5UL) / 10UL;
    sprintf(buf, "%lu.%02lu", (unsigned long)(centi_ns / 100UL),
            (unsigned long)(centi_ns % 100UL));
}

static void format_ns_as_us(uint32_t ns, char *buf)
{
    uint32_t centi_us = (ns + 5UL) / 10UL;
    sprintf(buf, "%lu.%02lu", (unsigned long)(centi_us / 100UL),
            (unsigned long)(centi_us % 100UL));
}

static void print_state_line(const char *tag)
{
    char w_ns[24];
    char p_us[24];

    format_ps_as_ns(g_sync_ctrl.plan.actual_width_ps, w_ns);
    format_ns_as_us(g_sync_ctrl.plan.actual_period_ns, p_us);
    printf("[PULSE] %s | P1-31(PH10) & P1-32(PH11) sync | state=%s | width=%s ns (%lu ticks) | period=%s us (%lu Hz)\r\n",
           tag,
           g_sync_ctrl.running ? "ON" : "OFF(LOW)",
           w_ns, (unsigned long)g_sync_ctrl.plan.width_ticks,
           p_us, (unsigned long)g_sync_ctrl.plan.actual_freq_hz);
}

static void print_help_banner(void)
{
    printf("[PULSE] Pins   : P1-31 (PH10 / TIM5_CH1) & P1-32 (PH11 / TIM5_CH2), 3.3V sync output (0 ns skew)\r\n");
    printf("[PULSE] Default: width = 400.00 ns (96 ticks), period = 1000.00 us (1000 Hz, same as FPGA pulse_gen)\r\n");
    printf("[PULSE] Cmds   : 1 / START / ON  -> start continuous sync pulses | 0 / STOP / OFF -> stop (park LOW)\r\n");
    printf("[PULSE] Extras : SINGLE (1 shot) | FREQ <10..200000>[Hz|kHz] | WIDTH <8..10000>[ns] | RESET | STAT | HELP\r\n");
    printf("[PULSE] Scope  : DC 1V/div, Normal trigger rising ~1.2V (use series 50 ohm or OPA690 when driving coax)\r\n");
}

static void handle_command_line(const char *cmd_str)
{
    TdcSyncCmd cmd;
    TdcCmdType type;
    TdcSyncHw hw;
    uint8_t already_on = 0U;
    int rc;

    type = tdc_sync_parse_cmd(cmd_str, &cmd);
    if (type == TDC_CMD_NONE) {
        return;
    }
    if (type == TDC_CMD_HELP) {
        print_help_banner();
        print_state_line("STAT");
        return;
    }
    if (type == TDC_CMD_STATUS) {
        print_state_line("STAT");
        return;
    }
    if (type == TDC_CMD_ERR_RANGE) {
        printf("[PULSE] ERR range \"%s\": FREQ allowed 10 ~ 200000 Hz, WIDTH allowed 8 ~ 10000 ns (and < period)\r\n",
               cmd_str);
        return;
    }
    if (type == TDC_CMD_ERR_SYNTAX) {
        printf("[PULSE] ERR cmd \"%s\": send 1 / START / ON to start 400ns 1kHz sync pulses, 0 / STOP / OFF to stop, HELP\r\n",
               cmd_str);
        return;
    }

    hw.ctx = NULL;
    hw.start_continuous = port_start_continuous;
    hw.stop_continuous = port_stop_continuous;
    hw.fire_single = port_fire_single;

    rc = tdc_sync_ctrl_apply(&g_sync_ctrl, &hw, &cmd, &already_on);
    if (rc == TDC_SYNC_ERR_PARAM) {
        printf("[PULSE] ERR param \"%s\": pulse width must remain at least 200 ns shorter than period\r\n",
               cmd_str);
        return;
    }
    if (rc != TDC_SYNC_OK) {
        printf("[PULSE] ERR hardware timer apply failed (rc=%d)\r\n", rc);
        return;
    }

    if (type == TDC_CMD_STOP) {
        printf("[PULSE] OFF | P1-31(PH10) & P1-32(PH11) stopped cleanly and parked LOW (0 V)\r\n");
    } else if (type == TDC_CMD_START) {
        print_state_line(already_on ? "ALREADY ON" : "ON");
    } else if (type == TDC_CMD_SINGLE) {
        print_state_line("SINGLE OK");
    } else if (type == TDC_CMD_RESET) {
        print_state_line("RESET");
    } else {
        print_state_line("CFG");
    }
}

int tdc_pulse_port_init(void)
{
    g_cmd_rx_head = 0U;
    g_cmd_rx_tail = 0U;
    tdc_cmd_line_init(&g_cmd_line);
    (void)tdc_sync_ctrl_init(&g_sync_ctrl, TDC_PULSE_TIM_HZ);

    port_park_gp22_quiet();

    if (port_tim5_init(&g_sync_ctrl.plan) != 0) {
        printf("[PULSE] ERROR: TIM5 synchronous dual-pulse init failed\r\n");
        return -1;
    }

    print_help_banner();
    print_state_line("READY");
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
            printf("[PULSE] ERR: command too long (max 63 chars)\r\n");
        }
    }

    ready = tdc_cmd_line_poll_timeout(&g_cmd_line, now_ms, line_str, sizeof(line_str));
    if (ready > 0) {
        handle_command_line(line_str);
    } else if (ready < 0) {
        printf("[PULSE] ERR: command too long (max 63 chars)\r\n");
    }
}
