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

#include "../User/coax_hw.h"
#include "../User/cap_console.h"
#include <math.h>
static CoaxRelayPath mock_relay_path;
static uint32_t mock_settle_ms, cap_since;
static unsigned freq_calls;
static uint32_t alternating_freq;
static int freq_failure_after = -1;
static unsigned relay_cap_visits, relay_res_visits, relay_tdc_visits;
static uint32_t mock_freq_deci_hz;
static uint8_t mock_freq_valid;
static uint32_t mock_adc1_raw = 60000UL, mock_adc2_raw = 59800UL;
static int mock_adc_rc = 0;

void coax_hw_relay_set_path(CoaxRelayPath path, uint32_t settle_ms)
{
    if (path == COAX_PATH_CAP && mock_relay_path != path) cap_since = ticks;
    if (mock_relay_path != path) ticks += settle_ms;
    mock_settle_ms = settle_ms;
    mock_relay_path = path;
    if (path == COAX_PATH_CAP) ++relay_cap_visits;
    if (path == COAX_PATH_RES) ++relay_res_visits;
    if (path == COAX_PATH_TDC) ++relay_tdc_visits;
}
CoaxRelayPath coax_hw_relay_get_path(void) { return mock_relay_path; }
int coax_hw_adc_read(uint8_t samples, CoaxAdcSample *out)
{
    /* CAP must already have been measured BEFORE charging the cable via COAX_PATH_RES (+3.3V)! */
    CHECK(mock_relay_path == COAX_PATH_RES && mock_settle_ms == 350U && relay_cap_visits >= 1U);
    memset(out, 0, sizeof(*out));
    if (mock_adc_rc != 0) return mock_adc_rc;
    out->adc1_raw = mock_adc1_raw;
    out->adc2_raw = mock_adc2_raw;
    out->u1_mv = (mock_adc1_raw * 3300UL) / 65535UL;
    out->u2_mv = (mock_adc2_raw * 3300UL) / 65535UL;
    out->samples = samples;
    return 0;
}
int coax_hw_freq_measure(uint16_t gate_ms, CoaxFreqSample *out)
{
    /* Both open reference and loaded cable start from 0V TDC -> CAP and wait 1500 ms. */
    CHECK(mock_relay_path == COAX_PATH_CAP && (uint32_t)(ticks - cap_since) >= 1500U);
    ++freq_calls;
    CHECK(gate_ms >= 10U && gate_ms <= 60U);
    memset(out, 0, sizeof(*out));
    if (!mock_freq_valid) return -2;
    if (freq_failure_after >= 0 && freq_calls > (unsigned)freq_failure_after) return -2;
    out->freq_deci_hz = alternating_freq && freq_calls % 2U ? alternating_freq : mock_freq_deci_hz;
    out->freq_hz = (out->freq_deci_hz + 5UL) / 10UL;
    out->pulses = 18000UL;
    out->gate_us = 50000UL;
    out->valid = 1U;
    return 0;
}

static uint8_t polarity=1;
void coax_hw_relay_set_polarity(uint8_t v) { polarity=v; }
uint8_t coax_hw_relay_get_polarity(void) { return polarity; }
void coax_hw_relay_set_raw(uint8_t k1,uint8_t k2,uint32_t ms)
{ coax_hw_relay_set_path(k1?(k2?COAX_PATH_RES:COAX_PATH_CAP):COAX_PATH_TDC,ms); }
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
    dirty = 1U;
}

