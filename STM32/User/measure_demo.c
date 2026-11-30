#include "measure_demo.h"
#include <string.h>
void demo_init(DemoModel *m)
{
    memset(m, 0, sizeof(*m));
    m->state = DEMO_IDLE;
    m->selected_load = DEMO_LOAD_R;
}
int demo_set_scenario(DemoModel *m, DemoScenario scenario)
{
    if (m->state == DEMO_DETECTING || (unsigned)scenario > DEMO_TIMEOUT) return 0;
    m->scenario = scenario;
    return 1;
}
int demo_set_load(DemoModel *m, DemoLoad load)
{
    if (m->state == DEMO_DETECTING || load < DEMO_LOAD_OPEN || load > DEMO_LOAD_C) return 0;
    m->selected_load = load;
    return 1;
}
int demo_start(DemoModel *m, DemoOperation operation, uint32_t now)
{
    if (m->state == DEMO_DETECTING || operation < DEMO_OP_LENGTH || operation > DEMO_OP_CAL) return 0;
    m->operation = operation;
    m->error = DEMO_ERROR_NONE;
    m->result_load = DEMO_LOAD_NONE;
    m->load_valid = 0;
    m->resistance_tenth_ohm = m->load_cap_pf = 0;
    if (operation == DEMO_OP_LOAD && !m->length_valid) {
        m->state = DEMO_FAILED;
        m->error = DEMO_ERROR_NEED_LENGTH;
        return 1;
    }
    if (operation != DEMO_OP_LOAD) {
        m->length_valid = 0;
        m->length_cm = m->cable_cap_pf = 0;
    }
    if (operation == DEMO_OP_CAL) m->calibration = DEMO_CAL_RUNNING;
    m->state = DEMO_DETECTING;
    m->active_scenario = m->scenario;
    m->started_ms = now;
    return 1;
}
int demo_abort(DemoModel *m, DemoError error)
{
    if (m->state != DEMO_DETECTING) return 0;
    m->state = error == DEMO_ERROR_TIMEOUT ? DEMO_TIMED_OUT : DEMO_FAILED;
    m->error = error;
    m->load_valid = 0;
    m->result_load = DEMO_LOAD_NONE;
    if (m->operation == DEMO_OP_CAL) m->calibration = DEMO_CAL_FAILED;
    return 1;
}
int demo_tick(DemoModel *m, uint32_t now)
{
    uint32_t elapsed;
    if (m->state != DEMO_DETECTING) return 0;
    elapsed = (uint32_t)(now - m->started_ms);
    if (m->active_scenario == DEMO_TIMEOUT) {
        if (elapsed >= DEMO_TIMEOUT_MS) return demo_abort(m, DEMO_ERROR_TIMEOUT);
        return 0;
    }
    if (m->active_scenario == DEMO_FAIL) {
        if (elapsed >= DEMO_FAILURE_MS) return demo_abort(m, DEMO_ERROR_DATA);
        return 0;
    }
    if (elapsed < DEMO_SUCCESS_MS) return 0;
    /* Fixtures: the mock backend is the only producer of these values. */
    if (m->operation == DEMO_OP_LENGTH) {
        m->length_cm = 1500;
        m->cable_cap_pf = 1500;
        m->length_valid = 1;
        m->result_load = DEMO_LOAD_OPEN;
    } else if (m->operation == DEMO_OP_LOAD) {
        m->result_load = m->selected_load;
        m->load_valid = 1;
        if (m->result_load == DEMO_LOAD_R) m->resistance_tenth_ohm = 200;
        if (m->result_load == DEMO_LOAD_C) m->load_cap_pf = 200;
    } else if (m->operation == DEMO_OP_CAL) {
        m->calibration = DEMO_CAL_READY;
    }
    m->state = DEMO_HOLD;
    ++m->completed_count;
    return 1;
}
