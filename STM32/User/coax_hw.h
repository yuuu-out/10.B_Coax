/* STM32H743IIT6 CB V1.5 hardware port for relays (K1/K2), DC divider ADC1/ADC2,
 * and LM393 LC square-wave frequency counter (TIM2 ETR + TIM3 1 MHz gate).
 *
 * Verified 100% PCB-dedicated conflict-free pins (STM32H743IIT6 CB V1.5_SCH.pdf):
 *   - VREF+ Jumper (MANDATORY): Jumper P1-3 (3.3V) <-> P1-5 (VREF) on Header P1!
 *   - ADC1 (U1, Rs top / 3.3V side)   : PA5  (P1-18, ADC1_INP19, flanked by P1-17/19 GND)
 *   - ADC2 (U2, Rs bottom / K2 NO)    : PA7  (P1-20, ADC2_INP7,  next to P1-19 GND)
 *   - LM393 Square-Wave Freq Input    : PA15 (P2-43, AF1 TIM2_ETR, 32-bit Ext Clock Mode 2)
 *   - Relay K1 Control (NC=TDC, NO=K2): PD4  (P2-37, GPIO Output PP, idle OFF -> TDC)
 *   - Relay K2 Control (NC=CAP, NO=Rs): PD5  (P2-36, GPIO Output PP, idle OFF -> CAP)
 *
 * Relay Path Truth Table:
 *   COAX_PATH_TDC : K1=OFF (NC -> TDC), K2=OFF (NC -> CAP)   [Power-on default]
 *   COAX_PATH_CAP : K1=ON  (NO -> K2),  K2=OFF (NC -> LM393) [Open / Load Capacitance]
 *   COAX_PATH_RES : K1=ON  (NO -> K2),  K2=ON  (NO -> Rs=20) [DC Divider Resistance]
 */
#ifndef COAX_HW_H
#define COAX_HW_H

#include <stdint.h>

#define COAX_RELAY_K1_PORT              GPIOD
#define COAX_RELAY_K1_PIN               GPIO_PIN_4      /* Header P2-37: K1 (NC=TDC, NO=K2) */
#define COAX_RELAY_K2_PORT              GPIOD
#define COAX_RELAY_K2_PIN               GPIO_PIN_5      /* Header P2-36: K2 (NC=CAP, NO=Rs) */
#define COAX_RELAY_DEFAULT_ACTIVE_HIGH  1U              /* 1 = HIGH energizes relay; flip via RELAY POL LOW */

#define COAX_RELAY_SETTLE_MS            150U            /* 150 ms relay return-to-TDC & 50-ohm 0V discharge */
#define COAX_LOAD_RES_SETTLE_MS         350U            /* 350 ms relay K2 pull-in settle before ADC sampling */
#define COAX_CAP_SETTLE_MS              1500U           /* 1500 ms (>6.4 tau of 47k*4.7uF) full LM393 LC settle */

#define COAX_ADC1_PORT                  GPIOA
#define COAX_ADC1_PIN                   GPIO_PIN_5      /* Header P1-18: ADC1_INP19 -> U1 (Rs top) */
#define COAX_ADC1_INSTANCE              ADC1
#define COAX_ADC1_CHANNEL               ADC_CHANNEL_19

#define COAX_ADC2_PORT                  GPIOA
#define COAX_ADC2_PIN                   GPIO_PIN_7      /* Header P1-20: ADC2_INP7  -> U2 (Rs bottom) */
#define COAX_ADC2_INSTANCE              ADC2
#define COAX_ADC2_CHANNEL               ADC_CHANNEL_7

#define COAX_ADC_VREF_MV                3300UL          /* Nominal VREF+ when P1-3 <-> P1-5 jumpered */
#define COAX_ADC_DEFAULT_SAMPLES        16U

#define COAX_FREQ_PORT                  GPIOA
#define COAX_FREQ_PIN                   GPIO_PIN_15     /* Header P2-43: AF1 TIM2_ETR <- LM393 P35 */
#define COAX_FREQ_AF                    GPIO_AF1_TIM2
#define COAX_FREQ_TIM_INSTANCE          TIM2            /* 32-bit external pulse counter */
#define COAX_GATE_TIM_INSTANCE          TIM3            /* 16-bit 1.000 MHz (1 us) gate timer */
#define COAX_FREQ_DEFAULT_GATE_MS       50U             /* 50 ms gate -> +/-10 Hz (+/-0.04 pF) */

typedef enum {
    COAX_PATH_TDC = 0,
    COAX_PATH_CAP = 1,
    COAX_PATH_RES = 2
} CoaxRelayPath;

typedef struct {
    uint8_t relay_ready;
    uint8_t adc_ready;
    uint8_t freq_ready;
    uint8_t relay_active_high;
} CoaxHwStatus;

typedef struct {
    uint32_t adc1_raw;      /* 16-bit averaged raw code (0..65535), U1 Rs top */
    uint32_t adc2_raw;      /* 16-bit averaged raw code (0..65535), U2 Rs bottom */
    uint32_t u1_mv;         /* Converted U1 in mV assuming VREF+ = 3300 mV */
    uint32_t u2_mv;         /* Converted U2 in mV assuming VREF+ = 3300 mV */
    uint8_t  samples;       /* Number of averaged samples */
} CoaxAdcSample;

typedef struct {
    uint32_t freq_hz;       /* Rounded frequency in Hz */
    uint32_t freq_deci_hz;  /* Frequency in 0.1 Hz units */
    uint32_t pulses;        /* Counted rising edges during gate */
    uint32_t gate_us;       /* Exact elapsed gate duration in us */
    uint8_t  valid;         /* 1 if valid oscillating signal detected */
} CoaxFreqSample;

int coax_hw_init(void);
void coax_hw_get_status(CoaxHwStatus *out);

void coax_hw_relay_set_polarity(uint8_t active_high);
uint8_t coax_hw_relay_get_polarity(void);
void coax_hw_relay_set_raw(uint8_t k1_on, uint8_t k2_on, uint32_t settle_ms);
void coax_hw_relay_get_raw(uint8_t *k1_on, uint8_t *k2_on);
void coax_hw_relay_set_path(CoaxRelayPath path, uint32_t settle_ms);
CoaxRelayPath coax_hw_relay_get_path(void);

int coax_hw_adc_read(uint8_t samples, CoaxAdcSample *out);
int coax_hw_freq_measure(uint16_t gate_ms, CoaxFreqSample *out);

#endif