/* Frequency synthesizer is test-only, never linked into firmware. */
static uint32_t freq_for(double cap)
{
    double f=CAL_DEFAULT_F_EMPTY_DECI_HZ * 0.1;
    double inv=1.0/(f*f)+cap/CAL_DEFAULT_K_LC_PF_HZ2;
    return (uint32_t)(10.0/sqrt(inv)+0.5);
}
static void complete(void)
{
    unsigned n=0;
    while (meter_is_busy() && n++<60U) advance(100U);
    CHECK(!meter_is_busy());
}
static void command_text(const char *s)
{
    while (*s) cap_console_uart_rx_byte((uint8_t)*s++);
    cap_console_task();
}
int main(void)
{
    unsigned i;
    uint32_t old_zero,old_rate;
    double old_k;
    meter_init();
    hmi_app_init();
    cap_console_init();
    advance(51);
    CHECK(meter_get_cal()->c0_centi_pf_m==9647UL);
    CHECK(meter_get_cal()->f_empty_deci_hz==5088318UL && meter_get_cal()->cap_zero_cal);
    CHECK(strstr(tx_log,"tLen.txt=\"-- cm\"")!=NULL);
    CHECK(key_at(32,448)==0 && key_at(335,523)==0 && key_at(336,448)==-1);
    CHECK(key_at(992,523)==-1 && key_at(800,524)==-1 && key_at(510,425)==-1);
    key(1); CHECK(meter.state==M_NEED_LENGTH);
    mock_freq_valid=1;mock_freq_deci_hz=freq_for(964.7);
    clear_tx();key(0);
    CHECK(meter.state==M_BUSY && freq_calls==0);
    CHECK(strstr(tx_log,captions[M_BUSY][0])!=NULL);
    key(1);key(2);key(0);CHECK(meter.state==M_BUSY);
    advance(149);CHECK(freq_calls==0);
    advance(1);CHECK(mock_relay_path==COAX_PATH_CAP);
    advance(1499);CHECK(freq_calls==0);
    advance(1);CHECK(freq_calls==1 && meter.state==M_BUSY);
    complete();
    CHECK(meter.state==M_DONE && meter.length_valid && meter.cap_valid);
    CHECK(meter.length_mm==10000UL && meter.time_ps==0 && meter.count==10);
    CHECK(mock_relay_path==COAX_PATH_TDC);
    clear_tx();advance(400);
    CHECK(strstr(tx_log,"tLen.txt=\"1000.0 cm\"")!=NULL);
    CHECK(strstr(tx_log,"tTime.txt=\"-- ns\"")!=NULL);
    CHECK(strstr(tx_log,"96.47 pF/m")!=NULL);
    CHECK(strstr(tx_log,"LM393 cal")!=NULL);
    CHECK(strstr(tx_log,"tCap.txt=\"964.7 pF\"")!=NULL);

    /* Average the LC capacitance, not the frequency. Baseline frequency must match it. */
    mock_freq_deci_hz=freq_for(96.47);
    alternating_freq=freq_for(964.7);
    command_text("1 2\n");complete();
    CHECK(meter.cap_deci_pf>=5305 && meter.cap_deci_pf<=5307);
    CHECK(meter.length_mm>=5499 && meter.length_mm<=5501);
    CHECK(meter.open_freq_deci_hz>freq_for(964.7) && meter.open_freq_deci_hz<freq_for(96.47));
    alternating_freq=0;
    freq_failure_after=(int)freq_calls+1;
    command_text("1 2\n");complete();
    CHECK(meter.state==M_CAP_ERR && meter.count==1 && !meter.length_valid);
    freq_failure_after=-1;

    /* Missing frequency clears stale length and prevents standard LOAD. */
    mock_freq_valid=0;key(0);CHECK(!meter.length_valid && !meter.cap_valid);
    complete();CHECK(meter.state==M_CAP_ERR && !meter.length_mm);
    key(1);CHECK(meter.state==M_NEED_LENGTH);

    /* UART legacy length aliases all use LM393 without any TDC symbols. */
    mock_freq_valid=1;mock_freq_deci_hz=freq_for(96.47);
    command_text("1 10\r\n");CHECK(meter.state==M_BUSY);
    complete();CHECK(meter.length_mm==1000 && meter.time_ps==0);
    command_text("tdc 1\n");complete();CHECK(meter.length_mm==1000 && meter.count==1);
    command_text("CAP 10\n");CHECK(meter.state==M_BUSY);
    command_text("C0 100\n");CHECK(meter_get_cal()->c0_centi_pf_m==9647);
    command_text("STOP\n");CHECK(meter.state==M_IDLE && !meter.length_valid);
    command_text("MEAS 1");ticks+=36;cap_console_task();CHECK(meter.state==M_BUSY);
    complete();CHECK(meter.length_valid);

    /* C0 precision, reset, and reference invalidation. */
    command_text("C0 101.23\n");CHECK(meter_get_cal()->c0_centi_pf_m==10123);
    CHECK(!meter.length_valid && !meter.open_freq_deci_hz);
    command_text("RESET\n");CHECK(meter_get_cal()->c0_centi_pf_m==9647);
    CHECK(meter_get_cal()->f_empty_deci_hz==5088318UL && meter_get_cal()->cap_zero_cal);
    CHECK(meter_get_cal()->r_zero_mohm==2120);

    /* Empty-port zero and known-cable K calibration preserve the given rate. */
    mock_freq_deci_hz=5140000;
    command_text("CALZERO\n");complete();
    CHECK(meter.state==M_ZERO_DONE && meter_get_cal()->cap_zero_cal);
    CHECK(!meter.length_valid && !meter.open_freq_deci_hz);
    old_rate=meter_get_cal()->c0_centi_pf_m;
    mock_freq_deci_hz=3730000;
    key(2);complete();CHECK(meter.state==M_CAL_DONE && meter.length_mm==10000);
    CHECK(meter_get_cal()->c0_centi_pf_m==old_rate);
    CHECK(meter_get_cal()->state==CAL_STATE_SINGLE);
    old_k=meter_get_cal()->k_lc_pf_hz2; old_zero=meter_get_cal()->f_empty_deci_hz;
    mock_freq_valid=0;key(2);complete();CHECK(meter.state==M_CAL_FAIL && !meter.length_valid);
    CHECK(meter_get_cal()->k_lc_pf_hz2==old_k);
    command_text("CALZERO\n");complete();CHECK(meter.state==M_ZERO_FAIL);
    CHECK(meter_get_cal()->f_empty_deci_hz==old_zero);

    /* Establish cable open baseline, then detect resistor even with LC damped. */
    mock_freq_valid=1;mock_freq_deci_hz=3730000;key(0);complete();
    CHECK(meter.length_valid && meter.length_mm==10000);
    mock_adc1_raw=60000;mock_adc2_raw=30000;mock_freq_valid=0;key(1);
    CHECK(meter.state==M_LOAD_DONE && meter.load_type==LOAD_TYPE_RES);
    CHECK(meter.load_res_mohm==17880 && meter.length_valid);
    CHECK(mock_relay_path==COAX_PATH_TDC);
    clear_tx();advance(400);CHECK(strstr(tx_log,"17.9 " UNIT_OHM)!=NULL);
    /* Add exactly 220 pF relative to the saved open frequency. */
    mock_adc2_raw=59800;mock_freq_valid=1;
    mock_freq_deci_hz=(uint32_t)(10.0/sqrt(1.0/(373000.0*373000.0)+220.0/old_k)+0.5);
    key(1);CHECK(meter.state==M_LOAD_DONE && meter.load_type==LOAD_TYPE_CAP);
    CHECK(meter.load_cap_deci_pf>=2199 && meter.load_cap_deci_pf<=2201);
    CHECK(meter.open_freq_deci_hz==3730000 && meter.length_mm==10000);
    mock_freq_deci_hz=3730000;key(1);CHECK(meter.load_type==LOAD_TYPE_OPEN);
    mock_adc_rc=-1;key(1);CHECK(meter.state==M_LOAD_ERR_ADC);
    mock_adc_rc=0;
    /* Direct bare load remains available. */
    command_text("LOAD BARE\n");CHECK(meter.state==M_LOAD_DONE);
    meter_invalidate_reference();
    command_text("LOAD BARE\n");CHECK(meter.load_type==LOAD_TYPE_CAP);
    command_text("LOAD\n");CHECK(meter.state==M_NEED_LENGTH && meter.load_type==LOAD_TYPE_NONE);

    /* Abort, clock wraparound, no delayed execution after UART overflow. */
    key(0);meter_abort();CHECK(meter.state==M_IDLE && !meter.length_valid);
    ticks=0xFFFFFFA0U;key(0);complete();CHECK(meter.state==M_DONE && meter.length_valid);
    for(i=0;i<300;i++)cap_console_uart_rx_byte('1');
    cap_console_task();CHECK(!meter_is_busy());
    command_text("1\n");CHECK(meter.state==M_BUSY);complete();
    command_text("WIDTH 400\n");CHECK(!meter_is_busy());
    command_text("CALP1 10m\n");complete();CHECK(meter.state==M_CAL_DONE);
    command_text("CALP2 10m\n");complete();CHECK(meter.state==M_CAL_DONE);

    /* Screen parser, RX/TX recovery and malformed touch rejection. */
    touch(180,485,1);touch(550,485,0);CHECK(!meter_is_busy());
    for(i=0;i<400;i++) { feed(0x11); }
    advance(1);CHECK(rx_overflows);
    fail_tx=1;dirty=1;advance(400);CHECK(dirty);
    fail_tx=0;advance(51);CHECK(!dirty);
    fail_rx=1;HAL_UART_ErrorCallback(&screen_uart);advance(1);CHECK(need_rearm);
    advance(1);CHECK(!need_rearm);
    printf("PASS: %u CAP length, console, screen and load checks (host only).\n",checks);
    return 0;
}
