# Description:
#   The fp32 baseline of the autoencoder: the trained PyTorch model exported to
#   ONNX and turned into C by emx-onnx-cgen, over ae_ride's ride blob. gen/ is
#   written by ~/maintenance_prediction/scripts/export_onnx.py (target `gen`).
#   CORE selects the ISA (see below); sw/host/core_bench.sh runs it on one core.

FORMAT  ?= fp32
FORMATS  = fp32

################
# Program Name #
################

PROGRAM_NAME = $(shell basename $$PWD)

#############
# Toolchain #
#############

DFLAG = -O2 -g

# Target core (sw/host/core_bench.sh): sets the ISA the program is built for.
# The shared libraries must be built for the same one:
#   make -C sw/SoC lib F_EXTENSION=<Y for the cores with an FPU, N otherwise>
#     cv32e40p_fpu  CV32E40P with FPU: F, and Zfh through Xf16
#     cv32e40p_int  CV32E40P without FPU
#     ibex          Ibex
#     mbv32         MicroBlaze-V RV32 without FPU
#     mbv32_fpu     MicroBlaze-V RV32 with FPU: F only
CORE  ?= cv32e40p_fpu
CORES  = cv32e40p_fpu cv32e40p_int ibex mbv32 mbv32_fpu
ifeq ($(filter $(CORE),$(CORES)),)
$(error CORE must be one of: $(CORES))
endif
F_EXTENSION = $(if $(filter $(CORE),cv32e40p_fpu mbv32_fpu),Y,N)

# The CV32E40P with FPU also decodes Zfh (Xf16); fp32 does not use it, but the
# measured builds had it in -march
ZFH_EXTENSION = $(if $(filter $(CORE),cv32e40p_fpu),Y,N)

#####################
# Paths and Folders #
#####################

SRC_DIR     = src
GEN_DIR     = gen
OBJ_DIR     = obj
INC_DIR     = inc
STARTUP_DIR = $(SW_SOC_ROOT)/common
LIB_DIR	    = $(SW_SOC_ROOT)/lib

SRCS = $(wildcard $(SRC_DIR)/*.c) $(GEN_DIR)/ae_model_$(FORMAT).c

#############
# Libraries #
#############

LIB_OBJ_TINYIO    = $(LIB_DIR)/tinyio/lib/tinyio.a
LIB_INC_TINYIO    = -I$(LIB_DIR)/tinyio/inc

LIB_OBJ_SIMPLYV  = $(LIB_DIR)/simplyv/lib/libsimplyv.a
LIB_INC_SIMPLYV   = -I$(LIB_DIR)/simplyv/inc

LIB_OBJ_LIST     = $(LIB_OBJ_TINYIO) $(LIB_OBJ_SIMPLYV)
LIB_INC_LIST     = $(LIB_INC_TINYIO) $(LIB_INC_SIMPLYV)

#############
# Toolchain #
#############

include $(SW_ROOT)/SoC/common/config.mk

# Where the code runs from, recorded in the BENCH line. Every format fits BRAM
# on every core so far, so there is no ddr variant yet.
CODE ?= bram

RIDE_BASE ?= 0x10100000
CFLAGS    += -DRIDE_BASE=$(RIDE_BASE)u -DAE_MODEL=ae_model_$(FORMAT)
CFLAGS    += -DAE_CORE=\"$(CORE)\" -DAE_FORMAT=\"$(FORMAT)\" -DAE_CODE=\"$(CODE)\"

ifeq ($(filter $(FORMAT),$(FORMATS)),)
$(error FORMAT must be one of: $(FORMATS))
endif

# Without F, float arithmetic comes from libgcc; the shared LDFLAGS pass
# -nostdlib, so add it back for the correct multilib
LIBGCC   := $(shell $(CC) -march=$(ARCH) -mabi=$(ABI) -print-libgcc-file-name)
LDFLAGS  += $(LIBGCC)

###########
# Targets #
###########

include $(SW_ROOT)/SoC/common/Makefile

$(OBJ_DIR)/%.o: $(GEN_DIR)/%.c
	$(MKDIR)
	$(CC) -o $@ $^ $(CFLAGS)

# Regenerate gen/ from the trained model (needs the reference venv).
REF_ROOT ?= $(HOME)/maintenance_prediction
# The host accuracy table it prints goes to gen/host_accuracy.txt
# (read by sw/host/core_bench_collect.py).
gen:
	cd $(REF_ROOT) && .venv/bin/python -c "from scripts.export_onnx import export_onnx; export_onnx('$(CURDIR)/$(GEN_DIR)')" \
		> $(CURDIR)/$(GEN_DIR)/host_accuracy.raw
	sed -n '/^format/,/^(healthy/p' $(GEN_DIR)/host_accuracy.raw > $(GEN_DIR)/host_accuracy.txt
	rm $(GEN_DIR)/host_accuracy.raw
	cat $(GEN_DIR)/host_accuracy.txt

# Load the ELF and ae_ride's ride blob over OpenOCD and run to the end:
#   make run HOP=104       (OpenOCD must be running: make -C hw/xilinx openocd_run)
HOP      ?= 104
RIDE_BIN ?= ../ae_ride/ride_hop$(HOP).bin
GDB_PORT ?= 3004
run: bin/$(PROGRAM_NAME).elf
	$(RV_PREFIX)gdb -q -batch bin/$(PROGRAM_NAME).elf \
		-ex 'set confirm off' \
		-ex 'target extended-remote :$(GDB_PORT)' \
		-ex 'load' \
		-ex 'restore $(RIDE_BIN) binary $(RIDE_BASE)' \
		-ex 'b _exit_wfi_ok' \
		-ex 'b _exit_wfi_error' \
		-ex 'c'

.PHONY: gen run
