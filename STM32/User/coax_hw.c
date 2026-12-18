/* STM32H743IIT6 CB V1.5 hardware driver for relays (K1/K2), ADC1/ADC2,
 * and LM393 square-wave frequency counter (TIM2 ETR Mode 2 + TIM3 1 MHz gate).
 */
#include "coax_hw.h"
#include "stm32h7xx_hal.h"
#include <string.h>

static ADC_HandleTypeDef g_adc1;
static ADC_HandleTypeDef g_adc2;
static TIM_HandleTypeDef g_freq_tim2;
static TIM_HandleTypeDef g_gate_tim3;

static CoaxHwStatus g_hw_status;
static uint8_t g_k1_on;
static uint8_t g_k2_on;

static GPIO_PinState relay_pin_level(uint8_t on)
{
    uint8_t high = g_hw_status.relay_active_high ? (on ? 1U : 0U) : (on ? 0U : 1U);
    return high ? GPIO_PIN_SET : GPIO_PIN_RESET;
}

static void relay_apply_outputs(void)
{
    HAL_GPIO_WritePin(COAX_RELAY_K1_PORT, COAX_RELAY_K1_PIN, relay_pin_level(g_k1_on));
    HAL_GPIO_WritePin(COAX_RELAY_K2_PORT, COAX_RELAY_K2_PIN, relay_pin_level(g_k2_on));
}

static void init_relays(void)
{
    GPIO_InitTypeDef gpio = {0};

    __HAL_RCC_GPIOH_CLK_ENABLE();
    HAL_GPIO_WritePin(GPIOH, GPIO_PIN_11, GPIO_PIN_RESET);
    gpio.Pin = GPIO_PIN_11;
    gpio.Mode = GPIO_MODE_OUTPUT_PP;
    gpio.Pull = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(GPIOH, &gpio); /* Static 0 V discharge only; no TIM5 or TDC initialization. */
    __HAL_RCC_GPIOD_CLK_ENABLE();

    g_hw_status.relay_active_high = COAX_RELAY_DEFAULT_ACTIVE_HIGH;
    g_k1_on = 0U; /* K1 OFF (NC) -> TDC length channel */
    g_k2_on = 0U; /* K2 OFF (NC) -> LM393 capacitance channel */

    /* Drive idle safe levels BEFORE switching PD4/PD5 to push-pull outputs */
    relay_apply_outputs();

    gpio.Pin = COAX_RELAY_K1_PIN | COAX_RELAY_K2_PIN;
    gpio.Mode = GPIO_MODE_OUTPUT_PP;
    gpio.Pull = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(GPIOD, &gpio);

    g_hw_status.relay_ready = 1U;
}

static int init_single_adc(ADC_HandleTypeDef *hadc, ADC_TypeDef *instance, uint32_t channel)
{
    ADC_ChannelConfTypeDef ch = {0};

    memset(hadc, 0, sizeof(*hadc));
    hadc->Instance = instance;
    hadc->Init.ClockPrescaler = ADC_CLOCK_ASYNC_DIV2; /* per_ck (HSI 64 MHz) / 2 = 32 MHz */
    hadc->Init.Resolution = ADC_RESOLUTION_16B;
    hadc->Init.ScanConvMode = ADC_SCAN_DISABLE;
    hadc->Init.EOCSelection = ADC_EOC_SINGLE_CONV;
    hadc->Init.LowPowerAutoWait = DISABLE;
    hadc->Init.ContinuousConvMode = DISABLE;
    hadc->Init.NbrOfConversion = 1U;
    hadc->Init.DiscontinuousConvMode = DISABLE;
    hadc->Init.NbrOfDiscConversion = 0U;
    hadc->Init.ExternalTrigConv = ADC_SOFTWARE_START;
    hadc->Init.ExternalTrigConvEdge = ADC_EXTERNALTRIGCONVEDGE_NONE;
    hadc->Init.ConversionDataManagement = ADC_CONVERSIONDATA_DR;
    hadc->Init.Overrun = ADC_OVR_DATA_OVERWRITTEN;
    hadc->Init.LeftBitShift = ADC_LEFTBITSHIFT_NONE;
    hadc->Init.OversamplingMode = DISABLE;

    if (HAL_ADC_Init(hadc) != HAL_OK) {
        return -1;
    }
    if (HAL_ADCEx_Calibration_Start(hadc, ADC_CALIB_OFFSET, ADC_SINGLE_ENDED) != HAL_OK) {
        return -2;
    }

    ch.Channel = channel;
    ch.Rank = ADC_REGULAR_RANK_1;
    ch.SamplingTime = ADC_SAMPLETIME_810CYCLES_5;
    ch.SingleDiff = ADC_SINGLE_ENDED;
    ch.OffsetNumber = ADC_OFFSET_NONE;
    ch.Offset = 0U;
    if (HAL_ADC_ConfigChannel(hadc, &ch) != HAL_OK) {
        return -3;
    }
    return 0;
}

