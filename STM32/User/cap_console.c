/* USART1 command compatibility for the LM393 branch.
 * The retained pure parser accepts legacy measure aliases; no TDC hardware is called.
 */
#include "cap_console.h"
#include "cable_meter.h"
#include "coax_hw.h"
#include "hmi_app.h"
#include "tdc_pulse_test.h"
#ifndef COAX_HOST_TEST
#include "./SYSTEM/usart/usart.h"
#endif
#include <stdio.h>

#define RX_SIZE 256U
#define RX_MASK (RX_SIZE - 1U)
static volatile uint16_t head, tail;
static volatile uint8_t overflow;
static uint8_t queue[RX_SIZE];
static TdcCmdLine command;

static void help(void)
{
    printf("[CAP-LEN] 1 [N] / MEAS [N] / CAP [N] (1..64), STOP\r\n");
    printf("[CAP-LEN] Open cable end. CALZERO=empty BNC; CAL [10m]=fit K_len only; C0 96.47=pF/m\r\n");
    printf("[CAP-LEN] CALINFO / STAT / RESET / LOAD [BARE|length] / ADC [N] / FREQ [ms] / RELAY\r\n");
    printf("[CAP-LEN] TIME=unavailable; GP22/TIM5 measurement disabled in this branch\r\n");
}

void cap_console_execute(const char *line)
{
    TdcSyncCmd cmd;
    TdcCmdType type = tdc_sync_parse_cmd(line, &cmd);
    CableCal *cal = meter_get_cal();
    int rc = CAL_OK;
    if (type == TDC_CMD_NONE) return;
    if (type < 0) {
        printf("[CAP-LEN] ERR command rc=%d; HELP\r\n", type);
        return;
    }
    if (type == TDC_CMD_STOP || (type == TDC_CMD_TEST_CAP && cmd.cap_off)) {
        meter_abort();
        coax_hw_relay_set_path(COAX_PATH_TDC, COAX_RELAY_SETTLE_MS);
        hmi_app_mark_dirty();
        printf("[CAP-LEN] STOP\r\n");
        return;
    }
    if (type == TDC_CMD_HELP) { help(); return; }
    if (type == TDC_CMD_STATUS || type == TDC_CMD_CAL_INFO) {
        printf("[CAP-LEN] state=%u | length_valid=%u L=%lu.%lu cm | c0=%lu.%02lu pF/m | K_len=%g | K_cap=%g | f_empty=%lu.%lu Hz (%s)\r\n",
               (unsigned)meter.state, meter.length_valid,
               (unsigned long)(meter.length_mm / 10UL), (unsigned long)(meter.length_mm % 10UL),
               (unsigned long)(cal->c0_centi_pf_m / 100UL), (unsigned long)(cal->c0_centi_pf_m % 100UL),
               cal->k_len_pf_hz2, cal->k_lc_pf_hz2, (unsigned long)(cal->f_empty_deci_hz / 10UL),
               (unsigned long)(cal->f_empty_deci_hz % 10UL), cal->cap_zero_cal ? "cal" : "est");
        printf("[CAP-LEN] short_fit=%s | empty_source=%s\r\n",
               cable_cal_short_fit_enabled(cal) ? "linear4" : "off",
               cal->empty_measured ? "CALZERO" : "builtin");
        return;
    }
    if (meter_is_busy()) { printf("[CAP-LEN] BUSY; command rejected\r\n"); return; }
    switch (type) {
    case TDC_CMD_MEASURE:
    case TDC_CMD_TEST_CAP:
        rc = meter_request(M_BUSY, cmd.repeat_count, 0UL,
                           cmd.gate_ms ? cmd.gate_ms : COAX_FREQ_DEFAULT_GATE_MS);
        break;
    case TDC_CMD_SELF_TEST:
    case TDC_CMD_READ_FREQ:
        rc = meter_request(M_BUSY, 1U, 0UL,
                           cmd.gate_ms ? cmd.gate_ms : COAX_FREQ_DEFAULT_GATE_MS);
        break;
    case TDC_CMD_CAL_ZERO:
        rc = meter_request(M_ZERO_BUSY, 10U, 0UL, COAX_FREQ_DEFAULT_GATE_MS);
        break;
    case TDC_CMD_CAL_PT1:
    case TDC_CMD_CAL_PT2:
        printf("[CAP-LEN] CALP alias: calibrate K_len only using this known open cable\r\n");
        /* fall through */
    case TDC_CMD_CAL_SINGLE:
        rc = meter_request(M_CAL_BUSY, 10U, cmd.cal_len_mm, COAX_FREQ_DEFAULT_GATE_MS);
        break;
    case TDC_CMD_SET_C0:
        rc = cable_cal_set_c0(cal, cmd.c0_centi_pf_m);
        if (rc == CAL_OK) {
            cal->state = CAL_STATE_NONE;
            meter_invalidate_reference();
            printf("[CAP-LEN] c0=%lu.%02lu pF/m; open reference cleared\r\n",
                   (unsigned long)(cal->c0_centi_pf_m / 100UL),
                   (unsigned long)(cal->c0_centi_pf_m % 100UL));
        }
        break;
    case TDC_CMD_SET_RS: rc = cable_cal_set_rs(cal, cmd.res_mohm); break;
    case TDC_CMD_SET_RZERO: rc = cable_cal_set_r_zero(cal, cmd.res_mohm); break;
    case TDC_CMD_RESET:
        cable_cal_init(cal);
        meter_invalidate_reference();
        printf("[CAP-LEN] defaults restored; built-in empty reference=508831.8 Hz\r\n");
        break;
    case TDC_CMD_LOAD:
        rc = meter_run_load_detect(cmd.load_mode, cmd.cal_len_mm);
        break;
    case TDC_CMD_READ_ADC: {
        CoaxAdcSample adc;
        coax_hw_relay_set_path(COAX_PATH_RES, COAX_LOAD_RES_SETTLE_MS);
        rc = coax_hw_adc_read(cmd.adc_samples, &adc);
        coax_hw_relay_set_path(COAX_PATH_TDC, COAX_RELAY_SETTLE_MS);
        if (rc == 0) printf("[ADC] U1=%lu mV U2=%lu mV\r\n",
                            (unsigned long)adc.u1_mv, (unsigned long)adc.u2_mv);
        break;
    }
    case TDC_CMD_RELAY:
        if (cmd.relay_act == TDC_RELAY_ACT_TDC)
            coax_hw_relay_set_path(COAX_PATH_TDC, COAX_RELAY_SETTLE_MS);
        else if (cmd.relay_act == TDC_RELAY_ACT_CAP)
            coax_hw_relay_set_path(COAX_PATH_CAP, COAX_CAP_SETTLE_MS);
        else if (cmd.relay_act == TDC_RELAY_ACT_RES)
            coax_hw_relay_set_path(COAX_PATH_RES, COAX_LOAD_RES_SETTLE_MS);
        else if (cmd.relay_act == TDC_RELAY_ACT_POL)
            coax_hw_relay_set_polarity(cmd.relay_active_high);
        else if (cmd.relay_act == TDC_RELAY_ACT_RAW)
            coax_hw_relay_set_raw(cmd.relay_k1, cmd.relay_k2, COAX_CAP_SETTLE_MS);
        printf("[RELAY] path=%u polarity=%u\r\n", (unsigned)coax_hw_relay_get_path(),
               coax_hw_relay_get_polarity());
        break;
    default:
        printf("[CAP-LEN] TDC waveform/time setting unavailable; use C0, CALZERO or CAL\r\n");
        return;
    }
    if (rc != CAL_OK) printf("[CAP-LEN] ERR rc=%d\r\n", rc);
    hmi_app_mark_dirty();
}

