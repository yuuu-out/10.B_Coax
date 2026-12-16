/* Host unit tests for fpga_spi_link.c (pure C99, virtual AC4115L SPI slave). */
#include "../User/fpga_spi_link.h"
#include <stdio.h>
#include <string.h>

static unsigned g_checks = 0U;
static unsigned g_failed = 0U;

#define CHECK(cond, msg) do { \
    g_checks++; \
    if (!(cond)) { \
        g_failed++; \
        printf("FAIL: %s (line %d)\n", (msg), __LINE__); \
    } \
} while (0)

typedef struct {
    uint32_t regs[16];
    uint16_t rx_write_cnt;
    uint8_t pll_lock;
    uint8_t rdy_pin;
    int force_bus_err;
    int corrupt_test_read;
    uint32_t forced_who;
    int use_forced_who;
    uint32_t frame_count;
} FakeFpgaSlave;

static void fake_fpga_init(FakeFpgaSlave *f)
{
    memset(f, 0, sizeof(*f));
    f->regs[FPGA_SPI_REG_WHO_AM_I] = FPGA_SPI_WHO_AM_I_VAL;
    f->pll_lock = 1U;
}

static int fake_spi_frame(void *ctx, const uint8_t *tx, uint8_t *rx, uint16_t len)
{
    FakeFpgaSlave *f = (FakeFpgaSlave *)ctx;
    uint8_t cmd;
    uint8_t is_write;
    uint8_t addr;
    uint32_t val;
    uint32_t resp = 0UL;

    if (!f || !tx || !rx || len != FPGA_SPI_FRAME_LEN) {
        return -1;
    }
    f->frame_count++;
    if (f->force_bus_err) {
        return -1;
    }

    cmd = tx[0];
    is_write = (uint8_t)((cmd & FPGA_SPI_CMD_WRITE_BIT) ? 1U : 0U);
    addr = (uint8_t)(cmd & FPGA_SPI_ADDR_MASK);
    val = ((uint32_t)tx[2] << 24) | ((uint32_t)tx[3] << 16) |
          ((uint32_t)tx[4] << 8)  | ((uint32_t)tx[5]);

    rx[0] = 0xFFU;
    rx[1] = 0xAAU;

    if (is_write) {
        if (addr == FPGA_SPI_REG_TEST || addr == FPGA_SPI_REG_CTRL) {
            f->regs[addr] = val;
            f->rx_write_cnt++;
        }
        resp = 0UL;
    } else {
        if (addr == FPGA_SPI_REG_WHO_AM_I) {
            resp = f->use_forced_who ? f->forced_who : FPGA_SPI_WHO_AM_I_VAL;
        } else if (addr == FPGA_SPI_REG_STATUS) {
            uint32_t st = 0UL;
            if (f->pll_lock) {
                st |= FPGA_SPI_STAT_PLL_LOCK;
            }
            if (f->regs[FPGA_SPI_REG_CTRL] & FPGA_SPI_CTRL_PULSE_EN) {
                st |= FPGA_SPI_STAT_PULSE_ACTIVE;
            }
            if (f->rdy_pin) {
                st |= FPGA_SPI_STAT_DATA_READY;
            }
            st |= ((uint32_t)f->rx_write_cnt << 16);
            resp = st;
        } else if (addr == FPGA_SPI_REG_TEST) {
            resp = f->corrupt_test_read ? (f->regs[addr] ^ 0x00000001UL) : f->regs[addr];
        } else if (addr < 16U) {
            resp = f->regs[addr];
        }
    }

    rx[2] = (uint8_t)((resp >> 24) & 0xFFU);
    rx[3] = (uint8_t)((resp >> 16) & 0xFFU);
    rx[4] = (uint8_t)((resp >> 8) & 0xFFU);
    rx[5] = (uint8_t)(resp & 0xFFU);
    return 0;
}

static uint8_t fake_read_rdy(void *ctx)
{
    const FakeFpgaSlave *f = (const FakeFpgaSlave *)ctx;
    return f ? f->rdy_pin : 0U;
}

