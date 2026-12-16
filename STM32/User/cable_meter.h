#ifndef CABLE_METER_H
#define CABLE_METER_H
#include <stdint.h>
#include "tdc_gp22.h"
#include "cable_cal.h"
typedef enum {
    M_IDLE, M_BUSY, M_DONE, M_FPGA, M_TDC, M_TIMEOUT, M_NO_HIT, M_UART,
    M_NEED_LENGTH, M_LOAD_PENDING, M_CAL_PENDING, M_STOP_UNKNOWN,
    M_CAL_BUSY, M_CAL_DONE, M_CAL_FAIL,
    M_LOAD_BUSY, M_LOAD_DONE, M_LOAD_ERR_ADC, M_LOAD_ERR_FREQ
} MeterState;
typedef struct {
    MeterState state;
    uint32_t time_ps, length_mm;
    unsigned count;
    uint32_t cap_deci_pf;
    uint32_t freq_hz;
    uint32_t open_freq_deci_hz;
    uint8_t  cap_valid;
    CableLoadType load_type;
    uint32_t load_res_mohm;
    uint32_t load_res_raw_mohm;
    uint32_t load_cap_deci_pf;
    uint32_t load_total_cap_deci_pf;
    uint32_t load_base_cap_deci_pf;
    int32_t  load_delta_cap_deci_pf;
    uint32_t load_freq_hz;
    uint8_t  load_used_meas_c0;
} CableReading;
extern CableReading meter;
void meter_init(void);
void meter_key(int key);
void meter_abort(void);
void meter_poll(uint32_t now);
int meter_is_busy(void);
TdcGp22 *meter_get_tdc(void);
CableCal *meter_get_cal(void);
void meter_set_speed(uint32_t speed_m_s);
void meter_set_t0(int64_t t0_ps);
void meter_set_external_result(uint32_t time_ps, uint32_t length_mm, unsigned count, MeterState state);
void meter_set_external_cap(uint32_t freq_hz, uint32_t cap_deci_pf, uint8_t valid);
void meter_probe_open_cap_external(void);
int meter_run_load_detect(uint8_t mode, uint32_t custom_len_mm);
#endif
