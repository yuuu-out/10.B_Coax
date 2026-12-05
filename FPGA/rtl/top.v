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

   /*				  脉冲接口				*/
   output          pulse_o    ,

   /*		  STM32 SPI4 从机接口（Mode 0, 3.3V）		*/
   input           mcu_spi_sck  ,   // AB20 - PE2 (P2-16)
   input           mcu_spi_cs_n ,   // W20  - PE4 (P2-14)
   input           mcu_spi_mosi ,   // AA20 - PE6 (P2-12)
   output          mcu_spi_miso     // AA19 - PE5 (P2-13)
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

/*                 STM32 SPI4 寄存器从机                 */
wire pulse_en;

mcu_spi_slave mcu_spi_inst (
    .clk            (clk_125M    ),
    .rst_n          (rst_d       ),
    .spi_sck_i      (mcu_spi_sck ),
    .spi_cs_n_i     (mcu_spi_cs_n),
    .spi_mosi_i     (mcu_spi_mosi),
    .spi_miso_o     (mcu_spi_miso),
    .pll_lock_i     (lock        ),
    .pulse_active_i (pulse_en    ),
    .pulse_en_o     (pulse_en    ),
    .ctrl_o         (            )
);

/*                 单管脚脉冲发送（由 STM32 写 REG_CTRL.bit0 控制）                 */
pulse_gen #(
    .PULSE_WIDTH_CNT  (5),       // 脉宽周期数：1=8ns, 2=16ns, 10=80ns ...
    .PULSE_PERIOD_CNT (125_000)  // 重复周期：125_000=1ms (1kHz)
) pulse_inst (
    .clk_125m (clk_125M ),
    .rst_n    (rst_d    ),
    .key_en   (pulse_en ),   // STM32 写 CTRL=0x00000001 开始发脉冲，写 0 停止
    .pulse_o  (pulse_o  )
);

// 暂未使用的 DAC 输出端口置零，避免悬空告警
assign dac_clk  = 1'b0;
assign dac_data = 14'd0;

endmodule //top