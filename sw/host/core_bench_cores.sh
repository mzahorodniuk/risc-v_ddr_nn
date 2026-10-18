#!/usr/bin/env bash
# Description:
#   Run programs of the core benchmark on every core: program each core's
#   bitstream, check DDR, start its debugger (OpenOCD, or the XSDB backend for
#   MicroBlaze-V), run sw/host/core_bench.sh, and put the board back on the
#   CV32E40P+FPU bitstream at the end (doc/FP32_VS_TVM.md).
#
#     sw/host/core_bench_cores.sh <program> ...     e.g. onnx_fp32 tvm_bw8a8-int
#
#   CORES selects the cores (default: all five). Results go to
#   doc/figures/data/core_bench/<core>/, logs of this script to $LOG_DIR
#   (default /tmp). Every bitstream is reprogrammed before its runs: a core
#   left idle for hours has twice been found hung on its first run.
#
#   Stops only the Nexys's OpenOCD (selected by its JTAG serial) and the
#   hw_server / XSDB processes started after this script began, by PID.

set -u

ROOT=$(cd "$(dirname "$0")/../.." && pwd)
cd "$ROOT"
CORES=${CORES:-"cv32e40p_fpu cv32e40p_int ibex mbv32 mbv32_fpu"}
LOG_DIR=${LOG_DIR:-/tmp}
NEXYS_SERIAL=210292B065FF
T0=$(date +%s)
[ $# -gt 0 ] || { echo "usage: $0 <program> ..." >&2; exit 2; }

log() { echo "[core_bench_cores $(date +%H:%M:%S)] $*"; }

started_after_t0() {
    local st
    st=$(stat -c %Y /proc/$1 2>/dev/null) || return 1
    [ "$st" -ge "$T0" ]
}

stop_debuggers() {
    local p
    for p in $(pgrep -x openocd); do
        tr '\0' '\n' < /proc/$p/environ 2>/dev/null | grep -q "XILINX_JTAG_SERIAL=$NEXYS_SERIAL" && kill $p
    done
    for p in $(pgrep -x rdi_xsdb) $(pgrep -x -f 'sleep infinity'); do
        started_after_t0 $p && kill $p
    done
    sleep 2
    for p in $(pgrep -x hw_server); do
        started_after_t0 $p && kill $p
    done
    sleep 3
}

bitstream_of() {
    case $1 in
        cv32e40p_fpu) echo build_nexys_ddr2_fpu ;;
        cv32e40p_int) echo build_nexys_ddr2 ;;
        ibex)         echo build_nexys_ddr2_ibex ;;
        mbv32)        echo build_nexys_ddr2_mbv32 ;;
        mbv32_fpu)    echo build_nexys_ddr2_mbv32_fpu ;;
    esac
}

program() {
    local b=$1 try
    export XILINX_PROJECT_BUILD_DIR=$ROOT/hw/xilinx/$b
    for try in 1 2; do
        timeout 600 make -C hw/xilinx program_bitstream > "$LOG_DIR/cores_prog_$b.log" 2>&1 &&
            grep -q 'End of startup status: HIGH' "$LOG_DIR/cores_prog_$b.log" && break
        log "programming $b failed (attempt $try)"
        stop_debuggers
    done
    timeout 900 make -C hw/xilinx ddr3_test > "$LOG_DIR/cores_ddr_$b.log" 2>&1
    log "$b: $(grep '^RESULT' "$LOG_DIR/cores_ddr_$b.log")"
}

start_openocd() {
    setsid nohup make -C hw/xilinx openocd_run GDB_PORT=3014 > "$LOG_DIR/cores_openocd.log" 2>&1 < /dev/null &
    sleep 8
    log "OpenOCD: $(grep -o 'misa=0x[0-9a-f]*' "$LOG_DIR/cores_openocd.log")"
}

start_xsdb() {
    setsid nohup bash -c "sleep infinity | xsdb -interactive $ROOT/hw/xilinx/scripts/load_binary/xsdb_backend.tcl" \
        > "$LOG_DIR/cores_xsdb.log" 2>&1 < /dev/null &
    sleep 15
    log "XSDB: $(grep -o 'Hart #0.*' "$LOG_DIR/cores_xsdb.log" | tail -1)"
}

for core in $CORES; do
    stop_debuggers
    program "$(bitstream_of $core)"
    stop_debuggers
    case $core in
        mbv32*) start_xsdb ;;
        *)      start_openocd ;;
    esac
    sw/host/core_bench.sh $core doc/figures/data/core_bench/$core "$@"
done

stop_debuggers
program build_nexys_ddr2_fpu
stop_debuggers
make -s -C sw/SoC lib F_EXTENSION=Y > /dev/null 2>&1
log "done; board on build_nexys_ddr2_fpu"
