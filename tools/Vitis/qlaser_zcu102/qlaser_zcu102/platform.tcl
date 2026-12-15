# 
# Usage: To re-create this platform project launch xsct with below options.
# xsct C:\Work\UW-Quantum\github\NANO_QLASER\tools\Vitis\qlaser_zcu102\qlaser_zcu102\platform.tcl
# 
# OR launch xsct and run below command.
# source C:\Work\UW-Quantum\github\NANO_QLASER\tools\Vitis\qlaser_zcu102\qlaser_zcu102\platform.tcl
# 
# To create the platform in a different location, modify the -out option of "platform create" command.
# -out option specifies the output directory of the platform project.

platform create -name {qlaser_zcu102}\
-hw {C:\Work\UW-Quantum\github\NANO_QLASER\tools\Vitis\qlaser_top.xsa}\
-proc {psu_cortexa53_0} -os {standalone} -arch {64-bit} -fsbl-target {psu_cortexa53_0} -out {C:/Work/UW-Quantum/github/NANO_QLASER/tools/Vitis/qlaser_zcu102}

platform write
platform generate -domains 
platform active {qlaser_zcu102}
platform generate
platform active {qlaser_zcu102}
bsp reload
platform generate -domains 
platform active {qlaser_zcu102}
platform config -updatehw {C:/Work/UW-Quantum/github/NANO_QLASER/tools/Vitis/qlaser_top.xsa}
platform generate -domains 
platform active {qlaser_zcu102}
platform generate -domains 
