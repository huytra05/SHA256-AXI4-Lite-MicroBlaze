# vivado -mode batch -source vivado/build_sha.tcl
source [file join [file dirname [file normalize [info script]]] common.tcl]
new_project hw 1
set bd [load_design sha_soc]
set wrapper [make_wrapper -files $bd -top]
add_files -norecurse $wrapper
set_property top sha_soc_wrapper [get_filesets sources_1]
update_compile_order -fileset sources_1
launch_runs impl_1 -to_step write_bitstream -jobs 4
wait_on_run impl_1
set bit [file join [get_property DIRECTORY [get_runs impl_1]] sha_soc_wrapper.bit]
if {![file isfile $bit]} {error "Bitstream missing. See impl_1/runme.log"}
open_run impl_1
file copy $bit $out
write_hw_platform -fixed -include_bit -force -file [file join $out sha_soc_wrapper.xsa]
report_timing_summary -file [file join $out timing.rpt]
report_utilization -file [file join $out utilization.rpt]
report_power -file [file join $out power.rpt]
report_drc -file [file join $out drc.rpt]
puts "Hardware exported to $out"