void cap_console_init(void)
{
    head = tail = 0U;
    overflow = 0U;
    tdc_cmd_line_init(&command);
    help();
}

void cap_console_uart_rx_byte(uint8_t byte)
{
    uint16_t next = (uint16_t)((head + 1U) & RX_MASK);
    if (overflow) return;
    if (next == tail) { overflow = 1U; return; }
    queue[head] = byte;
    __DMB();
    head = next;
}

void cap_console_task(void)
{
    char text[TDC_PULSE_CMD_BUF_LEN];
    uint32_t now = HAL_GetTick();
    int ready;
#ifndef COAX_HOST_TEST
    if (__HAL_UART_GET_FLAG(&g_uart1_handle, UART_FLAG_ORE | UART_FLAG_FE | UART_FLAG_NE | UART_FLAG_PE))
        __HAL_UART_CLEAR_FLAG(&g_uart1_handle, UART_CLEAR_OREF | UART_CLEAR_FEF | UART_CLEAR_NEF | UART_CLEAR_PEF);
    if (g_uart1_handle.RxState == HAL_UART_STATE_READY)
        (void)HAL_UART_Receive_IT(&g_uart1_handle, (uint8_t *)g_rx_buffer, RXBUFFERSIZE);
#endif
    if (overflow) {
        /* Drop the whole damaged command; never execute its suffix. */
        tail = head;
        tdc_cmd_line_init(&command);
        overflow = 0U;
        printf("[CAP-LEN] RX overflow; command discarded\r\n");
        return;
    }
    while (tail != head) {
        uint8_t byte = queue[tail];
        tail = (uint16_t)((tail + 1U) & RX_MASK);
        ready = tdc_cmd_line_push_byte(&command, byte, now, text, sizeof(text));
        if (ready > 0) cap_console_execute(text);
        else if (ready < 0) printf("[CAP-LEN] ERR command too long\r\n");
    }
    ready = tdc_cmd_line_poll_timeout(&command, now, text, sizeof(text));
    if (ready > 0) cap_console_execute(text);
}
