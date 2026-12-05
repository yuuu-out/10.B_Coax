/* USART2 PA2/PA3, 115200 8N1. Screen sends 0x67 coordinate frames.
 * All displayed measurements are software-only fixtures (see measure_demo.c).
 * Interrupt RX queues bytes; parsing, mock timing and rendering run in main. */
#include "hmi_app.h"
#include "measure_demo.h"
#include "ui_assets.h"
#include <stdio.h>
#define RX_SIZE 256U
#define RX_MASK (RX_SIZE - 1U)
static UART_HandleTypeDef screen_uart;
static uint8_t rx_byte;
static volatile uint8_t rx_queue[RX_SIZE];
static volatile uint16_t rx_head, rx_tail;
static volatile uint32_t rx_overflows, uart_errors;
static volatile uint8_t need_rearm, rx_desync;
static DemoModel model;
static uint32_t last_refresh, last_config, last_rx_tick, press_tick;
static uint8_t dirty, packet[9], packet_used;
static int pressed_key = -1;
/* Keys 0..2 are measurement operations; 3..5 scenarios; 6..8 loads. */
static int key_at(uint16_t x, uint16_t y)
{
    if (y >= 395 && y < 455) {
        if (x >= 32 && x < 336) return 0;
        if (x >= 360 && x < 664) return 1;
        if (x >= 688 && x < 992) return 2;
    }
    if (y >= 478 && y < 522) {
        if (x >= 128 && x < 232) return 3;
        if (x >= 240 && x < 344) return 4;
        if (x >= 352 && x < 456) return 5;
        if (x >= 592 && x < 720) return 6;
        if (x >= 728 && x < 856) return 7;
        if (x >= 864 && x < 992) return 8;
    }
    return -1;
}
static void apply_key(int key)
{
    int changed = 0;
    uint32_t now = HAL_GetTick();
    if (key >= 0 && key <= 2) changed = demo_start(&model, (DemoOperation)(key + 1), now);
    else if (key >= 3 && key <= 5) changed = demo_set_scenario(&model, (DemoScenario)(key - 3));
    else if (key >= 6 && key <= 8) {
        static const DemoLoad choices[3] = {DEMO_LOAD_R, DEMO_LOAD_C, DEMO_LOAD_OPEN};
        changed = demo_set_load(&model, choices[key - 6]);
    }
    if (changed) dirty = 1;
    printf("SIM key=%d accepted=%d state=%u op=%u scenario=%u error=%u\r\n", key, changed,
           (unsigned)model.state, (unsigned)model.operation, (unsigned)model.scenario, (unsigned)model.error);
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
    if (HAL_UART_Transmit(&screen_uart, (uint8_t *)s, n, 20) != HAL_OK) return 0;
    return HAL_UART_Transmit(&screen_uart, (uint8_t *)end, 3, 20) == HAL_OK;
}
static int screen_pic(unsigned x, unsigned y, unsigned id)
{
    char s[48];
    sprintf(s, "pic %u,%u,%u", x, y, id);
    return screen_cmd(s);
}
static unsigned status_picture(void)
{
    switch (model.state) {
    case DEMO_DETECTING: return UI_STATE_BUSY;
    case DEMO_HOLD: return UI_STATE_HOLD;
    case DEMO_FAILED: return UI_STATE_FAIL;
    case DEMO_TIMED_OUT: return UI_STATE_TIMEOUT;
    default: return UI_STATE_IDLE;
    }
}
static unsigned message_picture(void)
{
    if (model.state == DEMO_DETECTING) return UI_MSG_BUSY;
    if (model.error == DEMO_ERROR_NEED_LENGTH) return UI_MSG_NEED_LENGTH;
    if (model.error == DEMO_ERROR_TIMEOUT) return UI_MSG_TIMEOUT;
    if (model.error == DEMO_ERROR_UART) return UI_MSG_UART;
    if (model.state == DEMO_FAILED) return UI_MSG_FAILED;
    if (model.state == DEMO_HOLD) {
        if (model.operation == DEMO_OP_LENGTH) return UI_MSG_LENGTH_OK;
        if (model.operation == DEMO_OP_LOAD) return UI_MSG_LOAD_OK;
        if (model.operation == DEMO_OP_CAL) return UI_MSG_CAL_OK;
    }
    return UI_MSG_READY;
}
static int render(void)
{
    unsigned type = UI_TYPE_EMPTY, value = UI_VALUE_EMPTY;
    static const unsigned cal_pics[] = {UI_CAL_NONE, UI_CAL_RUNNING, UI_CAL_READY, UI_CAL_FAILED};
    unsigned load_pic = model.selected_load == DEMO_LOAD_R ? UI_LOAD_R :
        (model.selected_load == DEMO_LOAD_C ? UI_LOAD_C : UI_LOAD_OPEN);
    int ok = 1;
    if (model.result_load == DEMO_LOAD_OPEN) type = UI_TYPE_OPEN;
    if (model.result_load == DEMO_LOAD_R) type = UI_TYPE_R;
    if (model.result_load == DEMO_LOAD_C) type = UI_TYPE_C;
    if (model.load_valid) {
        if (model.result_load == DEMO_LOAD_R) value = UI_VALUE_R;
        else if (model.result_load == DEMO_LOAD_C) value = UI_VALUE_C;
        else value = UI_VALUE_OPEN;
    }
    ok &= screen_pic(48,164,status_picture());
    ok &= screen_pic(376,164,type);
    ok &= screen_pic(48,274,model.length_valid ? UI_LENGTH_1500 : UI_LENGTH_EMPTY);
    ok &= screen_pic(376,274,value);
    ok &= screen_pic(704,274,model.length_valid ? UI_C0_1500 : UI_C0_EMPTY);
    ok &= screen_pic(704,164,cal_pics[model.calibration]);
    ok &= screen_pic(152,350,model.calibration == DEMO_CAL_READY ? UI_PARAM_CAL : UI_PARAM_DEFAULT);
    ok &= screen_pic(128,478,UI_SCENARIO_OK + (unsigned)model.scenario);
    ok &= screen_pic(592,478,load_pic);
    ok &= screen_pic(32,556,message_picture());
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
    demo_init(&model);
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
void HAL_UART_ErrorCallback(UART_HandleTypeDef *uart) { hmi_app_uart_error(uart); }
void hmi_app_task(void)
{
    uint32_t now = HAL_GetTick();
    uint8_t b;
    if (need_rearm || rx_desync) {
        HAL_NVIC_DisableIRQ(USART2_IRQn);
        HAL_UART_AbortReceive(&screen_uart);
        __HAL_UART_CLEAR_OREFLAG(&screen_uart);
        packet_used = 0;
        pressed_key = -1;
        rx_tail = rx_head;
        rx_desync = need_rearm = 0;
        if (HAL_UART_Receive_IT(&screen_uart,&rx_byte,1) != HAL_OK) need_rearm = 1;
        HAL_NVIC_EnableIRQ(USART2_IRQn);
        if (demo_abort(&model,DEMO_ERROR_UART)) dirty = 1;
    }
    while (rx_tail != rx_head) {
        b = rx_queue[rx_tail]; rx_tail = (rx_tail + 1U) & RX_MASK; parse_byte(b,now);
    }
    if (demo_tick(&model,now)) {
        dirty = 1;
        printf("SIM complete state=%u error=%u length=%u cm load=%u\r\n",(unsigned)model.state,
               (unsigned)model.error,(unsigned)model.length_cm,(unsigned)model.result_load);
    }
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
uint8_t hmi_app_is_pulse_active(void)
{
    return (model.state == DEMO_DETECTING &&
            (model.operation == DEMO_OP_LENGTH || model.operation == DEMO_OP_CAL)) ? 1U : 0U;
}
