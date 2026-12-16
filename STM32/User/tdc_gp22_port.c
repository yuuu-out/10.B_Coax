/* STM32H743IIT6 CB V1.5 HAL SPI2 port implementation for TDC-GP22.
 * SPI2 kernel clock is PLL1_Q = 240 MHz (sys.c); prescaler /128 -> 1.875 MHz SCK,
 * Mode 1 (CPOL=0, CPHA=1), MSB first, software SSN with >= 1 us inter-frame gap.
 */
#include "tdc_gp22_port.h"
#include "stm32h7xx_hal.h"
#include <string.h>

static SPI_HandleTypeDef g_tdc_spi;
static uint8_t g_spi_hw_ready;

static void port_delay_us(void *ctx, uint32_t us)
{
    uint32_t ms;
    uint32_t rem_us;
    volatile uint32_t cycles;

    (void)ctx;
    ms = us / 1000UL;
    rem_us = us % 1000UL;
    if (ms > 0U) {
        HAL_Delay(ms);
    }
    /* Conservative busy-wait calibrated for 480 MHz Cortex-M7 (~6 cycles/iter). */
    if (rem_us > 0U) {
        cycles = rem_us * 80UL;
        while (cycles > 0U) {
            cycles--;
        }
    }
}

static uint32_t port_get_tick_ms(void *ctx)
{
    (void)ctx;
    return HAL_GetTick();
}

static void port_set_rstn(void *ctx, uint8_t high)
{
    (void)ctx;
    HAL_GPIO_WritePin(TDC_GP22_RSTN_PORT, TDC_GP22_RSTN_PIN,
                      high ? GPIO_PIN_SET : GPIO_PIN_RESET);
}

static void port_set_en_start(void *ctx, uint8_t high)
{
    (void)ctx;
    HAL_GPIO_WritePin(TDC_GP22_EN_START_PORT, TDC_GP22_EN_START_PIN,
                      high ? GPIO_PIN_SET : GPIO_PIN_RESET);
}

static uint8_t port_read_intn(void *ctx)
{
    (void)ctx;
    return (HAL_GPIO_ReadPin(TDC_GP22_INTN_PORT, TDC_GP22_INTN_PIN) == GPIO_PIN_RESET) ? 0U : 1U;
}

static int port_spi_frame(void *ctx, const uint8_t *tx, uint8_t *rx, uint16_t len)
{
    HAL_StatusTypeDef st;

    (void)ctx;
    HAL_GPIO_WritePin(TDC_GP22_SSN_PORT, TDC_GP22_SSN_PIN, GPIO_PIN_RESET);
    port_delay_us(NULL, 1U); /* Satisfies tsussn >= 10 ns */
    st = HAL_SPI_TransmitReceive(&g_tdc_spi, (uint8_t *)tx, rx, len, 20U);
    port_delay_us(NULL, 1U); /* Satisfies thssn >= 25 ns */
    HAL_GPIO_WritePin(TDC_GP22_SSN_PORT, TDC_GP22_SSN_PIN, GPIO_PIN_SET);
    port_delay_us(NULL, 1U); /* Satisfies mandatory tpwssn >= 50 ns between frames */
    return (st == HAL_OK) ? 0 : -1;
}