static int init_adcs(void)
{
    GPIO_InitTypeDef gpio = {0};
    uint32_t guard;

    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_ADC12_CLK_ENABLE();

    /* Ensure HSI (64 MHz) is active for CLKP -> ADC1/2 async clock (32 MHz) */
    __HAL_RCC_HSI_ENABLE();
    guard = 100000UL;
    while (!__HAL_RCC_GET_FLAG(RCC_FLAG_HSIRDY) && guard > 0UL) {
        guard--;
    }
    __HAL_RCC_CLKP_CONFIG(RCC_CLKPSOURCE_HSI);
    __HAL_RCC_ADC_CONFIG(RCC_ADCCLKSOURCE_CLKP);

    /* PA5 (P1-18, ADC1_INP19) and PA7 (P1-20, ADC2_INP7) in pure analog mode */
    gpio.Pin = COAX_ADC1_PIN | COAX_ADC2_PIN;
    gpio.Mode = GPIO_MODE_ANALOG;
    gpio.Pull = GPIO_NOPULL;
    HAL_GPIO_Init(GPIOA, &gpio);

    if (init_single_adc(&g_adc1, COAX_ADC1_INSTANCE, COAX_ADC1_CHANNEL) != 0) {
        return -1;
    }
    if (init_single_adc(&g_adc2, COAX_ADC2_INSTANCE, COAX_ADC2_CHANNEL) != 0) {
        return -2;
    }
    g_hw_status.adc_ready = 1U;
    return 0;
}

static int init_freq_counter(void)
{
    GPIO_InitTypeDef gpio = {0};
    TIM_ClockConfigTypeDef clk = {0};

    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_TIM2_CLK_ENABLE();
    __HAL_RCC_TIM3_CLK_ENABLE();

    /* PA15 (Header P2-43): AF1 = TIM2_ETR (LM393 3.3 V square wave input) */
    gpio.Pin = COAX_FREQ_PIN;
    gpio.Mode = GPIO_MODE_AF_PP;
    gpio.Pull = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_HIGH;
    gpio.Alternate = COAX_FREQ_AF;
    HAL_GPIO_Init(COAX_FREQ_PORT, &gpio);

    /* TIM2: 32-bit up-counter clocked directly by external edges on PA15 (ETR Mode 2) */
    memset(&g_freq_tim2, 0, sizeof(g_freq_tim2));
    g_freq_tim2.Instance = COAX_FREQ_TIM_INSTANCE;
    g_freq_tim2.Init.Prescaler = 0U;
    g_freq_tim2.Init.CounterMode = TIM_COUNTERMODE_UP;
    g_freq_tim2.Init.Period = 0xFFFFFFFFUL;
    g_freq_tim2.Init.ClockDivision = TIM_CLOCKDIVISION_DIV1;
    g_freq_tim2.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;
    if (HAL_TIM_Base_Init(&g_freq_tim2) != HAL_OK) {
        return -1;
    }
    if (HAL_TIMEx_RemapConfig(&g_freq_tim2, TIM_TIM2_ETR_GPIO) != HAL_OK) {
        return -2;
    }
    clk.ClockSource = TIM_CLOCKSOURCE_ETRMODE2;
    clk.ClockPolarity = TIM_CLOCKPOLARITY_INVERTED; /* Trigger on sharp active-NPN falling edge of LM393 */
    clk.ClockPrescaler = TIM_CLOCKPRESCALER_DIV1;
    clk.ClockFilter = 8U; /* f_DTS/8 (30 MHz), N=6 -> 200 ns glitch filter, rejects DuPont/relay edge bounce */
    if (HAL_TIM_ConfigClockSource(&g_freq_tim2, &clk) != HAL_OK) {
        return -3;
    }
    if (HAL_TIM_Base_Start(&g_freq_tim2) != HAL_OK) {
        return -4;
    }

    /* TIM3: 16-bit free-running 1.000 MHz (1 us) hardware gate timer (240 MHz / 240) */
    memset(&g_gate_tim3, 0, sizeof(g_gate_tim3));
    g_gate_tim3.Instance = COAX_GATE_TIM_INSTANCE;
    g_gate_tim3.Init.Prescaler = 239U;
    g_gate_tim3.Init.CounterMode = TIM_COUNTERMODE_UP;
    g_gate_tim3.Init.Period = 0xFFFFU;
    g_gate_tim3.Init.ClockDivision = TIM_CLOCKDIVISION_DIV1;
    g_gate_tim3.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;
    if (HAL_TIM_Base_Init(&g_gate_tim3) != HAL_OK) {
        return -5;
    }
    if (HAL_TIM_Base_Start(&g_gate_tim3) != HAL_OK) {
        return -6;
    }

    g_hw_status.freq_ready = 1U;
    return 0;
}

