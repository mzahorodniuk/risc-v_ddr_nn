#!/usr/bin/env bash
# Description:
#   Build and run the fp32 baseline (ae_onnx) and the Brevitas -> ONNX -> TVM
#   models (ae_tvm) on one core and keep the UART of each run
#   (doc/FP32_VS_TVM.md).
#
#     sw/host/core_bench.sh <core> <outdir> [<export>_<format> ...]
#
#   <core> is one of the CORE values of the examples' Makefiles. Without a
#   list, every program runs (onnx_fp32, tvm_*). A format ending in -int
#   (tvm_bw8a8-int) is that model built with IO=int. Writes, per
#   program, <outdir>/<export>_<format>.log (UART, host time in ms per line)
#   and .gdb.log, and <outdir>/sizes.csv (one row per program built).
#
#   The shared libraries are rebuilt for the core's ISA first. The debugger
#   (OpenOCD, or hw_server for MicroBlaze-V) must already be running for the
#   board; if its GDB port is not listening, the run waits 10 minutes, up to
#   3 times, then the script stops with status 3. For MicroBlaze-V, XSDB
#   (sw/host/mbv_reset.tcl) halts the hart before each run.
#
#   Environment: BUILD_ONLY=1 builds and sizes without running; GDB_PORT
#   (default 3014 for OpenOCD, 3004 for hw_server); HOP (104); UART_SCREEN
#   (screen session holding the UART, default nexys; empty reads
#   $XILINX_UART_DEV directly); RUN_TIMEOUT (seconds per run, 2700).

set -u

CORE=${1:?core}
OUT=${2:?outdir}
shift 2

ROOT=$(cd "$(dirname "$0")/../.." && pwd)
EX=$ROOT/sw/SoC/examples
HOP=${HOP:-104}
UART_SCREEN=${UART_SCREEN-nexys}
RUN_TIMEOUT=${RUN_TIMEOUT:-2700}
BUILD_ONLY=${BUILD_ONLY:-0}

ONNX_FORMATS="fp32"
TVM_FORMATS="bw8a8 bw8a8-int bw4a8 bw4a8-int"

case $CORE in
    cv32e40p_fpu|mbv32_fpu) F=Y ;;
    cv32e40p_int|ibex|mbv32) F=N ;;
    *) echo "unknown core $CORE" >&2; exit 2 ;;
esac
case $CORE in
    mbv32*) GDB_PORT=${GDB_PORT:-3004} ;;
    *)      GDB_PORT=${GDB_PORT:-3014} ;;
esac

