module top (
    input 			clk,
    input 			rst_n,

	output          spi_cs_o   ,
    output          spi_sclk_o ,
    output          spi_mosi_o ,
    input           dco_i      ,
    input   [11:0]  ad_data_i  ,
    output          adc_clk    ,
    output          oeb_o      ,
    output          pwd_o      ,
    output  [11:0]  ad_data_o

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
    .sys_clk    (clk),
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







endmodule //top