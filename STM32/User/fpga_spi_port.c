/* STM32H743IIT6 CB V1.5 HAL SPI4 port implementation for AC4115L FPGA link.
 * SPI4 kernel clock defaults to rcc_pclk2 = 120 MHz (sys.c);
 * prescaler /64 -> 1.875 MHz SCK, Mode 0 (CPOL=0, CPHA=0), MSB first,
 * software CS_N with conservative >= 2 us setup/hold/inter-frame guard.
 */
#include "fpga_spi_port.h"
#include "stm32h7xx_hal.h"

static SPI_HandleTypeDef g_fpga_spi;

static void fpga_delay_us(uint32_t us)
{
    volatile uint32_t cycles;

    /* Conservative busy-wait calibrated for 480 MHz Cortex-M7 (~6 cycles/iter). */
    if (us > 0U) {
        cycles = us * 80UL;
        while (cycles > 0U) {
            cycles--;
        }
    }
}

static uint8_t fpga_port_read_rdy(void *ctx)
{
    (void)ctx;
    return (HAL_GPIO_ReadPin(FPGA_SPI_GPIO_PORT, FPGA_SPI_RDY_PIN) == GPIO_PIN_SET) ? 1U : 0U;
}

static int fpga_port_spi_frame(void *ctx, const uint8_t *tx, uint8_t *rx, uint16_t len)
{
    HAL_StatusTypeDef st;

    (void)ctx;
    HAL_GPIO_WritePin(FPGA_SPI_GPIO_PORT, FPGA_SPI_CSN_PIN, GPIO_PIN_RESET);
    fpga_delay_us(2U); /* Give FPGA 2-FF CS_N synchronizer plenty of setup time */
    st = HAL_SPI_TransmitReceive(&g_fpga_spi, (uint8_t *)tx, rx, len, 20U);
    fpga_delay_us(2U); /* Hold before releasing CS_N */
    HAL_GPIO_WritePin(FPGA_SPI_GPIO_PORT, FPGA_SPI_CSN_PIN, GPIO_PIN_SET);
    fpga_delay_us(2U); /* Inter-frame CS_N high guard */
    return (st == HAL_OK) ? 0 : -1;
}

static int fpga_port_hw_init(void)
{
    GPIO_InitTypeDef gpio = {0};

    __HAL_RCC_GPIOE_CLK_ENABLE();
    __HAL_RCC_SPI4_CLK_ENABLE();

    /* Idle CS_N HIGH before enabling output */
    HAL_GPIO_WritePin(FPGA_SPI_GPIO_PORT, FPGA_SPI_CSN_PIN, GPIO_PIN_SET);

    /* PE4: software CS_N */
    gpio.Pin = FPGA_SPI_CSN_PIN;
    gpio.Mode = GPIO_MODE_OUTPUT_PP;
    gpio.Pull = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_HIGH;
    HAL_GPIO_Init(FPGA_SPI_GPIO_PORT, &gpio);

    /* PE2 (SCK), PE5 (MISO), PE6 (MOSI): SPI4 AF5 */
    gpio.Pin = FPGA_SPI_SCK_PIN | FPGA_SPI_MISO_PIN | FPGA_SPI_MOSI_PIN;
    gpio.Mode = GPIO_MODE_AF_PP;
    gpio.Pull = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_HIGH;
    gpio.Alternate = GPIO_AF5_SPI4;
    HAL_GPIO_Init(FPGA_SPI_GPIO_PORT, &gpio);

    /* PE3: optional FPGA_RDY input (pull-down so floating reads 0) */
    gpio.Pin = FPGA_SPI_RDY_PIN;
    gpio.Mode = GPIO_MODE_INPUT;
    gpio.Pull = GPIO_PULLDOWN;
    gpio.Speed = GPIO_SPEED_FREQ_HIGH;
    HAL_GPIO_Init(FPGA_SPI_GPIO_PORT, &gpio);

    g_fpga_spi.Instance = FPGA_SPI_INSTANCE;
    g_fpga_spi.Init.Mode = SPI_MODE_MASTER;
    g_fpga_spi.Init.Direction = SPI_DIRECTION_2LINES;
    g_fpga_spi.Init.DataSize = SPI_DATASIZE_8BIT;
    g_fpga_spi.Init.CLKPolarity = SPI_POLARITY_LOW;     /* CPOL = 0 */
    g_fpga_spi.Init.CLKPhase = SPI_PHASE_1EDGE;         /* CPHA = 0 (Mode 0) */
    g_fpga_spi.Init.NSS = SPI_NSS_SOFT;
    g_fpga_spi.Init.BaudRatePrescaler = SPI_BAUDRATEPRESCALER_64; /* 120 MHz / 64 = 1.875 MHz */
    g_fpga_spi.Init.FirstBit = SPI_FIRSTBIT_MSB;
    g_fpga_spi.Init.TIMode = SPI_TIMODE_DISABLE;
    g_fpga_spi.Init.CRCCalculation = SPI_CRCCALCULATION_DISABLE;
    g_fpga_spi.Init.CRCPolynomial = 7U;
    g_fpga_spi.Init.NSSPMode = SPI_NSS_PULSE_DISABLE;
    g_fpga_spi.Init.NSSPolarity = SPI_NSS_POLARITY_LOW;
    g_fpga_spi.Init.FifoThreshold = SPI_FIFO_THRESHOLD_01DATA;
    g_fpga_spi.Init.MasterKeepIOState = SPI_MASTER_KEEP_IO_STATE_ENABLE;

    return (HAL_SPI_Init(&g_fpga_spi) == HAL_OK) ? 0 : -1;
}

int fpga_spi_port_init(FpgaSpiLink *dev)
{
    FpgaSpiBus bus;

    if (!dev) {
        return FPGA_SPI_ERR_PARAM;
    }
    if (fpga_port_hw_init() != 0) {
        return FPGA_SPI_ERR_BUS;
    }

    bus.ctx = NULL;
    bus.spi_frame = fpga_port_spi_frame;
    bus.read_rdy = fpga_port_read_rdy;
    return fpga_spi_init(dev, &bus);
}
