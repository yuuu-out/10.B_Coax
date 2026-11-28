module ad9233_top(
    input   wire          sys_clk    ,
    input   wire          clk_125Mhz    ,
    input   wire          sys_rst    ,
    output  wire          spi_cs_o   ,
    output  wire          spi_sclk_o ,
    output  wire          spi_mosi_o ,
    input   wire          dco_i      ,
    input   wire  [11:0]  ad_data_i  ,
    output  wire          adc_clk    ,
    output  wire          oeb_o      , // 1：关闭输出时钟  0：开启输出时钟
    output  wire          pwd_o      , // 1：ADC断电     0：ADC正常工作
    output   reg  [11:0]  ad_data_o
);

// 内部时钟版本代码
// Volt = DATA * ( VREF / 4096 ) , VREF = 1.25V 或 1.5V 或 1.75V 或者2.0V通过SPI配置 , DATA范围 -2048-2047，输入不带衰减
// Volt = DATA * ( VREF * 10 / 4096 ) , DATA范围 -2048-2047，输入带衰减10倍


// AD9233 SPI 配置模块
ad9233_spi u_ad9233_spi(
    .sys_clk  ( sys_clk    ), 
    .sys_rst  ( sys_rst    ),
    .spi_cs_n ( spi_cs_o   ),
    .spi_sclk ( spi_sclk_o ),
    .spi_mosi ( spi_mosi_o )
);

// dco上升沿获取ADC数据
always@( posedge dco_i or negedge sys_rst )
begin
    if( !sys_rst )begin
        ad_data_o <= 12'd0;
    end
    else begin
        ad_data_o <= ad_data_i;
    end
end

assign adc_clk = clk_125Mhz;
assign pwd_o   = 1'b0; 
assign oeb_o   = 1'b0;

endmodule

