/* USART2 PA2/PA3 at 115200. Process touch frames outside interrupt context. */
#include "hmi_app.h"
#include "cable_meter.h"
#include <stdio.h>
#define RX_SIZE 256U
#define RX_MASK (RX_SIZE - 1U)
static UART_HandleTypeDef screen_uart;
static uint8_t rx_byte;
static volatile uint8_t rx_queue[RX_SIZE];
static volatile uint16_t rx_head, rx_tail;
static volatile uint32_t rx_overflows, uart_errors;
static volatile uint8_t need_rearm, rx_desync;
static uint32_t busy_since;
static uint32_t last_refresh, last_config, last_rx_tick, press_tick;
static uint8_t dirty, packet[9], packet_used;
static int pressed_key = -1;
static int key_at(uint16_t x, uint16_t y)
{
    if (y < 448 || y >= 524) return -1;
    if (x >= 32 && x < 336) return 0;
    if (x >= 360 && x < 664) return 1;
    if (x >= 688 && x < 992) return 2;
    return -1;
}
static void apply_key(int key)
{
    if (meter_is_busy()) return;
    meter_key(key);
    dirty = 1;
}
static void parse_byte(uint8_t b, uint32_t now)
{
    uint16_t x, y;
    unsigned i, j;
    int key;
    if (packet_used && (uint32_t)(now - last_rx_tick) > 100) {
        packet_used = 0;
        pressed_key = -1;
    }
    last_rx_tick = now;
    if (packet_used == 0 && b != 0x67) return;
    packet[packet_used++] = b;
    if (packet_used != sizeof(packet)) return;
    packet_used = 0;
    if (packet[6] != 0xff || packet[7] != 0xff || packet[8] != 0xff || packet[5] > 1) {
        pressed_key = -1;
        for (i = 1; i < sizeof(packet); ++i) {
            if (packet[i] == 0x67) {
                packet_used = sizeof(packet) - i;
                for (j = 0; j < packet_used; ++j) packet[j] = packet[i + j];
                break;
            }
        }
        return;
    }
    x = ((uint16_t)packet[1] << 8) | packet[2];
    y = ((uint16_t)packet[3] << 8) | packet[4];
    key = key_at(x, y);
    if (packet[5] == 1) {
        pressed_key = key;
        press_tick = now;
    } else {
        if (key >= 0 && key == pressed_key && (uint32_t)(now - press_tick) < 10000) apply_key(key);
        pressed_key = -1;
    }
}
static int screen_cmd(const char *s)
{
    static const uint8_t end[3] = {0xff, 0xff, 0xff};
    uint16_t n = 0;
    while (s[n]) ++n;
    if (HAL_UART_Transmit(&screen_uart, (uint8_t *)s, n, 50) != HAL_OK) return 0;
    return HAL_UART_Transmit(&screen_uart, (uint8_t *)end, 3, 50) == HAL_OK;
}
#include "hmi_text.h"
static int set_text(const char *id, const char *value)
{
    char cmd[128];
    sprintf(cmd, "%s.txt=\"%s\"", id, value);
    return screen_cmd(cmd);
}
static int render(void)
{
    char length[24] = "-- cm", time[24] = "-- ns", count[16] = "--", cap[24] = "-- pF";
    char load_val[24] = "--";
    char msg[96];
    const CableCal *cal = meter_get_cal();
    const char *cal_txt = CAL_NONE;
    const char *type_txt = "--";
    const char *msg_txt = captions[meter.state][1];
    int ok;

    if (cal->state == CAL_STATE_TWO_POINT) cal_txt = CAL_2PT;
    else if (cal->state == CAL_STATE_SINGLE) cal_txt = CAL_SINGLE;

    if (meter.time_ps) {
        unsigned long ps = (unsigned long)meter.time_ps;
        unsigned long mm = (unsigned long)meter.length_mm;
        sprintf(length, "%lu.%lu cm", mm / 10UL, mm % 10UL);
        sprintf(time, "%lu.%03lu ns", ps / 1000UL, ps % 1000UL);
    }
    if (meter.cap_valid) {
        sprintf(cap, "%lu.%lu pF", (unsigned long)(meter.cap_deci_pf / 10UL),
                (unsigned long)(meter.cap_deci_pf % 10UL));
    }
    if (meter.load_type == LOAD_TYPE_OPEN) {
        type_txt = TYPE_OPEN;
    } else if (meter.load_type == LOAD_TYPE_RES) {
        unsigned long tenth_ohm = ((unsigned long)meter.load_res_mohm + 50UL) / 100UL;
        type_txt = TYPE_RES;
        sprintf(load_val, "%lu.%lu " UNIT_OHM, tenth_ohm / 10UL, tenth_ohm % 10UL);
    } else if (meter.load_type == LOAD_TYPE_CAP) {
        type_txt = TYPE_CAP;
        sprintf(load_val, "%lu.%lu pF",
                (unsigned long)(meter.load_cap_deci_pf / 10UL),
                (unsigned long)(meter.load_cap_deci_pf % 10UL));
    }
    if (meter.state != M_IDLE) sprintf(count, "%u", meter.count);

    if (meter.state == M_CAL_DONE) {
        sprintf(msg, "%s vp=%lu t0=%ldps c0=%lu.%lupF/m",
                CAL_SINGLE, (unsigned long)cal->speed_m_s, (long)cal->t0_ps,
                (unsigned long)(cal->c0_deci_pf_m / 10UL),
                (unsigned long)(cal->c0_deci_pf_m % 10UL));
        msg_txt = msg;
    } else if (meter.state == M_DONE && cal->state != CAL_STATE_NONE) {
        sprintf(msg, "%s vp=%lu t0=%ldps",
                MSG_DONE_CAL, (unsigned long)cal->speed_m_s, (long)cal->t0_ps);
        msg_txt = msg;
    } else if (meter.state == M_LOAD_DONE) {
        if (meter.load_type == LOAD_TYPE_RES) {
            unsigned long tenth_ohm = ((unsigned long)meter.load_res_mohm + 50UL) / 100UL;
            sprintf(msg, "%s RL=%lu.%lu" UNIT_OHM,
                    MSG_LOAD_RES, tenth_ohm / 10UL, tenth_ohm % 10UL);
            msg_txt = msg;
        } else if (meter.load_type == LOAD_TYPE_CAP) {
            sprintf(msg, "%s CL=%lu.%lupF (C0=%lu.%lupF)",
                    MSG_LOAD_CAP,
                    (unsigned long)(meter.load_cap_deci_pf / 10UL),
                    (unsigned long)(meter.load_cap_deci_pf % 10UL),
                    (unsigned long)(meter.load_base_cap_deci_pf / 10UL),
                    (unsigned long)(meter.load_base_cap_deci_pf % 10UL));
            msg_txt = msg;
        } else {
            msg_txt = MSG_LOAD_OPEN;
        }
    }

    ok = set_text("tLen", length);
    ok &= set_text("tTime", time);
    ok &= set_text("tCount", count);
    ok &= set_text("tType", type_txt);
    ok &= set_text("tLoad", load_val);
    ok &= set_text("tCap", cap);
    ok &= set_text("tCal", cal_txt);
    ok &= set_text("tMsg", msg_txt);
    ok &= set_text("tState", captions[meter.state][0]);
    return ok;
}
void hmi_app_init(void)
{
    GPIO_InitTypeDef gpio = {0};
    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_USART2_CLK_ENABLE();
    gpio.Pin = GPIO_PIN_2 | GPIO_PIN_3;
    gpio.Mode = GPIO_MODE_AF_PP;
    gpio.Pull = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_HIGH;
    gpio.Alternate = GPIO_AF7_USART2;
    HAL_GPIO_Init(GPIOA, &gpio);
    screen_uart.Instance = USART2;
    screen_uart.Init.BaudRate = 115200;
    screen_uart.Init.WordLength = UART_WORDLENGTH_8B;
    screen_uart.Init.StopBits = UART_STOPBITS_1;
    screen_uart.Init.Parity = UART_PARITY_NONE;
    screen_uart.Init.Mode = UART_MODE_TX_RX;
    screen_uart.Init.HwFlowCtl = UART_HWCONTROL_NONE;
    screen_uart.Init.OverSampling = UART_OVERSAMPLING_16;
    screen_uart.Init.OneBitSampling = UART_ONE_BIT_SAMPLE_DISABLE;
    screen_uart.Init.ClockPrescaler = UART_PRESCALER_DIV1;
    if (HAL_UART_Init(&screen_uart) != HAL_OK) { printf("ERROR: screen UART init\r\n"); while (1) {} }
    busy_since = HAL_GetTick() - 500U;
    rx_head = rx_tail = 0;
    packet_used = need_rearm = rx_desync = 0;
    pressed_key = -1;
    dirty = 1;
    last_refresh = last_config = last_rx_tick = HAL_GetTick();
    HAL_NVIC_SetPriority(USART2_IRQn, 2, 0);
    HAL_NVIC_EnableIRQ(USART2_IRQn);
    if (HAL_UART_Receive_IT(&screen_uart,&rx_byte,1) != HAL_OK) need_rearm = 1;
}
void USART2_IRQHandler(void) { HAL_UART_IRQHandler(&screen_uart); }
void hmi_app_rx_complete(UART_HandleTypeDef *uart)
{
    uint16_t next;
    if (uart->Instance != USART2) return;
    next = (rx_head + 1U) & RX_MASK;
    if (next != rx_tail) { rx_queue[rx_head] = rx_byte; __DMB(); rx_head = next; }
    else { ++rx_overflows; rx_desync = 1; }
    if (HAL_UART_Receive_IT(uart,&rx_byte,1) != HAL_OK) need_rearm = 1;
}
void hmi_app_uart_error(UART_HandleTypeDef *uart)
{
    if (uart->Instance == USART2) { ++uart_errors; need_rearm = 1; }
}
void hmi_app_mark_dirty(void) { dirty = 1; }
void HAL_UART_ErrorCallback(UART_HandleTypeDef *uart) { hmi_app_uart_error(uart); }
void hmi_app_task(void)
{
    uint32_t now = HAL_GetTick();
    uint8_t b;
    if (need_rearm || rx_desync) {
        HAL_NVIC_DisableIRQ(USART2_IRQn);
        HAL_UART_AbortReceive(&screen_uart);
        __HAL_UART_CLEAR_OREFLAG(&screen_uart);
        if (rx_desync) {
            packet_used = 0;
            pressed_key = -1;
            rx_tail = rx_head;
        }
        rx_desync = need_rearm = 0;
        if (HAL_UART_Receive_IT(&screen_uart,&rx_byte,1) != HAL_OK) need_rearm = 1;
        HAL_NVIC_EnableIRQ(USART2_IRQn);
    }
    while (rx_tail != rx_head) {
        b = rx_queue[rx_tail]; rx_tail = (rx_tail + 1U) & RX_MASK; parse_byte(b,now);
    }
    if (meter_is_busy() && dirty) {
        busy_since = now;
        dirty = !render();
        last_refresh = now;
    }
    {
        MeterState before = meter.state;
        meter_poll(HAL_GetTick());
        if (meter.state != before) {
            dirty = 1;
            if (meter.state != M_DONE && meter.state != M_CAL_DONE &&
                meter.state != M_LOAD_DONE && !meter_is_busy()) {
                busy_since = now - 500U;
            }
        }
    }
    /* No periodic UART redraw while timing. Keep successful busy feedback visible. */
    if (meter_is_busy() ||
        ((meter.state == M_DONE || meter.state == M_CAL_DONE || meter.state == M_LOAD_DONE) &&
         (uint32_t)(now - busy_since) < 350U)) return;
    if ((uint32_t)(now-last_config) >= 2000) {
        last_config = now;
        screen_cmd("bkcmd=0"); screen_cmd("sendxy=1");
        dirty = 1;
    }
    if ((dirty || (uint32_t)(now-last_refresh) >= 1000) && (uint32_t)(now-last_refresh) >= 50) {
        dirty = render() ? 0 : 1;
        last_refresh = HAL_GetTick();
    }
}
