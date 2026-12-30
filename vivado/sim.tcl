# vivado -mode batch -source vivado/sim.tcl -tclargs core|axi|vip
source [file join [file dirname [file normalize [info script]]] common.tcl]
set mode [lindex $argv 0]
set tops [dict create core tb_SHA256_Core axi tb_sha_lite_multiblock vip tb_sha_axi_vip]
set markers [dict create core "ALL SHA256_CORE INTEGRATION TESTS PASSED" axi "ALL PASS" vip "AXI VIP REGISTER TEST PASS"]
if {![dict exists $tops $mode]} {error "Use -tclargs core, axi or vip"}
set top [dict get $tops $mode]
new_project sim_$mode 0
if {$mode eq "vip"} {
    load_design sha_axi_vip_bd
} else {
    add_files -norecurse [glob -directory [file join $ipdir src] *.sv]
    if {$mode eq "axi"} {
        add_files -norecurse [glob -directory [file join $ipdir hdl] *S00_AXI.v]
    }
}
add_files -fileset sim_1 -norecurse [file join $root tb $top.sv]
set_property top $top [get_filesets sim_1]
set_property target_simulator XSim [current_project]
set_property xsim.simulate.runtime all [get_filesets sim_1]
update_compile_order -fileset sim_1
launch_simulation -simset sim_1 -mode behavioral
close_sim
set logfile [file join $out sha_lite_ip.sim sim_1 behav xsim simulate.log]
set f [open $logfile r]
set transcript [read $f]
close $f
if {[string first [dict get $markers $mode] $transcript] < 0 || [regexp -nocase {(^|\n)(fatal|error)[:_ ]} $transcript]} {
    error "Check $logfile"
}
puts "Test $mode passed. See $logfile"
