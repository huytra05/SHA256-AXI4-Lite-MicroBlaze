# Reference pinout from reports/sha_soc_wrapper_io_placed.rpt.
# Vivado's board flow already supplies constraints. Do not apply twice.
set_property -dict {PACKAGE_PIN E3  IOSTANDARD LVCMOS33} [get_ports sys_clock]
set_property -dict {PACKAGE_PIN C2  IOSTANDARD LVCMOS33} [get_ports reset]
set_property -dict {PACKAGE_PIN A9  IOSTANDARD LVCMOS33} [get_ports usb_uart_rxd]
set_property -dict {PACKAGE_PIN D10 IOSTANDARD LVCMOS33} [get_ports usb_uart_txd]
# For a standalone pin flow, only if clk_wiz does not already define this clock.
if {![llength [get_clocks -quiet -of_objects [get_ports sys_clock]]]} {
    create_clock -name sys_clock -period 10.000 [get_ports sys_clock]
}
