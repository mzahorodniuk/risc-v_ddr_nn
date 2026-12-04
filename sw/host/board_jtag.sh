#!/bin/bash
# Description: Control the board over USB-JTAG, one step per call.
#              The UART is logged by uart_log.py.
#
# Usage:
#   board_jtag.sh program <bitstream> [probes.ltx]   load a full bitstream
#   board_jtag.sh run <example> <log> [timeout_s]    load, run to exit, log UART until RESULT:
#   board_jtag.sh start <example> <log> [timeout_s]  load, leave running, log UART in background
#   board_jtag.sh openocd_stop                       stop this board's OpenOCD
#
# Env:   UART_SCREEN=<session>  read the UART through that screen session
#        EXAMPLES=<dir>         take the examples from another tree
#        UNTIL=<text>           line that ends a run (default "RESULT:")
# Needs: settings.sh and Vivado's settings64.sh sourced.
set -e
XIL=${SIMPLYV_ROOT_DIR}/hw/xilinx
HERE=$(dirname $(realpath $0))
# Programs come from this script's tree (settings.sh may be another worktree's)
EXAMPLES=${EXAMPLES:-$(realpath $HERE/../SoC/examples)}
UNTIL=${UNTIL:-RESULT:}
OCD_LOG=/tmp/board_jtag_openocd_${XILINX_JTAG_SERIAL}.log

# PIDs of the processes named $1 that were started for this board (their
# environment carries this board's XILINX_JTAG_SERIAL)
own_pids() {
    local pid
    for pid in $(pgrep -x $1); do
        tr '\0' '\n' < /proc/$pid/environ 2>/dev/null \
            | grep -qx "XILINX_JTAG_SERIAL=${XILINX_JTAG_SERIAL}" && echo $pid
    done
    return 0
}

stop_own() {
    local pids=$(own_pids $1)
    [ -n "$pids" ] && { kill $pids 2>/dev/null || true; }   # it may have exited by now
    for i in $(seq 1 20); do [ -z "$(own_pids $1)" ] && break; sleep 0.5; done
    return 0
}

openocd_stop() {
    stop_own openocd
}

openocd_up() {
    if [ -z "$(own_pids openocd)" ]; then
        stop_own hw_server
        sleep 1
        (cd $XIL && nohup make openocd_run > $OCD_LOG 2>&1 &)
        for i in $(seq 1 180); do
            grep -q "Listening on port" $OCD_LOG 2>/dev/null && break
            sleep 0.5
        done
        grep -q "Listening on port" $OCD_LOG || { tail -20 $OCD_LOG; exit 1; }
    fi
}

case $1 in
program)
    openocd_stop
    stop_own hw_server
    sleep 2
    bit=$(realpath $2)
    # probe file: given, next to the bitstream, or at a kept build's root
    ltx=${3:-$(dirname $2)/simplyv.ltx}
    [ -e $ltx ] || ltx=$(dirname $2)/../simplyv.ltx
    ltx=$(realpath $ltx)
    for try in 1 2 3; do
        if (cd $XIL && make program_bitstream XILINX_BITSTREAM=$bit XILINX_PROBE_LTX=$ltx) \
            > /tmp/board_jtag_program.log 2>&1; then break; fi
        echo "program attempt $try failed"; tail -5 /tmp/board_jtag_program.log; sleep 5
    done
    grep -E "End of startup status|ERROR" /tmp/board_jtag_program.log | tail -3
    stop_own hw_server
    ;;
run)
    openocd_up
    log=$(realpath -m $3)
    python3 $HERE/uart_log.py ${UART_SCREEN:+--screen $UART_SCREEN} --out $log --until "$UNTIL" --timeout ${4:-300} &
    ul=$!
    sleep 1
    (cd $XIL && timeout ${4:-300} make gdb_run EXAMPLE=$2 ELF_PATH=$EXAMPLES/$2/bin/$2.elf) > $log.gdb 2>&1 || true
    wait $ul
    grep -E "_exit_wfi_ok|_exit_wfi_error" $log.gdb | tail -1
    ;;
start)
    openocd_up
    log=$(realpath -m $3)
    python3 $HERE/uart_log.py ${UART_SCREEN:+--screen $UART_SCREEN} --out $log --until "$UNTIL" --timeout ${4:-600} &
    echo $! > $log.pid
    sleep 1
    (cd $XIL && make gdb_start EXAMPLE=$2 ELF_PATH=$EXAMPLES/$2/bin/$2.elf) > $log.gdb 2>&1
    openocd_stop
    ;;
openocd_stop)
    openocd_stop
    ;;
esac
