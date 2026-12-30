# Shared Vivado 2025.2 project setup. Work only on copies of the BDs.
set root [file dirname [file dirname [file normalize [info script]]]]
set ipdir [file join $root rtl sha_lite_ip_1_0]
proc new_project {folder board_needed} {
    global root ipdir out
    set out [file join $root build $folder]
    if {[file exists $out]} {
        error "Output already exists: $out. Move it aside before rebuilding."
    }
    set board digilentinc.com:arty-a7-35:part0:1.0
    if {$board_needed && ![llength [get_board_parts -quiet $board]]} {
        error "Install the Arty A7-35 board files ($board) in Vivado."
    }
    create_project sha_lite_ip $out -part xc7a35ticsg324-1L
    if {$board_needed} {set_property board_part $board [current_project]}
    set_property target_language Verilog [current_project]
    set_property simulator_language Mixed [current_project]
    set_property ip_repo_paths [list $ipdir] [current_project]
    update_ip_catalog
    if {![llength [get_ipdefs -all -quiet xilinx.com:user:sha_lite_ip:1.3]]} {
        error "Cannot locate sha_lite_ip v1.3 in $ipdir"
    }
}
proc load_design {name} {
    global root out
    set dest [file join $out sha_lite_ip.srcs sources_1 bd]
    file mkdir $dest
    file copy [file join $root vivado bd $name] [file join $dest $name]
    set file [file join $dest $name $name.bd]
    add_files -norecurse $file
    set bd [get_files $file]
    open_bd_design $bd
    if {[get_property VLNV [get_bd_cells /sha_lite_ip_0]] ne "xilinx.com:user:sha_lite_ip:1.3"} {
        error "Incorrect SHA IP version in $name"
    }
    validate_bd_design
    save_bd_design
    generate_target all $bd
    return $bd
}
