/* TDC-GP22 pure-C driver (HAL-independent, DB_GP22_en V0.9).
 * Supports Measurement Mode 1 (digital START/STOP, DOUBLE_RES=1 45 ps or
 * dual-stop STOP2-STOP1 0 ns dead zone), 0x81/0xB5 SPI self-test,
 * Q16.16 signed fixed-point to picosecond conversion, and wrap-safe timeout.
 */
#ifndef TDC_GP22_H
#define TDC_GP22_H

#include <stdint.h>

/* SPI Opcodes (DB_GP22_en V0.9 Table 3-4) */
#define TDC_GP22_OP_WRITE_REG0      0x80U
#define TDC_GP22_OP_READ_RES0       0xB0U
#define TDC_GP22_OP_READ_STAT       0xB4U
#define TDC_GP22_OP_READ_REG1_HI    0xB5U
#define TDC_GP22_OP_INIT            0x70U
#define TDC_GP22_OP_POWER_ON_RESET  0x50U
#define TDC_GP22_OP_START_CAL_TDC   0x04U

/* Status register (0xB4) bit masks (DB_GP22_en V0.9 Table 3-3) */
#define TDC_GP22_STAT_ALU_PTR_MASK  0x0007U
#define TDC_GP22_STAT_HITS_CH1_SH   3U
#define TDC_GP22_STAT_HITS_CH2_SH   6U
#define TDC_GP22_STAT_HITS_MASK     0x0007U
#define TDC_GP22_STAT_TIMEOUT_TDC   (1U << 9)
#define TDC_GP22_STAT_TIMEOUT_PRE   (1U << 10)

/* ALU overflow / timeout sentinel in RES_X (DB_GP22_en V0.9 p.3-9, 3-15) */
#define TDC_GP22_ALU_OVERFLOW_RAW   0xFFFFFFFFUL

/* Driver return codes */
typedef enum {
    TDC_GP22_OK = 0,
    TDC_GP22_ERR_PARAM = -1,
    TDC_GP22_ERR_SPI = -2,
    TDC_GP22_ERR_SELF_TEST = -3,
    TDC_GP22_ERR_TIMEOUT = -4,
    TDC_GP22_ERR_TDC_TIMEOUT = -5,
    TDC_GP22_ERR_OVERFLOW = -6,
    TDC_GP22_ERR_NO_HIT = -7
} TdcGp22Status;

/* Mode 1 digital configuration */
typedef struct {
    uint32_t ref_clk_hz;    /* High-speed reference clock: 2..8 MHz (typ. 4000000) */
    uint8_t div_clkhs;      /* 0=/1 (500ns), 1=/2 (1000ns), 2=/4 (2000ns @ 4MHz) */
    uint8_t double_res;     /* 1=45ps (STOP1 only), 0=90ps (STOP1 & STOP2) */
    uint8_t dual_stop_diff; /* 0=STOP1-START, 1=STOP2-STOP1 (0ns min, needs double_res=0) */
    uint8_t neg_start;      /* 0=rising edge, 1=falling edge */
    uint8_t neg_stop1;      /* 0=rising edge, 1=falling edge */
    uint8_t neg_stop2;      /* 0=rising edge, 1=falling edge */
} TdcGp22Config;

/* Hardware bus abstraction (all functions except set_rstn/set_en_start required).
 * spi_frame must assert SSN LOW, perform full-duplex SPI Mode 1 (CPOL=0, CPHA=1)
 * MSB-first transfer of len bytes, deassert SSN HIGH, and keep SSN HIGH >= 50 ns.
 * Return 0 on success, non-zero on error.
 */
typedef struct {
    void *ctx;
    int (*spi_frame)(void *ctx, const uint8_t *tx, uint8_t *rx, uint16_t len);
    void (*set_rstn)(void *ctx, uint8_t high);
    void (*set_en_start)(void *ctx, uint8_t high);
    uint8_t (*read_intn)(void *ctx);       /* 0 = interrupt active LOW, 1 = idle HIGH */
    uint32_t (*get_tick_ms)(void *ctx);    /* Monotonic millisecond tick */
    void (*delay_us)(void *ctx, uint32_t us);
} TdcGp22Bus;

typedef struct {
    TdcGp22Bus bus;
    TdcGp22Config cfg;
    uint32_t regs[7];
    uint8_t initialized;
} TdcGp22;

typedef struct {
    int64_t tof_ps;         /* Calibrated time interval in picoseconds */
    uint32_t raw_res0;      /* Raw 32-bit RES_0 (Q16.16 signed two's complement) */
    uint16_t status;        /* Raw 16-bit STAT register */
    uint8_t hits_ch1;       /* Registered hits on STOP1 (0..4) */
    uint8_t hits_ch2;       /* Registered hits on STOP2 (0..4) */
} TdcGp22Result;

void tdc_gp22_config_default(TdcGp22Config *cfg);
int tdc_gp22_build_regs(const TdcGp22Config *cfg, uint32_t regs[7]);
int tdc_gp22_q16_to_ps(uint32_t raw_res0, uint32_t ref_clk_hz,
                       uint8_t div_clkhs, int64_t *tof_ps);

int tdc_gp22_init(TdcGp22 *dev, const TdcGp22Bus *bus, const TdcGp22Config *cfg);
int tdc_gp22_self_test(TdcGp22 *dev);
int tdc_gp22_write_reg(TdcGp22 *dev, uint8_t reg_idx, uint32_t value);
int tdc_gp22_read_reg1_hi(TdcGp22 *dev, uint8_t *out_hi);
int tdc_gp22_read_stat(TdcGp22 *dev, uint16_t *out_stat);
int tdc_gp22_read_res0(TdcGp22 *dev, uint32_t *out_res0);
int tdc_gp22_arm(TdcGp22 *dev);
int tdc_gp22_wait_and_read(TdcGp22 *dev, uint32_t timeout_ms, TdcGp22Result *out);

#endif
