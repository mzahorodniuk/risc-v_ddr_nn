#!/bin/bash
# Board tests of one CV32E40P build of this repo:
#   program, ddr3_test (JTAG-to-AXI), hello_world, ddr_memtest, mem_lat,
#   ae_bench (every MODEL / IO, weights in BRAM and in DDR),
#   ae_ride on every model (core_bench_one.sh: hop 104 BRAM and DDR weights;
#   hop 10 fp32 with the FPU, tvm_bw8a8-int without).
# Usage:  test_ddr_board.sh <build dir> <core MHz> [cv32e40p_fpu | cv32e40p_int]
#         The config and the firmware are built for <core MHz> (MBUS_<MHz>);
#         afterwards the default config (MBUS_20) and library (F) return.
# Env:    SKIP="bench ride"
# Logs:   <build dir>/board_tests/; summary.log has one line per step.
BD=$(realpath $1); MHZ=${2:-20}; CORE=${3:-cv32e40p_fpu}
case $CORE in cv32e40p_fpu) F=Y ;; cv32e40p_int) F=N ;; *) echo "core $CORE?" >&2; exit 2 ;; esac
R="$(cd "$(dirname "$(readlink -f "$0")")/../.." && pwd)"
cd $R
source /tools/Xilinx/Vivado/2024.2/settings64.sh >/dev/null
export PATH=/opt/riscv32/bin:$PATH
SIMPLYV_MAIN_CLOCK=MBUS_$MHZ source settings.sh embedded nexys_a7_100t >/dev/null
make config > /dev/null 2>&1 || { echo "make config failed" >&2; exit 1; }
export XILINX_PROJECT_BUILD_DIR=$BD
O=$BD/board_tests; mkdir -p $O
P=3014
EX=$R/sw/SoC/examples
step() { echo "=== $(date -Is) $*" | tee -a $O/summary.log; }
skip() { [[ " $SKIP " == *" $1 "* ]]; }

step "build $BD at $MHZ MHz, $CORE; MBUS_FREQ_MHz $(grep -o 'MBUS_FREQ_MHz ([0-9]*u)' sw/SoC/lib/simplyv/inc/simplyv_conf.h)"
pkill -x openocd; pkill -x hw_server; sleep 2
for try in 1 2 3; do
    make -C hw/xilinx program_bitstream > $O/program.log 2>&1 && break
    sleep 5; pkill -x hw_server; sleep 2
done
step "program: $(grep -o 'End of startup status: [A-Z]*' $O/program.log | tail -1)"
make -C hw/xilinx ddr3_test > $O/ddr3_test.log 2>&1
step "ddr3_test: $(grep -a 'RESULT' $O/ddr3_test.log | tail -1)"
pkill -x hw_server; sleep 3

(setsid make -C hw/xilinx openocd_run GDB_PORT=$P > $O/openocd.log 2>&1 &)
for i in $(seq 120); do grep -q "Listening on port $P" $O/openocd.log && break; sleep 1; done
step "openocd: $(grep -c "Listening on port $P" $O/openocd.log) listener(s) on $P"

make -s -C sw/SoC lib F_EXTENSION=$F > $O/lib.log 2>&1

# run <name> <elf> <until> <timeout> <make dir> [make args]: GDB loads and runs it, UART logged
run() {
    local name=$1 elf=$2 until=$3 to=$4 dir=$5; shift 5
    python3 sw/host/uart_log.py --out $O/$name.log --until "$until" --timeout $to 2> $O/$name.uart.err &
    local ul=$!
    sleep 1
    if [ $dir = - ]; then
        (cd hw/xilinx && timeout $to make gdb_run EXAMPLE=$name ELF_PATH=$elf GDB_PORT=$P) > $O/$name.gdb 2>&1
    else
        timeout $to make -C $dir run GDB_PORT=$P "$@" > $O/$name.gdb 2>&1
    fi
    wait $ul
}

for ex in hello_world ddr_memtest mem_lat; do
    make -C $EX/$ex clean all F_EXTENSION=$F > $O/$ex.build 2>&1
done
run hello_world $EX/hello_world/bin/hello_world.elf "Hello" 60 -
step "hello_world: $(grep -a -m1 Hello $O/hello_world.log) $(grep -o '_exit_wfi_[a-z]*' $O/hello_world.gdb | tail -1)"
run ddr_memtest $EX/ddr_memtest/bin/ddr_memtest.elf "DDR3 memtest PASS" 600 -
step "ddr_memtest: $(grep -a 'memtest PASS\|memtest FAIL' $O/ddr_memtest.log | tail -1)"
run mem_lat $EX/mem_lat/bin/mem_lat.elf "RESULT:" 300 -
step "mem_lat: $(grep -a 'RESULT' $O/mem_lat.log | tail -1)"

if ! skip bench; then
    make -C $EX/ae_bench clean > /dev/null 2>&1
    for w in bram ddr; do
        for v in onnx_fp32:float tvm_bw8a8:float tvm_bw8a8:int tvm_bw4a8:float tvm_bw4a8:int; do
            m=${v%:*}; io=${v#*:}
            n=ae_bench_${m}_${io}_${w}
            make -C $EX/ae_bench MODEL=$m IO=$io WEIGHTS=$w CORE=$CORE > $O/$n.build 2>&1
            run $n - "RESULT:" 600 $EX/ae_bench MODEL=$m IO=$io WEIGHTS=$w CORE=$CORE
            step "$n: $(grep -a 'RESULT' $O/$n.log | tail -1); $(grep -a 'BENCH8' $O/$n.log | tail -1 | cut -c1-160)"
        done
    done
fi

if ! skip ride; then
    mkdir -p $O/ride_hop104_bram
    UART_SCREEN= GDB_PORT=$P HOP=104 sw/host/core_bench_one.sh $CORE $O/ride_hop104_bram/$CORE > $O/ride_hop104_bram.out 2>&1
    mkdir -p $O/ride_hop104_ddr $O/ride_hop10_bram
    [ $F = Y ] && H10=onnx_fp32 || H10=tvm_bw8a8-int
    UART_SCREEN= GDB_PORT=$P HOP=104 WEIGHTS=ddr sw/host/core_bench_one.sh $CORE $O/ride_hop104_ddr/$CORE > $O/ride_hop104_ddr.out 2>&1
    UART_SCREEN= GDB_PORT=$P HOP=10 sw/host/core_bench_one.sh $CORE $O/ride_hop10_bram/$CORE $H10 > $O/ride_hop10_bram.out 2>&1
    for d in ride_hop104_bram ride_hop104_ddr ride_hop10_bram; do
        for f in $O/$d/$CORE/*.log; do
            case $f in *.gdb.log|*.uart*|*/lib_build.log) continue ;; esac
            step "$d $(basename $f .log): $(grep -a 'RESULT' $f | tail -1)"
        done
    done
    python3 sw/host/core_bench_report.py $O/ride_hop104_bram/$CORE --clock $CORE=$MHZ --csv $O/ride_hop104_bram.csv \
        > $O/ride_report.md 2>&1
fi
pkill -x openocd
# Back to the default config and library
source settings.sh embedded nexys_a7_100t >/dev/null
make config > /dev/null 2>&1 && make -s -C sw/SoC lib F_EXTENSION=Y > /dev/null 2>&1
step "done"
echo done > $O/DONE
