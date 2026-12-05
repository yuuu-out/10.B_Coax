// STM32H743 (SPI4 Master) -> FPGA (Slave) register-mapped SPI link.
// Protocol must match STM32/User/fpga_spi_link.h on branch STM32:
//   - SPI Mode 0 (CPOL=0, CPHA=0), 8-bit, MSB first, CS_N active low
//   - Fixed 6-byte frame per CS_N low:
//       Byte0: CMD   (bit7: 1=Write, 0=Read; bit6:0 = register address)
//       Byte1: DUMMY (turnaround, FPGA preloads read data)
//       Byte2..5: 32-bit big-endian payload (MOSI on write / MISO on read)
//   - Write commits only on CS_N rising edge after exactly 48 SCK rising edges.
//
// Register map:
//   0x00 WHO_AM_I RO 0x46504741 ("FPGA")
//   0x01 TEST     RW 32-bit loopback scratch
//   0x02 STATUS   RO bit0=PLL lock, bit1=pulse active, bit2=data ready(0),
//                    [31:16]=valid frame counter
//   0x03 CTRL     RW bit0=PULSE_EN, bit1=BURST_MODE, [15:8]=width, [31:16]=count
//                    (currently only PULSE_EN drives pulse_gen; others read back only)
//   0x04..0x07 DATA0..3 RO reserved (0)
//
// SCK (1.875 MHz) / CS_N / MOSI are oversampled by clk (125 MHz) through
// 3-stage synchronizers; MISO is updated on SCK falling edge.
module mcu_spi_slave (
    input  wire        clk,
    input  wire        rst_n,

    input  wire        spi_sck_i,
    input  wire        spi_cs_n_i,
    input  wire        spi_mosi_i,
    output reg         spi_miso_o,

    input  wire        pll_lock_i,
    input  wire        pulse_active_i,

    output wire        pulse_en_o,
    output wire [31:0] ctrl_o
);

localparam [31:0] WHO_AM_I_VAL = 32'h4650_4741;

localparam [6:0] REG_WHO_AM_I = 7'h00;
localparam [6:0] REG_TEST     = 7'h01;
localparam [6:0] REG_STATUS   = 7'h02;
localparam [6:0] REG_CTRL     = 7'h03;

// ---------------- input synchronizers ----------------
reg [2:0] sck_sync;
reg [2:0] cs_sync;
reg [1:0] mosi_sync;

always @(posedge clk or negedge rst_n) begin
    if (!rst_n) begin
        sck_sync  <= 3'b000;
        cs_sync   <= 3'b111;
        mosi_sync <= 2'b00;
    end
    else begin
        sck_sync  <= {sck_sync[1:0], spi_sck_i};
        cs_sync   <= {cs_sync[1:0],  spi_cs_n_i};
        mosi_sync <= {mosi_sync[0],  spi_mosi_i};
    end
end

wire sck_rise = (sck_sync[2:1] == 2'b01);
wire sck_fall = (sck_sync[2:1] == 2'b10);
wire cs_act   = ~cs_sync[1];                  // CS_N low = frame active
wire cs_rise  = (cs_sync[2:1] == 2'b01);      // frame end
wire mosi_s   = mosi_sync[1];

// ---------------- registers ----------------
reg [31:0] reg_test;
reg [31:0] reg_ctrl;
reg [15:0] frame_cnt;

wire [31:0] reg_status = {frame_cnt, 13'd0, 1'b0, pulse_active_i, pll_lock_i};

assign ctrl_o     = reg_ctrl;
assign pulse_en_o = reg_ctrl[0];

function [31:0] reg_read;
    input [6:0] addr;
    begin
        case (addr)
            REG_WHO_AM_I: reg_read = WHO_AM_I_VAL;
            REG_TEST:     reg_read = reg_test;
            REG_STATUS:   reg_read = reg_status;
            REG_CTRL:     reg_read = reg_ctrl;
            default:      reg_read = 32'd0;    // DATA0..3 reserved
        endcase
    end
endfunction

// ---------------- frame shift logic ----------------
reg [5:0]  bit_cnt;     // number of SCK rising edges received in this frame
reg [7:0]  cmd;
reg [31:0] rx_shift;
reg [31:0] tx_shift;
reg        load_tx;

always @(posedge clk or negedge rst_n) begin
    if (!rst_n) begin
        bit_cnt    <= 6'd0;
        cmd        <= 8'd0;
        rx_shift   <= 32'd0;
        tx_shift   <= 32'd0;
        load_tx    <= 1'b0;
        spi_miso_o <= 1'b0;
        reg_test   <= 32'd0;
        reg_ctrl   <= 32'd0;            // power-up: pulses disabled
        frame_cnt  <= 16'd0;
    end
    else begin
        load_tx <= 1'b0;

        if (!cs_act) begin
            bit_cnt    <= 6'd0;
            spi_miso_o <= 1'b0;

            // Commit write at CS_N rising edge only for a complete 48-bit frame
            if (cs_rise && bit_cnt == 6'd48) begin
                frame_cnt <= frame_cnt + 1'b1;
                if (cmd[7]) begin
                    case (cmd[6:0])
                        REG_TEST: reg_test <= rx_shift;
                        REG_CTRL: reg_ctrl <= rx_shift;
                        default: ;
                    endcase
                end
            end
        end
        else begin
            // Sample MOSI on SCK rising edge
            if (sck_rise && bit_cnt < 6'd48) begin
                bit_cnt <= bit_cnt + 1'b1;
                if (bit_cnt < 6'd8) begin
                    cmd <= {cmd[6:0], mosi_s};
                    if (bit_cnt == 6'd7)
                        load_tx <= 1'b1;            // CMD complete -> preload read data
                end
                else if (bit_cnt >= 6'd16) begin
                    rx_shift <= {rx_shift[30:0], mosi_s};
                end
            end

            // Preload read data during DUMMY byte
            if (load_tx)
                tx_shift <= reg_read(cmd[6:0]);

            // Drive MISO on SCK falling edge: after 16th rising edge -> payload bit31
            if (sck_fall) begin
                if (bit_cnt >= 6'd16 && bit_cnt < 6'd48) begin
                    spi_miso_o <= tx_shift[31];
                    tx_shift   <= {tx_shift[30:0], 1'b0};
                end
                else begin
                    spi_miso_o <= 1'b0;
                end
            end
        end
    end
end

endmodule
