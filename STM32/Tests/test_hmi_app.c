#include <assert.h>
#include <string.h>
#include <stdio.h>
#include "../User/hmi_app.c"

static uint32_t ticks;
static char tx_log[131072];
static size_t tx_used;
static unsigned checks;
static int fail_tx, fail_rx;

uint32_t HAL_GetTick(void) { return ticks; }
void HAL_GPIO_WritePin(void *p, uint32_t n, GPIO_PinState s) { (void)p; (void)n; (void)s; }
void HAL_GPIO_Init(void *p, GPIO_InitTypeDef *g) { (void)p; assert(g->Pull == GPIO_NOPULL); }
int HAL_UART_Init(UART_HandleTypeDef *u) { assert(u->Init.BaudRate == 115200); return HAL_OK; }
int HAL_UART_Receive_IT(UART_HandleTypeDef *u, uint8_t *p, uint16_t n)
{
    (void)u; (void)p; (void)n;
    if (fail_rx) { fail_rx = 0; return 1; }
    return HAL_OK;
}
int HAL_UART_Transmit(UART_HandleTypeDef *u, uint8_t *p, uint16_t n, uint32_t t)
{
    (void)u; (void)t;
    if (fail_tx) return 1;
    if (tx_used + n < sizeof(tx_log)) {
        memcpy(tx_log + tx_used, p, n);
        tx_used += n;
        tx_log[tx_used] = 0;
    }
    return HAL_OK;
}
void HAL_NVIC_SetPriority(int a, int b, int c) { (void)a; (void)b; (void)c; }
void HAL_NVIC_EnableIRQ(int a) { (void)a; }
void HAL_NVIC_DisableIRQ(int a) { (void)a; }
void HAL_UART_IRQHandler(UART_HandleTypeDef *u) { (void)u; }
void HAL_UART_AbortReceive(UART_HandleTypeDef *u) { (void)u; }

#define CHECK(e) do { assert(e); ++checks; } while (0)

static void feed(uint8_t b) { rx_byte = b; hmi_app_rx_complete(&screen_uart); }
static void touch(unsigned x, unsigned y, unsigned event)
{
    uint8_t b[] = { 0x67, (uint8_t)(x >> 8), (uint8_t)(x & 255),
                    (uint8_t)(y >> 8), (uint8_t)(y & 255), (uint8_t)event,
                    255, 255, 255 };
    unsigned i;
    for (i = 0; i < sizeof(b); ++i) feed(b[i]);
    hmi_app_task();
}

#include "../User/tdc_gp22_port.h"
#include "../User/tdc_pulse_port.h"

static int bad_fire, en, tim_stopped;
static unsigned fire_count, cfg_calls, reg0_writes;
static int shot_rc_mode; /* 0 = normal sequence, -4 = INTN timeout, -5 = TDC timeout, 1 = first N ok */
static unsigned valid_quota;
static int64_t shot_seq_ps[10];

int tdc_pulse_hw_init(void)
{
    return 0;
}
int tdc_pulse_hw_fire_one(void)
{
    if (bad_fire) return -1;
    assert(en == 1); /* GP22 EN_START must be enabled before firing pulse */
    tim_stopped = 0;
    ++fire_count;
    return 0;
}
void tdc_pulse_hw_stop(void)
{
    tim_stopped = 1;
}
void tdc_pulse_hw_delay_us(uint32_t us)
{
    (void)us;
}

static uint32_t tick(void *p) { (void)p; return ticks; }
static void gate(void *p, uint8_t v) { (void)p; en = v; }