static int port_hw_init(void)
{
    GPIO_InitTypeDef gpio = {0};

    if (g_spi_hw_ready) {
        HAL_GPIO_WritePin(TDC_GP22_SSN_PORT, TDC_GP22_SSN_PIN, GPIO_PIN_SET);
        HAL_GPIO_WritePin(TDC_GP22_RSTN_PORT, TDC_GP22_RSTN_PIN, GPIO_PIN_SET);
        HAL_GPIO_WritePin(TDC_GP22_EN_START_PORT, TDC_GP22_EN_START_PIN, GPIO_PIN_RESET);
        return 0;
    }

    __HAL_RCC_GPIOB_CLK_ENABLE();
    __HAL_RCC_GPIOD_CLK_ENABLE();
    __HAL_RCC_SPI2_CLK_ENABLE();

    /* Idle output levels before switching pins to output */
    HAL_GPIO_WritePin(TDC_GP22_SSN_PORT, TDC_GP22_SSN_PIN, GPIO_PIN_SET);
    HAL_GPIO_WritePin(TDC_GP22_RSTN_PORT, TDC_GP22_RSTN_PIN, GPIO_PIN_SET);
    HAL_GPIO_WritePin(TDC_GP22_EN_START_PORT, TDC_GP22_EN_START_PIN, GPIO_PIN_RESET);

    /* PB12: SSN (software CS, LOW slew rate prevents crosstalk onto adjacent P1 wires) */
    gpio.Pin = TDC_GP22_SSN_PIN;
    gpio.Mode = GPIO_MODE_OUTPUT_PP;
    gpio.Pull = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(TDC_GP22_SSN_PORT, &gpio);

    /* PB13/PB14/PB15: SPI2 SCK / MISO / MOSI (AF5, 1.875 MHz -> LOW slew eliminates
     * high-dV/dt coupling onto adjacent P1-39 RSTN & P1-31 STA dupont wires) */
    gpio.Pin = TDC_GP22_SCK_PIN | TDC_GP22_MISO_PIN | TDC_GP22_MOSI_PIN;
    gpio.Mode = GPIO_MODE_AF_PP;
    gpio.Pull = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_LOW;
    gpio.Alternate = GPIO_AF5_SPI2;
    HAL_GPIO_Init(GPIOB, &gpio);

    /* PD11: INTN (active LOW input with pull-up) */
    gpio.Pin = TDC_GP22_INTN_PIN;
    gpio.Mode = GPIO_MODE_INPUT;
    gpio.Pull = GPIO_PULLUP;
    gpio.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(TDC_GP22_INTN_PORT, &gpio);

    /* PD12 (RSTN) & PD13 (EN_START) */
    gpio.Pin = TDC_GP22_RSTN_PIN | TDC_GP22_EN_START_PIN;
    gpio.Mode = GPIO_MODE_OUTPUT_PP;
    gpio.Pull = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(GPIOD, &gpio);

    g_tdc_spi.Instance = TDC_GP22_SPI_INSTANCE;
    g_tdc_spi.Init.Mode = SPI_MODE_MASTER;
    g_tdc_spi.Init.Direction = SPI_DIRECTION_2LINES;
    g_tdc_spi.Init.DataSize = SPI_DATASIZE_8BIT;
    g_tdc_spi.Init.CLKPolarity = SPI_POLARITY_LOW;     /* CPOL = 0 */
    g_tdc_spi.Init.CLKPhase = SPI_PHASE_2EDGE;         /* CPHA = 1 (Mode 1) */
    g_tdc_spi.Init.NSS = SPI_NSS_SOFT;
    g_tdc_spi.Init.BaudRatePrescaler = SPI_BAUDRATEPRESCALER_128; /* ~1.875 MHz */
    g_tdc_spi.Init.FirstBit = SPI_FIRSTBIT_MSB;
    g_tdc_spi.Init.TIMode = SPI_TIMODE_DISABLE;
    g_tdc_spi.Init.CRCCalculation = SPI_CRCCALCULATION_DISABLE;
    g_tdc_spi.Init.CRCPolynomial = 7U;
    g_tdc_spi.Init.NSSPMode = SPI_NSS_PULSE_DISABLE;
    g_tdc_spi.Init.NSSPolarity = SPI_NSS_POLARITY_LOW;
    g_tdc_spi.Init.FifoThreshold = SPI_FIFO_THRESHOLD_01DATA;
    g_tdc_spi.Init.MasterKeepIOState = SPI_MASTER_KEEP_IO_STATE_ENABLE;

    if (HAL_SPI_Init(&g_tdc_spi) != HAL_OK) {
        return -1;
    }
    /* Prime SPI2 with SSN=HIGH so SPE locks SCK cleanly at Mode 1 idle LOW */
    {
        uint8_t dummy_tx = 0x00U;
        uint8_t dummy_rx = 0x00U;
        HAL_GPIO_WritePin(TDC_GP22_SSN_PORT, TDC_GP22_SSN_PIN, GPIO_PIN_SET);
        (void)HAL_SPI_TransmitReceive(&g_tdc_spi, &dummy_tx, &dummy_rx, 1U, 10U);
        port_delay_us(NULL, 2U);
    }
    g_spi_hw_ready = 1U;
    return 0;
}