int coax_hw_init(void)
{
    int rc = 0;

    memset(&g_hw_status, 0, sizeof(g_hw_status));
    init_relays();
    if (init_adcs() != 0) {
        rc |= 1;
    }
    if (init_freq_counter() != 0) {
        rc |= 2;
    }
    return (rc == 0) ? 0 : -rc;
}

void coax_hw_get_status(CoaxHwStatus *out)
{
    if (out) {
        *out = g_hw_status;
    }
}

void coax_hw_relay_set_polarity(uint8_t active_high)
{
    g_hw_status.relay_active_high = active_high ? 1U : 0U;
    if (g_hw_status.relay_ready) {
        relay_apply_outputs();
    }
}

uint8_t coax_hw_relay_get_polarity(void)
{
    return g_hw_status.relay_active_high;
}

void coax_hw_relay_set_raw(uint8_t k1_on, uint8_t k2_on, uint32_t settle_ms)
{
    uint8_t next_k1 = k1_on ? 1U : 0U;
    uint8_t next_k2 = k2_on ? 1U : 0U;
    uint8_t changed = (next_k1 != g_k1_on || next_k2 != g_k2_on) ? 1U : 0U;

    g_k1_on = next_k1;
    g_k2_on = next_k2;
    if (g_hw_status.relay_ready) {
        relay_apply_outputs();
    }
    if (changed && settle_ms > 0UL) {
        HAL_Delay(settle_ms);
    }
}

void coax_hw_relay_get_raw(uint8_t *k1_on, uint8_t *k2_on)
{
    if (k1_on) {
        *k1_on = g_k1_on;
    }
    if (k2_on) {
        *k2_on = g_k2_on;
    }
}

void coax_hw_relay_set_path(CoaxRelayPath path, uint32_t settle_ms)
{
    if (path == COAX_PATH_CAP) {
        coax_hw_relay_set_raw(1U, 0U, settle_ms);
    } else if (path == COAX_PATH_RES) {
        coax_hw_relay_set_raw(1U, 1U, settle_ms);
    } else {
        coax_hw_relay_set_raw(0U, 0U, settle_ms);
    }
}

CoaxRelayPath coax_hw_relay_get_path(void)
{
    if (!g_k1_on) {
        return COAX_PATH_TDC;
    }
    return g_k2_on ? COAX_PATH_RES : COAX_PATH_CAP;
}

