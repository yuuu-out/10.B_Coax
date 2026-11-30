#ifndef MEASURE_DEMO_H
#define MEASURE_DEMO_H
#include <stdint.h>
/* Software-only backend. Values are fixtures, never physical measurements. */
typedef enum { DEMO_IDLE, DEMO_DETECTING, DEMO_HOLD, DEMO_FAILED, DEMO_TIMED_OUT } DemoState;
typedef enum { DEMO_OP_NONE, DEMO_OP_LENGTH, DEMO_OP_LOAD, DEMO_OP_CAL } DemoOperation;
typedef enum { DEMO_SUCCESS, DEMO_FAIL, DEMO_TIMEOUT } DemoScenario;
typedef enum { DEMO_LOAD_NONE, DEMO_LOAD_OPEN, DEMO_LOAD_R, DEMO_LOAD_C } DemoLoad;
typedef enum { DEMO_CAL_NONE, DEMO_CAL_RUNNING, DEMO_CAL_READY, DEMO_CAL_FAILED } DemoCalibration;
typedef enum { DEMO_ERROR_NONE, DEMO_ERROR_DATA, DEMO_ERROR_TIMEOUT, DEMO_ERROR_NEED_LENGTH, DEMO_ERROR_UART } DemoError;
typedef struct {
    DemoState state;
    DemoOperation operation;
    DemoScenario scenario, active_scenario;
    DemoLoad selected_load, result_load;
    DemoCalibration calibration;
    DemoError error;
    uint8_t length_valid, load_valid;
    uint16_t length_cm, cable_cap_pf, resistance_tenth_ohm, load_cap_pf;
    uint32_t started_ms, completed_count;
} DemoModel;
#define DEMO_SUCCESS_MS 1200U
#define DEMO_FAILURE_MS 900U
#define DEMO_TIMEOUT_MS 4000U
void demo_init(DemoModel *m);
int demo_set_scenario(DemoModel *m, DemoScenario scenario);
int demo_set_load(DemoModel *m, DemoLoad load);
int demo_start(DemoModel *m, DemoOperation operation, uint32_t now);
int demo_tick(DemoModel *m, uint32_t now);
int demo_abort(DemoModel *m, DemoError error);
#endif
