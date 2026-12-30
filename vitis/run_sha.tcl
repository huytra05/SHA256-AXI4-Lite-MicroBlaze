# xsdb vitis/run_sha.tcl [bitstream application.elf]
# Connect only one Arty A7-35T. This replaces its volatile FPGA configuration.
set root [file dirname [file dirname [file normalize [info script]]]]
if {[llength $argv] == 0} {
    set bit [file join $root release sha_soc_wrapper.bit]
    set elf [file join $root release sha_jtag_test.elf]
} elseif {[llength $argv] == 2} {
    lassign $argv bit elf
} else {
    error "Usage: xsdb vitis/run_sha.tcl ?bitstream application.elf?"
}
foreach path [list $bit $elf] {
    if {![file isfile $path]} {error "File missing: $path"}
}
connect
targets -set -filter {name =~ "xc7a35t*"}
fpga -file $bit
after 1000
targets -set -filter {name =~ "MicroBlaze #0*"}
rst -processor
after 100
dow $elf
con
puts "Running $elf. Check UART at 115200 8N1."
disconnect