int coax_hw_adc_read(uint8_t samples, CoaxAdcSample *out)
{
    uint32_t sum1 = 0UL;
    uint32_t sum2 = 0UL;
    uint8_t i;

    if (!out || !g_hw_status.adc_ready) {
        return -1;
    }
    memset(out, 0, sizeof(*out));
    if (samples < 1U) {
        samples = COAX_ADC_DEFAULT_SAMPLES;
    } else if (samples > 64U) {
        samples = 64U;
    }

    for (i = 0U; i < samples; ++i) {
        if (HAL_ADC_Start(&g_adc1) != HAL_OK || HAL_ADC_Start(&g_adc2) != HAL_OK) {
            (void)HAL_ADC_Stop(&g_adc1);
            (void)HAL_ADC_Stop(&g_adc2);
            return -2;
        }
        if (HAL_ADC_PollForConversion(&g_adc1, 10U) != HAL_OK ||
            HAL_ADC_PollForConversion(&g_adc2, 10U) != HAL_OK) {
            (void)HAL_ADC_Stop(&g_adc1);
            (void)HAL_ADC_Stop(&g_adc2);
            return -3;
        }
        sum1 += HAL_ADC_GetValue(&g_adc1);
        sum2 += HAL_ADC_GetValue(&g_adc2);
    }

    out->samples = samples;
    out->adc1_raw = (sum1 + (uint32_t)(samples / 2U)) / (uint32_t)samples;
    out->adc2_raw = (sum2 + (uint32_t)(samples / 2U)) / (uint32_t)samples;
    out->u1_mv = (uint32_t)(((uint64_t)out->adc1_raw * COAX_ADC_VREF_MV + 32767ULL) / 65535ULL);
    out->u2_mv = (uint32_t)(((uint64_t)out->adc2_raw * COAX_ADC_VREF_MV + 32767ULL) / 65535ULL);
    return 0;
}

int coax_hw_freq_measure(uint16_t gate_ms, CoaxFreqSample *out)
{
    uint16_t gate_us;
    uint32_t c0;
    uint32_t c_prev;
    uint32_t n_start;
    uint32_t n_end;
    uint16_t t_wait;
    uint16_t t_start;
    uint16_t t_end;
    uint32_t dn;
    uint32_t dt_us;
    uint32_t pm;

    if (!out || !g_hw_status.freq_ready) {
        return -1;
    }
    memset(out, 0, sizeof(*out));

    if (gate_ms < 10U) {
        gate_ms = COAX_FREQ_DEFAULT_GATE_MS;
    } else if (gate_ms > 60U) {
        /* 60 ms + 3 ms edge sync <= 63000 us < 65535 us (overflow-proof 16-bit TIM3) */
        gate_ms = 60U;
    }
    gate_us = (uint16_t)(gate_ms * 1000U);

    /* Wait up to 6 ms for first rising edge on PA15 (TIM2_ETR) */
    c0 = COAX_FREQ_TIM_INSTANCE->CNT;
    t_wait = (uint16_t)COAX_GATE_TIM_INSTANCE->CNT;
    while (COAX_FREQ_TIM_INSTANCE->CNT == c0) {
        if ((uint16_t)((uint16_t)COAX_GATE_TIM_INSTANCE->CNT - t_wait) >= 6000U) {
            return -2; /* No oscillating signal on PA15 */
        }
    }

    pm = __get_PRIMASK();
    __disable_irq();
    n_start = COAX_FREQ_TIM_INSTANCE->CNT;
    t_start = (uint16_t)COAX_GATE_TIM_INSTANCE->CNT;
    __set_PRIMASK(pm);

    /* Wait for hardware gate interval */
    while ((uint16_t)((uint16_t)COAX_GATE_TIM_INSTANCE->CNT - t_start) < gate_us) {
        /* Busy-wait on 1 MHz TIM3 (<= 60 ms) */
    }

    /* Synchronize gate end to next rising edge for exact integer cycles */
    c_prev = COAX_FREQ_TIM_INSTANCE->CNT;
    t_wait = (uint16_t)COAX_GATE_TIM_INSTANCE->CNT;
    while (COAX_FREQ_TIM_INSTANCE->CNT == c_prev) {
        if ((uint16_t)((uint16_t)COAX_GATE_TIM_INSTANCE->CNT - t_wait) >= 3000U) {
            return -3; /* Signal stopped mid-gate */
        }
    }

    pm = __get_PRIMASK();
    __disable_irq();
    n_end = COAX_FREQ_TIM_INSTANCE->CNT;
    t_end = (uint16_t)COAX_GATE_TIM_INSTANCE->CNT;
    __set_PRIMASK(pm);

    dn = (uint32_t)(n_end - n_start);
    dt_us = (uint32_t)(uint16_t)(t_end - t_start);
    if (dn < 5UL || dt_us < 1000UL) {
        return -4;
    }

    out->pulses = dn;
    out->gate_us = dt_us;
    out->freq_deci_hz = (uint32_t)(((uint64_t)dn * 10000000ULL + (uint64_t)(dt_us / 2UL)) /
                                   (uint64_t)dt_us);
    out->freq_hz = (out->freq_deci_hz + 5UL) / 10UL;
    out->valid = 1U;
    return 0;
}
