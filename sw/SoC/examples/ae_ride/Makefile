# Description:
#   The autoencoder over whole rides in DDR: every window of the ride blob,
#   per-ride mean score, whether faulty rides still score above healthy ones,
#   and one BENCH line for sw/host/core_bench_collect.py (see src/main.c).
#
#     make [MODEL=onnx_fp32|tvm_bw8a8|tvm_bw4a8] [IO=float|int] [WEIGHTS=bram|ddr] [CORE=...]
#                                   -> bin/ae_ride_<MODEL>[-int]_<WEIGHTS>.elf
#     make blob HOP=104             ride_hop104.bin from the dataset (reference venv)
#     make run HOP=104 [flags] [GDB_PORT=3004]
#                                   GDB loads the ELF and the blob, runs to _exit_wfi_*
#                                   (OpenOCD must already listen on GDB_PORT)
#     make gen MODEL=...            regenerate the model files
#
#   Flags: ../ae_common/ae_model.mk.

include $(CURDIR)/../ae_common/ae_model.mk

DFLAG = -O2 -g

SRC_DIR     = src
INC_DIR     = inc
STARTUP_DIR = $(SW_SOC_ROOT)/common
LIB_DIR     = $(SW_SOC_ROOT)/lib

LIB_OBJ_TINYIO  = $(LIB_DIR)/tinyio/lib/tinyio.a
LIB_INC_TINYIO  = -I$(LIB_DIR)/tinyio/inc
LIB_OBJ_SIMPLYV = $(LIB_DIR)/simplyv/lib/libsimplyv.a
LIB_INC_SIMPLYV = -I$(LIB_DIR)/simplyv/inc
LIB_OBJ_LIST    = $(LIB_OBJ_TINYIO) $(LIB_OBJ_SIMPLYV)
LIB_INC_LIST    = $(LIB_INC_TINYIO) $(LIB_INC_SIMPLYV) $(AE_INC)

include $(SW_ROOT)/SoC/common/config.mk

# The ride blob in DDR, loaded by GDB; above the model's constants (WEIGHTS=ddr)
RIDE_BASE ?= 0x10100000
CFLAGS  += $(AE_CFLAGS) -DRIDE_BASE=$(RIDE_BASE)u
LDFLAGS += $(AE_LDFLAGS)
OBJCOPY += $(AE_OBJCOPY)

include $(SW_ROOT)/SoC/common/Makefile

HOP      ?= 104
REF_ROOT ?= $(HOME)/maintenance_prediction
RIDE_BIN ?= ride_hop$(HOP).bin

$(RIDE_BIN):
	$(REF_ROOT)/.venv/bin/python $(SW_ROOT)/host/ae_ride.py --hop $(HOP) --ref $(REF_ROOT) --out $@
blob: $(RIDE_BIN)

GDB_PORT ?= 3004
run: bin/$(PROGRAM_NAME).elf $(RIDE_BIN)
	$(RV_PREFIX)gdb -q -batch bin/$(PROGRAM_NAME).elf \
		-ex 'set confirm off' \
		-ex 'target extended-remote :$(GDB_PORT)' \
		-ex 'load' \
		-ex 'restore $(RIDE_BIN) binary $(RIDE_BASE)' \
		-ex 'b _exit_wfi_ok' \
		-ex 'b _exit_wfi_error' \
		-ex 'c'

.PHONY: blob run
