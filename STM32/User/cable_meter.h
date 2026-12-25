#ifndef CABLE_METER_H
#define CABLE_METER_H
#include <stdint.h>
#include "cable_cal.h"
typedef enum {
    M_IDLE, M_BUSY, M_DONE, M_FPGA, M_TDC, M_TIMEOUT, M_NO_HIT, M_UART,
    M_NEED_LENGTH, M_LOAD_PENDING, M_CAL_PENDING, M_STOP_UNKNOWN,
    M_CAL_BUSY, M_CAL_DONE, M_CAL_FAIL,
    M_LOAD_BUSY, M_LOAD_DONE, M_LOAD_ERR_ADC, M_LOAD_ERR_FREQ,
    M_CAP_ERR, M_ZERO_BUSY, M_ZERO_DONE, M_ZERO_FAIL
} MeterState;
typedef struct {
    MeterState state;
    uint32_t time_ps, length_mm; /* time_ps stays zero in this LM393 branch */
    uint32_t raw_length_mm;     /* K_len conversion before piecewise correction */
    unsigned count;
    uint32_t cap_deci_pf;
    uint32_t freq_hz;
    uint32_t open_freq_deci_hz;
    uint8_t  cap_valid;
    uint8_t  length_valid;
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
CableCal *meter_get_cal(void);
int meter_request(MeterState operation, uint16_t count, uint32_t reference_mm, uint16_t gate_ms);
void meter_invalidate_reference(void);
int meter_run_load_detect(uint8_t mode, uint32_t custom_len_mm);
#endif
