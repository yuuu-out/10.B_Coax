#include <assert.h>
#include <stdio.h>
#include "../User/measure_demo.h"
static unsigned checks;
#define CHECK(e) do { assert(e); ++checks; } while (0)
int main(void)
{
 DemoModel m; uint32_t start;
 demo_init(&m);CHECK(m.state==DEMO_IDLE && !m.length_valid && !m.load_valid);
 CHECK(m.selected_load==DEMO_LOAD_R && m.calibration==DEMO_CAL_NONE);
 CHECK(!demo_start(&m,DEMO_OP_NONE,0));
 CHECK(demo_start(&m,DEMO_OP_LOAD,0));CHECK(m.state==DEMO_FAILED && m.error==DEMO_ERROR_NEED_LENGTH);
 CHECK(demo_start(&m,DEMO_OP_LENGTH,100));CHECK(m.state==DEMO_DETECTING && !m.length_valid);
 start=m.started_ms;CHECK(!demo_start(&m,DEMO_OP_CAL,200) && m.started_ms==start);
 CHECK(!demo_set_scenario(&m,DEMO_FAIL));CHECK(!demo_set_load(&m,DEMO_LOAD_C));
 CHECK(!demo_tick(&m,1299) && m.state==DEMO_DETECTING);
 CHECK(demo_tick(&m,1300));CHECK(m.state==DEMO_HOLD && m.length_valid && m.length_cm==1500 && m.cable_cap_pf==1500);
 CHECK(m.result_load==DEMO_LOAD_OPEN && !m.load_valid);
 CHECK(!demo_tick(&m,9000) && m.completed_count==1);
 CHECK(demo_start(&m,DEMO_OP_LOAD,2000));CHECK(!m.load_valid && m.length_valid);
 CHECK(demo_tick(&m,3200));CHECK(m.load_valid && m.result_load==DEMO_LOAD_R && m.resistance_tenth_ohm==200);
 CHECK(demo_set_load(&m,DEMO_LOAD_C));CHECK(demo_start(&m,DEMO_OP_LOAD,4000));
 CHECK(demo_tick(&m,5200));CHECK(m.result_load==DEMO_LOAD_C && m.load_cap_pf==200 && !m.resistance_tenth_ohm);
 CHECK(demo_set_load(&m,DEMO_LOAD_OPEN));CHECK(demo_start(&m,DEMO_OP_LOAD,6000));
 CHECK(demo_tick(&m,7200));CHECK(m.result_load==DEMO_LOAD_OPEN && m.load_valid && !m.load_cap_pf && !m.resistance_tenth_ohm);
 CHECK(demo_set_scenario(&m,DEMO_FAIL));CHECK(demo_start(&m,DEMO_OP_LOAD,8000));
 CHECK(!demo_tick(&m,8899));CHECK(demo_tick(&m,8900));
 CHECK(m.state==DEMO_FAILED && m.error==DEMO_ERROR_DATA && m.length_valid && !m.load_valid && m.result_load==DEMO_LOAD_NONE);
 CHECK(demo_set_scenario(&m,DEMO_TIMEOUT));CHECK(demo_start(&m,DEMO_OP_LOAD,10000));
 CHECK(!demo_tick(&m,13999));CHECK(demo_tick(&m,14000));
 CHECK(m.state==DEMO_TIMED_OUT && m.error==DEMO_ERROR_TIMEOUT && !m.load_valid);
 CHECK(!demo_tick(&m,90000) && m.state==DEMO_TIMED_OUT);
 CHECK(demo_set_scenario(&m,DEMO_FAIL));CHECK(demo_start(&m,DEMO_OP_LENGTH,20000));CHECK(!m.length_valid && !m.length_cm && !m.cable_cap_pf);
 CHECK(demo_tick(&m,20900));CHECK(!m.length_valid);
 CHECK(demo_start(&m,DEMO_OP_LOAD,21000));CHECK(m.error==DEMO_ERROR_NEED_LENGTH);
 CHECK(demo_set_scenario(&m,DEMO_SUCCESS));CHECK(demo_start(&m,DEMO_OP_CAL,22000));
 CHECK(m.calibration==DEMO_CAL_RUNNING && !m.length_valid);
 CHECK(demo_tick(&m,23200));CHECK(m.calibration==DEMO_CAL_READY && !m.length_valid && m.state==DEMO_HOLD);
 CHECK(demo_set_scenario(&m,DEMO_FAIL));CHECK(demo_start(&m,DEMO_OP_CAL,24000));CHECK(demo_tick(&m,24900));CHECK(m.calibration==DEMO_CAL_FAILED);
 CHECK(demo_set_scenario(&m,DEMO_TIMEOUT));CHECK(demo_start(&m,DEMO_OP_CAL,26000));CHECK(demo_tick(&m,30000));CHECK(m.calibration==DEMO_CAL_FAILED);
 CHECK(demo_set_scenario(&m,DEMO_SUCCESS));CHECK(demo_start(&m,DEMO_OP_LENGTH,0xffffff00U));
 CHECK(!demo_tick(&m,(uint32_t)(0xffffff00U+1199U)));CHECK(demo_tick(&m,(uint32_t)(0xffffff00U+1200U)));
 CHECK(m.length_valid && m.state==DEMO_HOLD);
 CHECK(demo_set_scenario(&m,DEMO_TIMEOUT));CHECK(demo_start(&m,DEMO_OP_LENGTH,0xffffff00U));
 CHECK(!demo_tick(&m,(uint32_t)(0xffffff00U+3999U)));CHECK(demo_tick(&m,(uint32_t)(0xffffff00U+4000U)));
 CHECK(m.state==DEMO_TIMED_OUT && !m.length_valid);
 demo_init(&m);CHECK(m.state==DEMO_IDLE && m.calibration==DEMO_CAL_NONE && !m.length_valid);
 CHECK(!demo_set_scenario(&m,(DemoScenario)99));CHECK(!demo_set_load(&m,DEMO_LOAD_NONE));
 CHECK(!demo_abort(&m,DEMO_ERROR_UART));CHECK(demo_start(&m,DEMO_OP_LENGTH,0));
 CHECK(demo_abort(&m,DEMO_ERROR_UART));CHECK(m.state==DEMO_FAILED && m.error==DEMO_ERROR_UART && !m.length_valid);
 puts("PASS: mock model success/failure/timeout, dependencies, stale-data clearing, calibration, retry and clock wrap.");
 printf("MODEL CHECKS: %u\n",checks);return 0;
}
