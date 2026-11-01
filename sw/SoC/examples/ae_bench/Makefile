# Description:
#   Cycle counts of the autoencoder on the 8 golden windows (BRAM), for one
#   model: features checked against the reference, the network cold (first
#   run) and warm, its instructions and CPI (see src/main.c). No ride blob.
#
#     make [MODEL=onnx_fp32|tvm_bw8a8|tvm_bw4a8] [IO=float|int] [WEIGHTS=bram|ddr] [CORE=...]
#                                   -> bin/ae_bench_<MODEL>[-int]_<WEIGHTS>.elf
#     make run [flags] [GDB_PORT=3004]
#                                   GDB loads and runs it to _exit_wfi_*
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

CFLAGS  += $(AE_CFLAGS)
LDFLAGS += $(AE_LDFLAGS)
OBJCOPY += $(AE_OBJCOPY)

include $(SW_ROOT)/SoC/common/Makefile

GDB_PORT ?= 3004
run: bin/$(PROGRAM_NAME).elf
	$(RV_PREFIX)gdb -q -batch bin/$(PROGRAM_NAME).elf \
		-ex 'set confirm off' \
		-ex 'target extended-remote :$(GDB_PORT)' \
		-ex 'load' \
		-ex 'b _exit_wfi_ok' \
		-ex 'b _exit_wfi_error' \
		-ex 'c'

.PHONY: run
