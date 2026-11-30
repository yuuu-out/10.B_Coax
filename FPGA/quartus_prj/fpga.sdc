# The board oscillator is 50 MHz; pll_inst multiplies it to 125 MHz.
create_clock -name clk -period 20.000 [get_ports {clk}]

# AD9233 data output clock at the intended 125 MSPS operating point.
# Update this period if the ADC is configured for a different sample rate.
create_clock -name dco_i -period 8.000 [get_ports {dco_i}]

derive_pll_clocks
derive_clock_uncertainty