int tdc_gp22_port_configure(TdcGp22 *t, const TdcGp22Config *c)
{
    (void)c;
    ++cfg_calls;
    memset(t, 0, sizeof(*t));
    t->bus.get_tick_ms = tick;
    t->bus.set_en_start = gate;
    t->regs[0] = 0x00241200UL;
    en = 0;
    t->initialized = 1U;
    return 0;
}
int tdc_gp22_write_reg(TdcGp22 *t, uint8_t reg_idx, uint32_t value)
{
    (void)t; (void)value;
    if (reg_idx == 0U) ++reg0_writes;
    return 0;
}
int tdc_gp22_read_reg1_hi(TdcGp22 *t, uint8_t *out_hi)
{
    (void)t;
    *out_hi = 0x01U;
    return 0;
}
int tdc_gp22_arm(TdcGp22 *t)
{
    (void)t;
    return 0;
}
int tdc_gp22_wait_and_read(TdcGp22 *t, uint32_t ms, TdcGp22Result *r)
{
    unsigned idx = (fire_count > 0U) ? ((fire_count - 1U) % 10U) : 0U;
    (void)t; (void)ms;
    memset(r, 0, sizeof(*r));
    if (shot_rc_mode == -4) {
        return TDC_GP22_ERR_TIMEOUT;
    }
    if (shot_rc_mode == -5) {
        r->status = 0x0201U;
        return TDC_GP22_ERR_TDC_TIMEOUT;
    }
    if (shot_rc_mode == 1 && fire_count > valid_quota) {
        r->status = 0x0201U;
        return TDC_GP22_ERR_TDC_TIMEOUT;
    }
    r->hits_ch1 = 1U;
    r->status = 0x0009U;
    r->raw_res0 = 0x00003520UL;
    r->tof_ps = shot_seq_ps[idx];
    return TDC_GP22_OK;
}

static void key(unsigned i)
{
    touch(180 + 328 * i, 485, 1);
    touch(180 + 328 * i, 485, 0);
}
static void advance(unsigned ms)
{
    ticks += ms;
    hmi_app_task();
}
static void clear_tx(void)
{
    tx_used = 0;
    tx_log[0] = 0;
}

