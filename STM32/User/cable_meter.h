#ifndef CABLE_METER_H
#define CABLE_METER_H
#include <stdint.h>
typedef enum {
    M_IDLE, M_BUSY, M_DONE, M_FPGA, M_TDC, M_TIMEOUT, M_NO_HIT, M_UART,
    M_NEED_LENGTH, M_LOAD_PENDING, M_CAL_PENDING, M_STOP_UNKNOWN
} MeterState;
typedef struct {
    MeterState state;
    uint32_t time_ps, length_mm;
    unsigned count;
} CableReading;
extern CableReading meter;
void meter_init(void);
void meter_key(int key);
void meter_abort(void);
void meter_poll(uint32_t now);
#endif
