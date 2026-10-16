# Description: Host-side DDR3 smoke test over jtag2axi.
#
# Run this before letting the CPU touch DDR. If the MIG never finishes
# calibration, an AXI access never gets a response, and because the crossbar
# has no timeout the core simply hangs with no diagnostic. Driving the same bus
# from JTAG turns such a failure into a mismatch (or a timed-out transaction)
# in this script rather than a dead SoC.
#
# All words are written first and read back afterwards, so a dead or shorted
# address line shows up as one location overwriting another.
#
# Expects the hardware manager to be open already (open_hw_manager.tcl).
# Input args (optional):
#    -argv0: DDR base address (default 0x10000000)
#    -argv1: DDR size in bytes (default 0x08000000, 128 MiB)

if { $argc >= 2 } {
    set DDR_BASE [lindex $argv 0]
    set DDR_SIZE [lindex $argv 1]
} else {
    set DDR_BASE 0x10000000
    set DDR_SIZE 0x08000000
}

set_msg_config -id {Labtoolstcl 44-481} -limit 99999

set hw_axi [lindex [get_hw_axis] 0]
reset_hw_axi $hw_axi

proc axi_write {addr data} {
    global hw_axi
    create_hw_axi_txn ddr3_txn $hw_axi -type write -force -address $addr -data $data -len 1
    run_hw_axi -quiet [get_hw_axi_txns ddr3_txn]
}

proc axi_read {addr} {
    global hw_axi
    create_hw_axi_txn ddr3_txn $hw_axi -type read -force -address $addr -len 1
    run_hw_axi -quiet [get_hw_axi_txns ddr3_txn]
    # DATA, not the report text: report_hw_axi_txn prints address and data
    # together and picking a word out of it silently yields the address.
    return [get_property DATA [get_hw_axi_txns ddr3_txn]]
}

# Address lines: the first and last word, plus one word per address bit
# (offsets 0x4 .. DDR_SIZE/2). A controller that calibrated but has a dead
# row/column/bank line still passes at offset 0 and fails further in.
set offsets [list 0x0]
for {set b 2} {(1 << $b) < $DDR_SIZE} {incr b} {
    lappend offsets [format 0x%x [expr {1 << $b}]]
}
lappend offsets [format 0x%x [expr {$DDR_SIZE - 4}]]

# Data lines: walking one and walking zero, one word each, in a block that no
# address-line offset above touches (0x300 .. 0x3fc)
set data_words {}
for {set i 0} {$i < 32} {incr i} {
    lappend data_words [list [format 0x%x [expr {0x300 + 4*$i}]]  [format %08x [expr {1 << $i}]]]
    lappend data_words [list [format 0x%x [expr {0x380 + 4*$i}]]  [format %08x [expr {~(1 << $i) & 0xffffffff}]]]
}

# Address-dependent pattern, so a read returning another location's data is
# caught rather than looking like success
set words {}
foreach off $offsets {
    lappend words [list $off [format %08x [expr {($off ^ 0xa5a5a5a5) & 0xffffffff}]]]
}
set words [concat $words $data_words]

puts "=== DDR3 smoke test: base $DDR_BASE, size $DDR_SIZE, [llength $words] words ==="

foreach w $words {
    lassign $w off pat
    axi_write [format 0x%08x [expr {$DDR_BASE + $off}]] $pat
}

set fails 0
foreach w $words {
    lassign $w off want
    set addr [format 0x%08x [expr {$DDR_BASE + $off}]]
    set got  [string tolower [axi_read $addr]]
    if {[scan $got %x] == [scan $want %x]} {
        puts "  OK   $addr -> $got"
    } else {
        puts "  FAIL $addr -> $got (expected $want)"
        incr fails
    }
}

puts ""
if {$fails == 0} {
    puts "RESULT: DDR3 PASS -- all [llength $words] words read back correctly"
} else {
    puts "RESULT: DDR3 FAIL -- $fails of [llength $words] words wrong"
    puts "If every word is wrong, calibration probably never completed."
    puts "If only some address-bit offsets are wrong, suspect those address lines."
    exit 1
}
