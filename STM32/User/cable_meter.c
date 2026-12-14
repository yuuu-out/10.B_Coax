/* Production length acquisition. No fallback data or local pulse source. */
#include "cable_meter.h"
#include "tdc_gp22_port.h"
#include "fpga_spi_port.h"
#include <stdio.h>
#include <string.h>

#define CAPACITY 64U
#define MIN_SAMPLES 8U
#define WINDOW_MS 1200U
#define SPEED_M_S 192750648UL /* 1.9275e8 m/s from 10.00m @ 103.761ns, uncalibrated t0=0 */
#define OFFSET_PS 0U
CableReading meter;
static TdcGp22 tdc;
static FpgaSpiLink fpga;
static uint32_t samples[CAPACITY], start_ms, last_check;
static unsigned rejected;
static uint8_t running, stop_pending;

static void disable_start(void)
{
    if (tdc.bus.set_en_start) tdc.bus.set_en_start(tdc.bus.ctx, 0U);
}

static int confirmed(unsigned enable)
{
    uint32_t ctrl, status;
    return fpga_spi_check_link(&fpga, NULL) == 0 &&
        fpga_spi_read_reg(&fpga, FPGA_SPI_REG_CTRL, &ctrl) == 0 &&
        fpga_spi_read_reg(&fpga, FPGA_SPI_REG_STATUS, &status) == 0 &&
        ctrl == enable && (status & 7U) == (1U | (enable << 1));
}

static int switch_output(unsigned enable)
{
    return fpga_spi_set_pulse(&fpga, (uint8_t)enable, 0, 0) == 0 && confirmed(enable);
}

static void finish(MeterState result)
{
    unsigned i, cut = meter.count / 4U;
    uint32_t sum = 0U;
    if (running) stop_pending = !switch_output(0);
    running = 0;
    disable_start();
    if (stop_pending) result = M_STOP_UNKNOWN;
    if (result == M_DONE) {
        for (i = cut; i < meter.count - cut; ++i) sum += samples[i];
        meter.time_ps = sum / (meter.count - 2U * cut);
        /* Round trip: millimetres = ps * (m/s) / (2 * 10^9). */
        meter.length_mm = (uint32_t)(((uint64_t)(meter.time_ps - OFFSET_PS) *
                            SPEED_M_S + 1000000000ULL) / 2000000000ULL);
    }
    meter.state = result;
    printf("[MEAS] state=%d valid=%u rejected=%u ps=%lu mm=%lu stop_pending=%u\r\n",
           (int)result, meter.count, rejected, (unsigned long)meter.time_ps,
           (unsigned long)meter.length_mm, (unsigned)stop_pending);
}

void meter_init(void)
{
    int rc;
    memset(&meter, 0, sizeof(meter));
    running = stop_pending = 0U;
    rc = fpga_spi_port_init(&fpga);
    if (!rc && !fpga_spi_check_link(&fpga, NULL)) {
        stop_pending = !switch_output(0);
        rc = fpga_spi_self_test(&fpga, NULL, NULL);
    } else rc = -1;
    printf("FPGA SPI4 self-test %s\r\n", !rc && !stop_pending ? "PASS" : "FAIL");
    rc = tdc_gp22_port_init(&tdc, NULL);
    disable_start();
    printf("TDC-GP22 SPI2 init rc=%d\r\n", rc);
    if (stop_pending) meter.state = M_STOP_UNKNOWN;
}

void meter_key(int key)
{
    if (meter.state == M_BUSY || stop_pending) return;
    if (key == 0) {
        memset(&meter, 0, sizeof(meter));
        rejected = 0;
        meter.state = M_BUSY;
    } else if (key == 1) {
        meter.state = meter.time_ps ? M_LOAD_PENDING : M_NEED_LENGTH;
    } else if (key == 2) meter.state = M_CAL_PENDING;
}

void meter_abort(void)
{
    if (meter.state == M_BUSY) finish(M_UART);
    else if (!stop_pending) meter.state = M_UART;
}

static void begin(void)
{
    int rc;
    if ((!fpga.initialized && fpga_spi_port_init(&fpga)) ||
        fpga_spi_check_link(&fpga, NULL)) {
        finish(M_FPGA);
        return;
    }
    if (!switch_output(0)) {
        stop_pending = 1U;
        finish(M_STOP_UNKNOWN);
        return;
    }
    if (fpga_spi_self_test(&fpga, NULL, NULL)) {
        finish(M_FPGA);
        return;
    }
    rc = tdc_gp22_port_init(&tdc, NULL);
    if (rc || !tdc.initialized || tdc_gp22_arm(&tdc)) {
        printf("[TDC] init/arm failed rc=%d\r\n", rc);
        finish(M_TDC);
        return;
    }
    running = 1U; /* Even a failed enable readback requires a stop attempt. */
    if (!switch_output(1)) {
        finish(M_FPGA);
        return;
    }
    last_check = start_ms = tdc.bus.get_tick_ms(tdc.bus.ctx);
}

void meter_poll(uint32_t now)
{
    TdcGp22Result hit;
    unsigned i;
    int rc;
    if (meter.state != M_BUSY) {
        if ((uint32_t)(now - last_check) >= 1000U) {
            uint32_t who = 0, ctrl = 0;
            last_check = now;
            rc = fpga_spi_check_link(&fpga, &who);
            if (!rc && !fpga_spi_read_reg(&fpga, FPGA_SPI_REG_CTRL, &ctrl) &&
                (stop_pending || (ctrl & 1U))) {
                stop_pending = !switch_output(0);
                meter.state = stop_pending ? M_STOP_UNKNOWN : M_IDLE;
                meter.time_ps = meter.length_mm = meter.count = 0;
            }
            printf("FPGA SPI4 [%s] WHO=0x%08lX\r\n", rc ? "WAIT" : "ONLINE", (unsigned long)who);
        }
        return;
    }
    if (!running) { begin(); return; }
    if ((uint32_t)(now - start_ms) >= WINDOW_MS) {
        if (!confirmed(1)) finish(M_FPGA);
        else if (meter.count >= MIN_SAMPLES) finish(M_DONE);
        else finish((meter.count || rejected) ? M_NO_HIT : M_TIMEOUT);
        return;
    }
    if ((uint32_t)(now - last_check) >= 100U) {
        last_check = now;
        if (!confirmed(1)) { finish(M_FPGA); return; }
    }
    if (tdc.bus.read_intn(tdc.bus.ctx)) return;
    rc = tdc_gp22_wait_and_read(&tdc, 0, &hit);
    if (rc == TDC_GP22_ERR_SPI || rc == TDC_GP22_ERR_PARAM) { finish(M_TDC); return; }
    if (!rc && hit.hits_ch1 && hit.tof_ps > OFFSET_PS && hit.tof_ps <= 1000000 &&
        !(hit.status & (TDC_GP22_STAT_TIMEOUT_TDC | TDC_GP22_STAT_TIMEOUT_PRE))) {
        i = meter.count++;
        while (i && samples[i - 1U] > (uint32_t)hit.tof_ps) {
            samples[i] = samples[i - 1U];
            --i;
        }
        samples[i] = (uint32_t)hit.tof_ps;
        if (meter.count == CAPACITY) { finish(confirmed(1) ? M_DONE : M_FPGA); return; }
    } else if (++rejected <= 3U) {
        printf("[TDC] rc=%d stat=%04X raw=%08lX\r\n", rc, (unsigned)hit.status,
               (unsigned long)hit.raw_res0);
    }
    if (tdc_gp22_arm(&tdc)) finish(M_TDC);
}
