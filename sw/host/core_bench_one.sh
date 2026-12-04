#!/usr/bin/env bash
# Description: Build and run sw/SoC/examples/ae_ride for every model on one core,
#              keep each UART log.
#
# Usage:
#   sw/host/core_bench_one.sh <core> <outdir> [<program> ...]
#
#   <core>     a CORE of ae_model.mk
#   <program>  onnx_fp32 | tvm_bw8a8 | tvm_bw8a8-int | tvm_bw4a8 | tvm_bw4a8-int
#              (default: all; name = MODEL, "-int" = IO=int)
#
# Env:    BUILD_ONLY=1, GDB_PORT, HOP (104), UART_SCREEN (nexys), RUN_TIMEOUT (2700 s),
#         WEIGHTS (bram | ddr: the model's constants in DDR)
# Output: <outdir>/<program>.log, <program>.gdb.log, sizes.csv
# Needs:  the board's debugger already running.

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
WEIGHTS=${WEIGHTS:-bram}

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

log() { echo "[core_bench_one $(date +%H:%M:%S)] $*"; }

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
    local objs
    objs=$(ls "$1"/*.o | grep -v '/main.o$')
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

# make arguments of a program: <export>_<format>, <format>-int = IO=int
prog_args() {
    case $1 in
        *-int) echo "MODEL=${1%-int} IO=int WEIGHTS=$WEIGHTS" ;;
        *)     echo "MODEL=$1 WEIGHTS=$WEIGHTS" ;;
    esac
}
# its variant: ELF bin/ae_ride_<variant>.elf, objects obj/<variant>/
variant_of() { echo "${1}_$WEIGHTS"; }

run_one() {
    local p=$1 base=$OUT/$1
    local uart_args=(--out "$base.log" --until "RESULT:" --timeout "$RUN_TIMEOUT")
    if [ -n "$UART_SCREEN" ]; then uart_args+=(--screen "$UART_SCREEN"); fi

    # hw_server's GDB stub only takes a connection while the hart is halted
    case $CORE in
        mbv32*) xsdb "$ROOT/sw/host/core_bench_mbv_halt.tcl" > "$base.xsdb.log" 2>&1 ;;
    esac

    python3 "$ROOT/sw/host/uart_log.py" "${uart_args[@]}" 2> "$base.uart.err" &
    local uart_pid=$!
    sleep 1
    timeout "$RUN_TIMEOUT" make -C "$EX/ae_ride" run CORE=$CORE $(prog_args $p) HOP=$HOP GDB_PORT=$GDB_PORT \
        > "$base.gdb.log" 2>&1
    # Let the last lines arrive, then stop the logger if it has not seen RESULT
    for _ in $(seq 20); do kill -0 $uart_pid 2>/dev/null || break; sleep 0.5; done
    kill $uart_pid 2>/dev/null; wait $uart_pid 2>/dev/null
    rm -f "$base.log.screen" "$base.uart.err" "$base.xsdb.log"
    grep -q 'Breakpoint .*_exit_wfi_\(ok\|error\)' "$base.gdb.log"
}

status=0
for p in $PROGS; do
    exp=${p%%_*}; fmt=${p#*_}; v=$(variant_of $p)
    log "$CORE $p: build"
    make -s -C "$EX/ae_ride" clean > /dev/null
    if ! make -s -C "$EX/ae_ride" all CORE=$CORE $(prog_args $p) > "$OUT/${p}.build.log" 2>&1; then
        log "$CORE $p: BUILD FAILED (see ${p}.build.log)"
        status=1
        continue
    fi
    rm -f "$OUT/${p}.build.log"
    echo "$CORE,$exp,$fmt,$WEIGHTS,$(sizes_of "$EX/ae_ride/bin/ae_ride_$v.elf"),$(model_of "$EX/ae_ride/obj/$v")" >> "$SIZES"
    [ "$BUILD_ONLY" = 1 ] && continue

    ok=0
    for attempt in 1 2; do
        if ! wait_board; then
            log "board not available; stopping"
            exit 3
        fi
        log "$CORE $p: run (attempt $attempt)"
        if run_one $p; then ok=1; break; fi
        log "$CORE $p: GDB did not reach _exit_wfi_*"
    done
    if [ $ok = 1 ]; then
        log "$CORE $p: $(grep -h -o 'RESULT: [A-Z]*' "$OUT/$p.log" | tail -1)"
    else
        log "$CORE $p: FAIL (no exit after 2 attempts)"
        status=1
    fi
done
exit $status
