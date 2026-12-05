/* Based on Waiken-Smart H743 CB V1.5 HAL LED example.
 * USART2 PA2=TX, PA3=RX; TJC screen 115200 8N1, TTL mode.
 * SPI2 P1-34..P1-40: TDC-GP22 (Mode 1, 1.875 MHz, 3.3V).
 * SPI4 P2-12..P2-16: AC4115L FPGA link (Master Mode 0, 1.875 MHz, 3.3V).
 */
#include "./SYSTEM/sys/sys.h"
#include "./SYSTEM/usart/usart.h"
#include "./BSP/LED/led.h"
#include "hmi_app.h"
#include "tdc_gp22_port.h"
#include "fpga_spi_port.h"

static TdcGp22 g_tdc;
static FpgaSpiLink g_fpga;

static void tdc_set_enable(uint8_t high)
{
    if (g_tdc.bus.set_en_start != NULL) {
        g_tdc.bus.set_en_start(g_tdc.bus.ctx, high);
    }
}

int main(void)
{
    int tdc_rc;
    int fpga_rc;
    uint8_t reg1_hi = 0;
    uint16_t tdc_stat = 0;
    uint32_t fpga_who = 0UL;
    uint32_t fpga_echo = 0UL;
    uint32_t fpga_stat = 0UL;
    uint8_t pulse_on = 0U;
    uint32_t last_hb_tick = 0UL;
    uint32_t tdc_hits = 0UL;
    uint32_t tdc_errs = 0UL;

    sys_cache_enable();
    HAL_Init();
    if (sys_stm32_clock_init(192, 5, 2, 4) != 0) {
        while (1) { }
    }
    led_init();
    LED0(1);
    LED1(1);
    usart_init(115200); /* Board COM: optional debug, independent of screen. */
    hmi_app_init();
    printf("\r\nCoaxCable SIMULATION ready. NO REAL MEASUREMENTS. USART2 PA2/PA3 115200 8N1\r\n");

    /* 1. Non-blocking boot diagnostic for TDC-GP22 on SPI2 (P1-34..P1-40, 3.3V). */
    tdc_rc = tdc_gp22_port_init(&g_tdc, NULL);
    (void)tdc_gp22_read_reg1_hi(&g_tdc, &reg1_hi);
    if (tdc_rc == TDC_GP22_OK) {
        (void)tdc_gp22_read_stat(&g_tdc, &tdc_stat);
        tdc_set_enable(0U); /* Keep EN_START quiet until Length/Cal starts */
        printf("TDC-GP22 SPI2 self-test PASS (0x81/0xB5 OK, reg1_hi=0x%02X, stat=0x%04X, Mode1 DOUBLE_RES=1)\r\n",
               (unsigned)reg1_hi, (unsigned)tdc_stat);
    } else {
        printf("TDC-GP22 SPI2 init FAIL rc=%d reg1_hi=0x%02X (check 3.3V/GND/SI/SO/SCK/SSN/RTN)\r\n",
               tdc_rc, (unsigned)reg1_hi);
    }

    /* 2. Non-blocking boot diagnostic for FPGA link on SPI4 (P2-12..P2-16, Mode 0, 1.875 MHz). */
    fpga_rc = fpga_spi_port_init(&g_fpga);
    if (fpga_rc == FPGA_SPI_OK) {
        (void)fpga_spi_set_pulse(&g_fpga, 0U, 0U, 0U); /* Safe quiet state on boot */
        fpga_rc = fpga_spi_self_test(&g_fpga, &fpga_who, &fpga_echo);
        if (fpga_rc == FPGA_SPI_OK) {
            printf("FPGA SPI4 self-test PASS (WHO=0x%08lX, TEST_ECHO=0x%08lX, rdy=%u)\r\n",
                   (unsigned long)fpga_who, (unsigned long)fpga_echo,
                   (unsigned)fpga_spi_read_rdy(&g_fpga));
        } else {
            printf("FPGA SPI4 boot WAIT rc=%d WHO=0x%08lX ECHO=0x%08lX rdy=%u (expect 0x%08lX)\r\n",
                   fpga_rc, (unsigned long)fpga_who, (unsigned long)fpga_echo,
                   (unsigned)fpga_spi_read_rdy(&g_fpga), (unsigned long)FPGA_SPI_WHO_AM_I_VAL);
        }
    } else {
        printf("FPGA SPI4 HAL init FAIL rc=%d\r\n", fpga_rc);
    }

    last_hb_tick = HAL_GetTick();

    while (1) {
        uint32_t now;
        uint8_t want_pulse;

        hmi_app_task();
        now = HAL_GetTick();
        want_pulse = hmi_app_is_pulse_active();

        /* Rising edge: Screen pressed Length or Calibration -> Arm TDC first, then start FPGA pulses */
        if (!pulse_on && want_pulse) {
            int arm_rc = TDC_GP22_ERR_PARAM;

            tdc_hits = 0UL;
            tdc_errs = 0UL;
            if (g_tdc.initialized) {
                tdc_set_enable(1U);
                arm_rc = tdc_gp22_arm(&g_tdc);
                HAL_Delay(1U);
                printf("[SYNC] Length/Cal START: TDC-GP22 EN_START=1 + Init(0x70) rc=%d\r\n", arm_rc);
            } else {
                printf("[SYNC] Length/Cal START: TDC-GP22 not online, skipping arm\r\n");
            }

            fpga_rc = fpga_spi_set_pulse(&g_fpga, 1U, 0U, 0U);
            printf("[SYNC] FPGA SPI4 PULSE_EN=1 (CMD=0x83 DATA=0x00000001) rc=%d\r\n", fpga_rc);
            pulse_on = 1U;
        }
        /* Active pulse window: non-blocking poll of TDC-GP22 INTN */
        else if (pulse_on && want_pulse) {
            if (g_tdc.initialized && g_tdc.bus.read_intn != NULL &&
                g_tdc.bus.read_intn(g_tdc.bus.ctx) == 0U) {
                TdcGp22Result tdc_res;
                int rd_rc = tdc_gp22_wait_and_read(&g_tdc, 2U, &tdc_res);
                if (rd_rc == TDC_GP22_OK) {
                    tdc_hits++;
                    if (tdc_hits <= 8UL) {
                        printf("[TDC] hit#%lu tof_ps=%ld raw=0x%08lX stat=0x%04X ch1=%u\r\n",
                               (unsigned long)tdc_hits, (long)tdc_res.tof_ps,
                               (unsigned long)tdc_res.raw_res0, (unsigned)tdc_res.status,
                               (unsigned)tdc_res.hits_ch1);
                    }
                } else {
                    tdc_errs++;
                    if (tdc_errs <= 3UL) {
                        printf("[TDC] err#%lu rc=%d stat=0x%04X raw=0x%08lX\r\n",
                               (unsigned long)tdc_errs, rd_rc, (unsigned)tdc_res.status,
                               (unsigned long)tdc_res.raw_res0);
                    }
                }
                (void)tdc_gp22_arm(&g_tdc);
            }
        }
        /* Falling edge: Measurement finished/aborted -> Stop FPGA pulses first, then release TDC */
        else if (pulse_on && !want_pulse) {
            fpga_rc = fpga_spi_set_pulse(&g_fpga, 0U, 0U, 0U);
            tdc_set_enable(0U);
            printf("[SYNC] Length/Cal END: FPGA SPI4 PULSE_EN=0 rc=%d (tdc_hits=%lu tdc_errs=%lu)\r\n",
                   fpga_rc, (unsigned long)tdc_hits, (unsigned long)tdc_errs);
            pulse_on = 0U;
            last_hb_tick = HAL_GetTick();
        }
        /* Idle 1 Hz read-only FPGA SPI4 heartbeat (never writes REG_CTRL) */
        else if ((uint32_t)(now - last_hb_tick) >= 1000UL) {
            last_hb_tick = now;
            fpga_rc = fpga_spi_check_link(&g_fpga, &fpga_who);
            (void)fpga_spi_read_reg(&g_fpga, FPGA_SPI_REG_STATUS, &fpga_stat);
            if (fpga_rc == FPGA_SPI_OK) {
                printf("FPGA SPI4 [ONLINE] WHO=0x%08lX STAT=0x%08lX rdy=%u\r\n",
                       (unsigned long)fpga_who, (unsigned long)fpga_stat,
                       (unsigned)fpga_spi_read_rdy(&g_fpga));
            } else {
                printf("FPGA SPI4 [WAIT]   WHO=0x%08lX STAT=0x%08lX rdy=%u (expect 0x%08lX)\r\n",
                       (unsigned long)fpga_who, (unsigned long)fpga_stat,
                       (unsigned)fpga_spi_read_rdy(&g_fpga), (unsigned long)FPGA_SPI_WHO_AM_I_VAL);
            }
        }
    }
}