static void test_frame_and_ctrl_helpers(void)
{
    uint8_t frame[FPGA_SPI_FRAME_LEN];
    uint32_t ctrl;

    ctrl = fpga_spi_pack_ctrl(1U, 0U, 0U, 0U);
    CHECK(ctrl == 0x00000001UL, "pack_ctrl continuous pulse_en=1");

    ctrl = fpga_spi_pack_ctrl(1U, 1U, 5U, 32U);
    CHECK(ctrl == 0x00200503UL, "pack_ctrl burst width=5 count=32");

    ctrl = fpga_spi_pack_ctrl(0U, 0U, 0U, 0U);
    CHECK(ctrl == 0x00000000UL, "pack_ctrl stop");

    CHECK(fpga_spi_build_frame(1U, FPGA_SPI_REG_CTRL, 0x01020304UL, frame) == FPGA_SPI_OK,
          "build_frame write CTRL ok");
    CHECK(frame[0] == 0x83U, "write CTRL cmd byte 0x83");
    CHECK(frame[1] == 0x00U, "dummy byte is 0x00");
    CHECK(frame[2] == 0x01U && frame[3] == 0x02U && frame[4] == 0x03U && frame[5] == 0x04U,
          "write CTRL big-endian payload");

    CHECK(fpga_spi_build_frame(0U, FPGA_SPI_REG_WHO_AM_I, 0UL, frame) == FPGA_SPI_OK,
          "build_frame read WHO_AM_I ok");
    CHECK(frame[0] == 0x00U && frame[1] == 0x00U, "read WHO_AM_I cmd=0x00 dummy=0x00");

    CHECK(fpga_spi_build_frame(1U, 0x80U, 0UL, frame) == FPGA_SPI_ERR_PARAM,
          "reject reg_addr >= 0x80");
    CHECK(fpga_spi_build_frame(0U, 0U, 0UL, NULL) == FPGA_SPI_ERR_PARAM,
          "reject NULL frame");

    {
        uint8_t rx[FPGA_SPI_FRAME_LEN] = { 0xFFU, 0xAAU, 0x46U, 0x50U, 0x47U, 0x41U };
        CHECK(fpga_spi_parse_u32_be(rx) == FPGA_SPI_WHO_AM_I_VAL, "parse_u32_be decodes FPGA");
        CHECK(fpga_spi_parse_u32_be(NULL) == 0UL, "parse_u32_be NULL safe");
    }
}

static void test_link_self_test_and_faults(void)
{
    FakeFpgaSlave fake;
    FpgaSpiBus bus;
    FpgaSpiLink dev;
    uint32_t who = 0UL;
    uint32_t echo = 0UL;

    fake_fpga_init(&fake);
    bus.ctx = &fake;
    bus.spi_frame = fake_spi_frame;
    bus.read_rdy = fake_read_rdy;

    CHECK(fpga_spi_init(NULL, &bus) == FPGA_SPI_ERR_PARAM, "init NULL dev");
    CHECK(fpga_spi_init(&dev, NULL) == FPGA_SPI_ERR_PARAM, "init NULL bus");
    CHECK(fpga_spi_init(&dev, &bus) == FPGA_SPI_OK, "init ok");

    CHECK(fpga_spi_check_link(&dev, &who) == FPGA_SPI_OK, "check_link PASS");
    CHECK(who == FPGA_SPI_WHO_AM_I_VAL, "WHO_AM_I matches 0x46504741");

    CHECK(fpga_spi_self_test(&dev, &who, &echo) == FPGA_SPI_OK, "self_test dual pattern PASS");
    CHECK(who == FPGA_SPI_WHO_AM_I_VAL, "self_test reports WHO_AM_I");
    CHECK(echo == 0x5AA5432AUL, "self_test final echo pattern");
    CHECK(fake.regs[FPGA_SPI_REG_TEST] == 0x5AA5432AUL, "FPGA latched second test pattern");

    /* Stuck MISO low (0x00000000) and high (0xFFFFFFFF) */
    fake.use_forced_who = 1;
    fake.forced_who = 0x00000000UL;
    CHECK(fpga_spi_check_link(&dev, &who) == FPGA_SPI_ERR_WHOAMI, "detect stuck-low MISO");
    CHECK(who == 0x00000000UL, "stuck-low who reported");

    fake.forced_who = 0xFFFFFFFFUL;
    CHECK(fpga_spi_self_test(&dev, &who, &echo) == FPGA_SPI_ERR_WHOAMI, "detect stuck-high MISO");
    CHECK(who == 0xFFFFFFFFUL, "stuck-high who reported");

    /* Corrupted loopback */
    fake.use_forced_who = 0;
    fake.corrupt_test_read = 1;
    CHECK(fpga_spi_self_test(&dev, &who, &echo) == FPGA_SPI_ERR_LOOPBACK,
          "detect corrupted TEST_REG echo");

    /* Bus error */
    fake.corrupt_test_read = 0;
    fake.force_bus_err = 1;
    CHECK(fpga_spi_read_reg(&dev, FPGA_SPI_REG_STATUS, &who) == FPGA_SPI_ERR_BUS,
          "propagate SPI bus error");
    CHECK(fpga_spi_write_reg(&dev, FPGA_SPI_REG_CTRL, 1UL) == FPGA_SPI_ERR_BUS,
          "propagate SPI write bus error");
}

