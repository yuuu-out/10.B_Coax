`timescale 1ns/1ps
// Testbench: emulate STM32 SPI4 master (Mode 0, 1.875 MHz, 6-byte frame) against mcu_spi_slave + pulse_gen
module tb_mcu_spi;

reg clk = 0;
always #4 clk = ~clk;            // 125 MHz

reg rst_n = 0;
reg sck = 0, cs_n = 1, mosi = 0;
wire miso, pulse_en, pulse_o;

mcu_spi_slave dut (
    .clk(clk), .rst_n(rst_n),
    .spi_sck_i(sck), .spi_cs_n_i(cs_n), .spi_mosi_i(mosi), .spi_miso_o(miso),
    .pll_lock_i(1'b1), .pulse_active_i(pulse_en),
    .pulse_en_o(pulse_en), .ctrl_o()
);

pulse_gen #(.PULSE_WIDTH_CNT(5), .PULSE_PERIOD_CNT(1000)) pg (
    .clk_125m(clk), .rst_n(rst_n), .key_en(pulse_en), .pulse_o(pulse_o)
);

localparam HALF = 267;           // 1.875 MHz SCK half period (ns)
integer errors = 0;

task spi_frame(input [7:0] cmd, input [31:0] wdata, output [31:0] rdata);
    reg [47:0] tx; reg [47:0] rx; integer i;
    begin
        tx = {cmd, 8'h00, wdata};
        rx = 48'd0;
        cs_n = 0; #2000;
        for (i = 47; i >= 0; i = i - 1) begin
            mosi = tx[i];          // Mode 0: data set while SCK low
            #HALF; sck = 1;        // sample on rising edge
            rx[i] = miso;
            #HALF; sck = 0;
        end
        #2000; cs_n = 1; #2000;
        rdata = rx[31:0];
    end
endtask

reg [31:0] r;
integer pulses; reg pulse_d;
always @(posedge clk) begin pulse_d <= pulse_o; if (pulse_o & ~pulse_d) pulses = pulses + 1; end

initial begin
    pulses = 0;
    #100 rst_n = 1; #200;

    spi_frame(8'h83, 32'h0, r);                                  // boot: CTRL=0
    spi_frame(8'h00, 32'h0, r);                                  // WHO_AM_I
    if (r !== 32'h46504741) begin errors = errors + 1; $display("FAIL WHO=%h", r); end
    else $display("PASS WHO_AM_I=%h", r);

    spi_frame(8'h81, 32'hA55A1235, r); spi_frame(8'h01, 0, r);
    if (r !== 32'hA55A1235) begin errors = errors + 1; $display("FAIL TEST1=%h", r); end else $display("PASS TEST=%h", r);
    spi_frame(8'h81, 32'h5AA5432A, r); spi_frame(8'h01, 0, r);
    if (r !== 32'h5AA5432A) begin errors = errors + 1; $display("FAIL TEST2=%h", r); end else $display("PASS TEST=%h", r);

    if (pulses != 0) begin errors = errors + 1; $display("FAIL pulses before enable=%0d", pulses); end

    spi_frame(8'h83, 32'h00000001, r);                           // PULSE_EN=1
    spi_frame(8'h02, 0, r);
    $display("STATUS=%h (lock=%b active=%b frames=%0d)", r, r[0], r[1], r[31:16]);
    if (r[1:0] !== 2'b11) errors = errors + 1;
    spi_frame(8'h03, 0, r);
    if (r !== 32'h1) begin errors = errors + 1; $display("FAIL CTRL readback=%h", r); end

    #100000;                                                     // 100 us -> ~12 pulses @ 8 us period
    spi_frame(8'h83, 32'h0, r);                                  // PULSE_EN=0
    $display("pulses while enabled = %0d", pulses);
    if (pulses < 10) errors = errors + 1;
    pulses = 0;
    #50000;
    if (pulses != 0) begin errors = errors + 1; $display("FAIL pulses after disable=%0d", pulses); end

    // aborted frame (CS released early) must not write
    cs_n = 0; #2000; repeat (20) begin #HALF sck = 1; #HALF sck = 0; end #2000; cs_n = 1; #2000;
    spi_frame(8'h03, 0, r);
    if (r !== 32'h0) begin errors = errors + 1; $display("FAIL aborted frame wrote CTRL=%h", r); end

    if (errors == 0) $display("ALL TESTS PASSED"); else $display("TESTS FAILED: %0d", errors);
    $finish;
end

endmodule