static void fill_board_bus_and_cfg(TdcGp22Bus *bus, TdcGp22Config *board_cfg, const TdcGp22Config **cfg_ptr)
{
    if (!*cfg_ptr) {
        tdc_gp22_config_default(board_cfg);
        /* Hardware front-end comparator outputs a falling edge on reflection:
         * keep START rising-edge (0) and default STOP1 to falling-edge (1). */
        board_cfg->neg_stop1 = 1U;
        *cfg_ptr = board_cfg;
    }
    bus->ctx = NULL;
    bus->spi_frame = port_spi_frame;
    bus->set_rstn = port_set_rstn;
    bus->set_en_start = port_set_en_start;
    bus->read_intn = port_read_intn;
    bus->get_tick_ms = port_get_tick_ms;
    bus->delay_us = port_delay_us;
}

int tdc_gp22_port_init(TdcGp22 *dev, const TdcGp22Config *cfg)
{
    TdcGp22Bus bus;
    TdcGp22Config board_cfg;

    if (!dev) {
        return TDC_GP22_ERR_PARAM;
    }
    if (port_hw_init() != 0) {
        return TDC_GP22_ERR_SPI;
    }
    fill_board_bus_and_cfg(&bus, &board_cfg, &cfg);
    return tdc_gp22_init(dev, &bus, cfg);
}

int tdc_gp22_port_configure(TdcGp22 *dev, const TdcGp22Config *cfg)
{
    TdcGp22Bus bus;
    TdcGp22Config board_cfg;
    uint8_t por_tx = TDC_GP22_OP_POWER_ON_RESET;
    uint8_t por_rx = 0U;
    uint8_t i;
    int rc;

    if (!dev) {
        return TDC_GP22_ERR_PARAM;
    }
    if (port_hw_init() != 0) {
        return TDC_GP22_ERR_SPI;
    }
    fill_board_bus_and_cfg(&bus, &board_cfg, &cfg);

    memset(dev, 0, sizeof(*dev));
    dev->bus = bus;
    dev->cfg = *cfg;
    rc = tdc_gp22_build_regs(&dev->cfg, dev->regs);
    if (rc != TDC_GP22_OK) {
        return rc;
    }

    {
        uint8_t attempt;
        uint8_t expected_hi = (uint8_t)((dev->regs[1] >> 24) & 0xFFU);
        uint8_t reg1_hi = 0U;
        uint16_t dummy_stat = 0U;

        for (attempt = 0U; attempt < 3U; ++attempt) {
            port_set_en_start(NULL, 0U);
            port_set_rstn(NULL, 0U);
            port_delay_us(NULL, 20U);
            port_set_rstn(NULL, 1U);
            port_delay_us(NULL, 1000U);

            (void)port_spi_frame(NULL, &por_tx, &por_rx, 1U);
            port_delay_us(NULL, 1000U);

            for (i = 0U; i < 7U; ++i) {
                (void)tdc_gp22_write_reg(dev, i, dev->regs[i]);
            }
            port_delay_us(NULL, 5000U);
            (void)tdc_gp22_read_stat(dev, &dummy_stat);
            (void)tdc_gp22_arm(dev);
            port_set_en_start(NULL, 0U);

            if (tdc_gp22_read_reg1_hi(dev, &reg1_hi) == TDC_GP22_OK && reg1_hi == expected_hi) {
                break;
            }
            port_delay_us(NULL, 2000U);
        }
    }
    dev->initialized = 1U;
    return TDC_GP22_OK;
}