if [ $# -gt 0 ]; then
    PROGS="$*"
else
    PROGS=$(for f in $ONNX_FORMATS; do echo onnx_$f; done; for f in $TVM_FORMATS; do echo tvm_$f; done)
fi

mkdir -p "$OUT"
OUT=$(cd "$OUT" && pwd)
SIZES=$OUT/sizes.csv
[ -f "$SIZES" ] || echo "core,export,format,code,text,rodata,data,bss,ddr,bram_end,model_code,model_data" > "$SIZES"

log() { echo "[core_bench $(date +%H:%M:%S)] $*"; }

# Shared libraries for the core's ISA
make -s -C "$ROOT/sw/SoC" lib F_EXTENSION=$F > "$OUT/lib_build.log" 2>&1 || { log "lib build failed"; exit 1; }
want=$([ $F = Y ] && echo "single-float" || echo "soft-float")
if riscv32-unknown-elf-readelf -h "$ROOT/sw/SoC/lib/tinyio/lib/tinyio.a" "$ROOT/sw/SoC/lib/simplyv/lib/libsimplyv.a" \
        | grep 'Flags:' | grep -vq "$want"; then
    log "libraries are not all $want"; exit 1
fi

# Bytes of the alloc sections of an ELF, by name, and the end of what is in BRAM
sizes_of() {
    riscv32-unknown-elf-readelf -SW "$1" | sed 's/^ *\[ *[0-9]*\] *//' | awk '
        $7 ~ /A/ {
            addr = strtonum("0x" $3); size = strtonum("0x" $5); n = $1
            if (addr >= 0x10000000) ddr += size
            else {
                if (addr + size > end) end = addr + size
                if (n ~ /^\.(text|vector_table)/) text += size
                else if (n ~ /rodata/) ro += size
                else if (n ~ /data/) data += size
                else if (n ~ /bss/) bss += size
            }
        }
        END { printf "%d,%d,%d,%d,%d,%d", text, ro, data, bss, ddr, end }'
}

# Code and constant bytes of the model: the generated C
model_of() {
    local exp=$1 fmt=$2 dir=$3 objs
    case $exp in
        onnx) objs="$dir/obj/ae_model_$fmt.o" ;;
        tvm)  objs=$(ls "$dir"/obj/*.o | grep -v -e '/main.o$' -e '/startup.o$') ;;
    esac
    riscv32-unknown-elf-size -A $objs | awk '
        $1 ~ /^\.text/ { c += $2 } $1 ~ /^\.(s?rodata|s?data)/ { d += $2 }
        END { printf "%d,%d", c, d }'
}

# Is a GDB server listening on the port?
gdb_up() { ss -ltn "sport = :$GDB_PORT" | grep -q LISTEN; }

wait_board() {
    for i in 1 2 3; do
        gdb_up && return 0
        log "GDB port $GDB_PORT not listening; waiting 10 min ($i/3)"
        sleep 600
    done
    gdb_up
}

# make arguments for a format: <format>-int is <format> built with IO=int
fmt_args() {
    case $1 in
        *-int) echo "FORMAT=${1%-int} IO=int" ;;
        *)     echo "FORMAT=$1" ;;
    esac
}

run_one() {
    local exp=$1 fmt=$2 dir=$3 base=$OUT/${1}_$2
    local uart_args=(--out "$base.log" --until "RESULT:" --timeout "$RUN_TIMEOUT")
    if [ -n "$UART_SCREEN" ]; then uart_args+=(--screen "$UART_SCREEN"); fi

    # hw_server's GDB stub only takes a connection while the hart is halted
    case $CORE in
        mbv32*) xsdb "$ROOT/sw/host/mbv_reset.tcl" > "$base.xsdb.log" 2>&1 ;;
    esac

    python3 "$ROOT/sw/host/uart_log.py" "${uart_args[@]}" 2> "$base.uart.err" &
    local uart_pid=$!
    sleep 1
    timeout "$RUN_TIMEOUT" make -C "$dir" run CORE=$CORE $(fmt_args $fmt) HOP=$HOP GDB_PORT=$GDB_PORT \
        > "$base.gdb.log" 2>&1
    # Let the last lines arrive, then stop the logger if it has not seen RESULT
    for _ in $(seq 20); do kill -0 $uart_pid 2>/dev/null || break; sleep 0.5; done
    kill $uart_pid 2>/dev/null; wait $uart_pid 2>/dev/null
    rm -f "$base.log.screen" "$base.uart.err" "$base.xsdb.log"
    grep -q 'Breakpoint .*_exit_wfi_\(ok\|error\)' "$base.gdb.log"
}

status=0
for p in $PROGS; do
    exp=${p%%_*}; fmt=${p#*_}
    dir=$EX/ae_$exp
    log "$CORE $exp $fmt: build"
    make -s -C "$dir" clean > /dev/null
    if ! make -s -C "$dir" bin/ae_$exp.bin CORE=$CORE $(fmt_args $fmt) > "$OUT/${p}.build.log" 2>&1; then
        log "$CORE $exp $fmt: BUILD FAILED (see ${p}.build.log)"
        status=1
        continue
    fi
    rm -f "$OUT/${p}.build.log"
    echo "$CORE,$exp,$fmt,bram,$(sizes_of "$dir/bin/ae_$exp.elf"),$(model_of $exp $fmt "$dir")" >> "$SIZES"
    [ "$BUILD_ONLY" = 1 ] && continue

    ok=0
    for attempt in 1 2; do
        if ! wait_board; then
            log "board not available; stopping"
            exit 3
        fi
        log "$CORE $exp $fmt: run (attempt $attempt)"
        if run_one $exp $fmt "$dir"; then ok=1; break; fi
        log "$CORE $exp $fmt: GDB did not reach _exit_wfi_*"
    done
    if [ $ok = 1 ]; then
        log "$CORE $exp $fmt: $(grep -h -o 'RESULT: [A-Z]*' "$OUT/$p.log" | tail -1)"
    else
        log "$CORE $exp $fmt: FAIL (no exit after 2 attempts)"
        status=1
    fi
done
exit $status
