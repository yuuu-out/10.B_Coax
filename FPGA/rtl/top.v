module top (
    input 			clk,
    input 			rst_n,

	/*				  adc接口				*/
	output          spi_cs_o   ,
    output          spi_sclk_o ,
    output          spi_mosi_o ,
    input           dco_i      ,
    input   [11:0]  ad_data_i  ,
    output          adc_clk    ,
    output          oeb_o      ,
    output          pwd_o      ,
    output  [11:0]  ad_data_o  ,


	/*				  dac接口				*/
	output          dac_clk    ,
	output  [13:0]  dac_data   ,

	/*				  按键接口				*/
	input           key_n      ,

    /*				  脉冲接口				*/
    output          pulse_o
);


  

  

/*                 PLL倍频时钟                 */
wire clk_125M, rst_d, lock;

pll	pll_inst (
	.areset ( !rst_n ),
	.inclk0 ( clk ),
	.c0 ( clk_125M ),
	.locked ( lock )
	);


assign rst_d = rst_n & lock;

wire [11:0] adc_data_o /*synthesis keep*/;


ad9233_top adc_inst (
    .sys_clk    (clk_125M),
    .clk_125Mhz (clk_125M),
    .sys_rst    (rst_d),
    .spi_cs_o   (spi_cs_o  ),
    .spi_sclk_o (spi_sclk_o),
    .spi_mosi_o (spi_mosi_o),
    .dco_i      (dco_i     ),
    .ad_data_i  (ad_data_i ),
    .adc_clk    (adc_clk   ),
    .oeb_o      (oeb_o     ), 
    .pwd_o      (pwd_o     ), 
    .ad_data_o  (ad_data_o)
);

/*                 按键消抖与单管脚脉冲发送                 */
wire key_state;

key_debounce #(
    .CLK_FREQ_HZ (125_000_000),
    .DEBOUNCE_MS (20),
    .ACTIVE_LOW  (1'b1)
) key_debounce_inst (
    .sys_clk     (clk_125M ),
    .sys_rst_n   (rst_d    ),
    .key_i       (key_n    ),
    .key_state_o (key_state),
    .key_press_o (         )
);

pulse_gen #(
    .PULSE_WIDTH_CNT  (5),       // 脉宽周期数：1=8ns, 2=16ns, 10=80ns ...
    .PULSE_PERIOD_CNT (125_000)  // 重复周期：125_000=1ms (1kHz)
) pulse_inst (
    .clk_125m (clk_125M ),
    .rst_n    (rst_d    ),
    .key_en   (key_state),
    .pulse_o  (pulse_o  )
);

// 暂未使用的 DAC 输出端口置零，避免悬空告警
assign dac_clk  = 1'b0;
assign dac_data = 14'd0;

endmodule //top