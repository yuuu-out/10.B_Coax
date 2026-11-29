module top (
    input clk,
    input rst_n,

	input [11:0] adc_data_i,
	
	output [11:0] dac_data_o

);


  

  

/*                 PLL倍频时钟                 */
wire clk_125M, rst_d, lock;

pll	pll_inst (
	.areset ( !rst_n ),
	.inclk0 ( clk ),
	.c0 ( clk_125M ),
	.locked ( lock )
	);

// assign rst_d = rst_n & lock;




endmodule //top