int main(void)
{
    /* Real 10 m cable 10-shot sequence measured on hardware (avg = 103,761 ps -> 1000.0 cm) */
    static const int64_t real_10m_shots[10] = {
        103745, 103683, 103714, 103729, 103836,
        103760, 103760, 103760, 103806, 103821
    };
    unsigned i;
    for (i = 0; i < 10U; ++i) shot_seq_ps[i] = real_10m_shots[i];

    meter_init();
    hmi_app_init();
    advance(51);
    CHECK(cfg_calls == 1U && !en && fire_count == 0U && strstr(tx_log, "tLen.txt=\"-- cm\""));
    CHECK(key_at(32, 448) == 0 && key_at(335, 523) == 0 && key_at(336, 448) == -1);
    CHECK(key_at(992, 523) == -1 && key_at(800, 524) == -1 && key_at(510, 425) == -1);

    /* Load & Cal before Length */
    key(1); CHECK(meter.state == M_NEED_LENGTH);
    key(2); CHECK(meter.state == M_CAL_PENDING);
    touch(180, 485, 1); touch(550, 485, 0); CHECK(fire_count == 0U);
    feed(0x67); feed(0); advance(101); feed(0x11); hmi_app_task();

    /* Tap [Length]: does NOT re-reset GP22 crystal (cfg_calls stays 1), fires Shot #1 immediately */
    clear_tx();
    key(0);
    CHECK(cfg_calls == 1U && reg0_writes == 1U);
    CHECK(meter.state == M_BUSY && fire_count == 1U && !en && strstr(tx_log, captions[M_BUSY][0]));
    /* Busy state rejects duplicate presses */
    key(1); key(2); key(0);
    CHECK(meter.state == M_BUSY && fire_count == 1U);

    /* Screen UART error / noise mid-measurement does NOT abort measurement or show M_UART */
    HAL_UART_ErrorCallback(&screen_uart);
    for (i = 0; i < 9U; ++i) advance(1);
    CHECK(meter.state == M_DONE && fire_count == 10U && meter.count == 10U && !en && tim_stopped);
    CHECK(meter.time_ps == 103761U && meter.length_mm == 10000U);

    /* Screen UART error or RX overflow after completion does NOT overwrite M_DONE with M_UART */
    HAL_UART_ErrorCallback(&screen_uart);
    for (i = 0; i < 400U; ++i) feed(0x11);
    advance(1);
    CHECK(rx_overflows && meter.state == M_DONE && meter.length_mm == 10000U);

    /* Screen renders 1000.0 cm, 103.761 ns, N=10 after 350 ms busy display hold */
    clear_tx();
    advance(400);
    CHECK(strstr(tx_log, "tLen.txt=\"1000.0 cm\"") != NULL);
    CHECK(strstr(tx_log, "tTime.txt=\"103.761 ns\"") != NULL);
    CHECK(strstr(tx_log, "tCount.txt=\"10\"") != NULL);

    /* Load button now sees valid length reference */
    key(1);
    CHECK(meter.state == M_LOAD_PENDING && meter.time_ps == 103761U);

    /* External PC UART command (`1` / `1 10`) result syncs directly onto serial screen */
    clear_tx();
    meter_set_external_result(51880U, 5000U, 10U, M_DONE);
    hmi_app_mark_dirty();
    advance(60);
    CHECK(strstr(tx_log, "tLen.txt=\"500.0 cm\"") != NULL);
    CHECK(strstr(tx_log, "tTime.txt=\"51.880 ns\"") != NULL);
    CHECK(strstr(tx_log, "tCount.txt=\"10\"") != NULL);

    /* PC UART `SPEED` update also applies to screen button clicks */
    meter_set_speed(200000000UL);
    fire_count = 0U;
    key(0);
    for (i = 0; i < 9U; ++i) advance(1);
    CHECK(meter.state == M_DONE && meter.length_mm == 10376U);
    meter_set_speed(192750648UL);

    /* Partial hits: even 1/10 or 4/10 valid shots succeed to M_DONE (matches `1 10` behavior) */
    shot_rc_mode = 1;
    valid_quota = 4U;
    fire_count = 0U;
    key(0);
    for (i = 0; i < 9U; ++i) advance(1);
    CHECK(meter.state == M_DONE && meter.count == 4U && meter.length_mm >= 9994U && meter.length_mm <= 9998U);

    valid_quota = 1U;
    fire_count = 0U;
    key(0);
    for (i = 0; i < 9U; ++i) advance(1);
    CHECK(meter.state == M_DONE && meter.count == 1U && meter.time_ps == 103745U);

    /* 0/10 hits clears old reading cleanly (no fabricated values) */
    shot_rc_mode = -4;
    fire_count = 0U;
    clear_tx();
    key(0);
    CHECK(!meter.time_ps && strstr(tx_log, "tLen.txt=\"-- cm\""));
    for (i = 0; i < 9U; ++i) advance(1);
    CHECK(meter.state == M_TIMEOUT && fire_count == 10U && !meter.time_ps && !en);

    shot_rc_mode = -5;
    fire_count = 0U;
    key(0);
    for (i = 0; i < 9U; ++i) advance(1);
    CHECK(meter.state == M_NO_HIT && !meter.time_ps && !en);
    shot_rc_mode = 0;

    /* Pulse HW fire failure records timeout cleanly without M_TDC crash */
    bad_fire = 1;
    fire_count = 0U;
    key(0);
    for (i = 0; i < 9U; ++i) advance(1);
    CHECK(meter.state == M_TIMEOUT && !meter.time_ps && !en);
    bad_fire = 0;

    /* 32-bit millisecond wraparound across 10 shots */
    ticks = 0xFFFFFFFCU;
    fire_count = 0U;
    key(0);
    for (i = 0; i < 9U; ++i) advance(1);
    CHECK(meter.state == M_DONE && fire_count == 10U && meter.length_mm == 10000U);

    /* Screen TX retry & RX rearm recovery */
    fail_tx = 1; dirty = 1; advance(400); CHECK(dirty);
    fail_tx = 0; advance(51); CHECK(!dirty);
    fail_rx = 1; HAL_UART_ErrorCallback(&screen_uart); advance(1); CHECK(need_rearm);
    advance(1); CHECK(!need_rearm);

    printf("PASS: %u display and 10-shot TDC acquisition checks (host only).\n", checks);
    return 0;
}