static void test_pulse_control_and_registers(void)
{
    FakeFpgaSlave fake;
    FpgaSpiBus bus;
    FpgaSpiLink dev;
    uint32_t stat = 0UL;
    uint32_t data0 = 0UL;

    fake_fpga_init(&fake);
    fake.regs[FPGA_SPI_REG_DATA0] = 0x00056CE0UL; /* e.g., 355,552 Hz */
    bus.ctx = &fake;
    bus.spi_frame = fake_spi_frame;
    bus.read_rdy = fake_read_rdy;

    CHECK(fpga_spi_init(&dev, &bus) == FPGA_SPI_OK, "init ok for pulse test");

    /* Start continuous pulse */
    CHECK(fpga_spi_set_pulse(&dev, 1U, 0U, 0U) == FPGA_SPI_OK, "set_pulse start continuous");
    CHECK(dev.last_tx[0] == 0x83U && dev.last_tx[1] == 0x00U && dev.last_tx[5] == 0x01U,
          "wire frame for PULSE_EN=1");
    CHECK(fpga_spi_read_reg(&dev, FPGA_SPI_REG_STATUS, &stat) == FPGA_SPI_OK, "read STATUS");
    CHECK((stat & FPGA_SPI_STAT_PLL_LOCK) != 0UL, "STATUS reports PLL lock");
    CHECK((stat & FPGA_SPI_STAT_PULSE_ACTIVE) != 0UL, "STATUS reports pulse active");

    /* Start burst pulse with width=1 (8ns) and count=16 */
    CHECK(fpga_spi_set_pulse(&dev, 1U, 1U, 16U) == FPGA_SPI_OK, "set_pulse burst");
    CHECK(fake.regs[FPGA_SPI_REG_CTRL] == 0x00100103UL, "FPGA CTRL latched burst params");

    /* Stop pulse */
    CHECK(fpga_spi_set_pulse(&dev, 0U, 0U, 0U) == FPGA_SPI_OK, "set_pulse stop");
    CHECK(fake.regs[FPGA_SPI_REG_CTRL] == 0x00000000UL, "FPGA CTRL cleared to 0");
    CHECK(fpga_spi_read_reg(&dev, FPGA_SPI_REG_STATUS, &stat) == FPGA_SPI_OK, "read STATUS after stop");
    CHECK((stat & FPGA_SPI_STAT_PULSE_ACTIVE) == 0UL, "STATUS reports pulse inactive");
    CHECK((stat >> 16) == 3UL, "STATUS write counter equals 3");

    /* Read DATA0 */
    CHECK(fpga_spi_read_reg(&dev, FPGA_SPI_REG_DATA0, &data0) == FPGA_SPI_OK, "read DATA0");
    CHECK(data0 == 0x00056CE0UL, "DATA0 value exact");

    /* RDY input */
    fake.rdy_pin = 0U;
    CHECK(fpga_spi_read_rdy(&dev) == 0U, "read_rdy low");
    fake.rdy_pin = 1U;
    CHECK(fpga_spi_read_rdy(&dev) == 1U, "read_rdy high");

    /* Optional read_rdy callback = NULL */
    bus.read_rdy = NULL;
    CHECK(fpga_spi_init(&dev, &bus) == FPGA_SPI_OK, "init ok without read_rdy");
    CHECK(fpga_spi_read_rdy(&dev) == 0U, "read_rdy returns 0 when callback NULL");

    /* Parameter checks */
    CHECK(fpga_spi_read_reg(&dev, FPGA_SPI_REG_WHO_AM_I, NULL) == FPGA_SPI_ERR_PARAM,
          "read_reg NULL output rejected");
    {
        FpgaSpiLink uninit;
        memset(&uninit, 0, sizeof(uninit));
        CHECK(fpga_spi_check_link(&uninit, &stat) == FPGA_SPI_ERR_PARAM,
              "uninitialized dev rejected");
    }
}

int main(void)
{
    test_frame_and_ctrl_helpers();
    test_link_self_test_and_faults();
    test_pulse_control_and_registers();

    if (g_failed == 0U) {
        printf("PASS: test_fpga_spi_link (%u checks)\n", g_checks);
        return 0;
    }
    printf("FAIL: test_fpga_spi_link (%u failed / %u checks)\n", g_failed, g_checks);
    return 1;
}
