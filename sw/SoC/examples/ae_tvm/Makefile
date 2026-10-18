# Description:
#   The autoencoder quantized with Brevitas (QAT), exported through QONNX to
#   ONNX QDQ and compiled by Apache TVM 0.16 to integer-only bare-metal C
#   (AOT executor, C runtime, no heap), over ae_ride's ride blob. gen/ is
#   written by ~/maintenance_prediction/scripts/export_tvm.py (target `gen`).
#   Pick the model with FORMAT (`make clean` when switching):
#     bw8a8  8-bit weights, 8-bit activations
#     bw4a8  4-bit weights, 8-bit activations
#   IO=int feeds the model integer features and scores its integer output: no
#   float per window. CORE selects the ISA (see below); sw/host/core_bench.sh
#   runs every model on one core.

FORMAT  ?= bw8a8
FORMATS  = bw8a8 bw4a8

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

#####################
# Paths and Folders #
#####################

SRC_DIR     = src
GEN_DIR     = gen
OBJ_DIR     = obj
INC_DIR     = inc
STARTUP_DIR = $(SW_SOC_ROOT)/common
LIB_DIR	    = $(SW_SOC_ROOT)/lib

# IO=int: the integer build of the model (graph cut at its quantize and
# dequantize), named <format>-int in gen/ and in the BENCH line
IO ?= float
ifeq ($(IO),int)
IO_DEFS = -DAE_INT_IO
endif
MODEL     = $(FORMAT)$(if $(filter int,$(IO)),-int)
MODEL_DIR = $(GEN_DIR)/$(MODEL)

SRCS = $(wildcard $(SRC_DIR)/*.c) $(wildcard $(MODEL_DIR)/*.c)
OBJS = $(addprefix $(OBJ_DIR)/,$(notdir $(SRCS:.c=.o)))

#############
# Libraries #
#############

LIB_OBJ_TINYIO    = $(LIB_DIR)/tinyio/lib/tinyio.a
LIB_INC_TINYIO    = -I$(LIB_DIR)/tinyio/inc

LIB_OBJ_SIMPLYV  = $(LIB_DIR)/simplyv/lib/libsimplyv.a
LIB_INC_SIMPLYV   = -I$(LIB_DIR)/simplyv/inc

LIB_OBJ_LIST     = $(LIB_OBJ_TINYIO) $(LIB_OBJ_SIMPLYV)
LIB_INC_LIST     = $(LIB_INC_TINYIO) $(LIB_INC_SIMPLYV) -I$(MODEL_DIR) -I$(GEN_DIR)/runtime_include

#############
# Toolchain #
#############

include $(SW_ROOT)/SoC/common/config.mk

ifeq ($(filter $(FORMAT),$(FORMATS)),)
$(error FORMAT must be one of: $(FORMATS))
endif

# Where the code runs from, recorded in the BENCH line
CODE ?= bram

RIDE_BASE ?= 0x10100000
CFLAGS    += -DRIDE_BASE=$(RIDE_BASE)u $(IO_DEFS)
CFLAGS    += -DAE_CORE=\"$(CORE)\" -DAE_FORMAT=\"$(MODEL)\" -DAE_CODE=\"$(CODE)\"
# The startup code does not zero .bss: zero-initialised globals (TVM's static
# workspace among them) go to .data instead, which GDB loads
CFLAGS    += -fno-zero-initialized-in-bss

# The generated code may call libm and libgcc (64-bit multiply and shifts of
# the integer requantization); the shared LDFLAGS pass -nostdlib, so add both
# back for the correct multilib.
LIBM     := $(shell $(CC) -march=$(ARCH) -mabi=$(ABI) -print-file-name=libm.a)
LIBGCC   := $(shell $(CC) -march=$(ARCH) -mabi=$(ABI) -print-libgcc-file-name)
LDFLAGS  += $(LIBM) $(LIBGCC)

###########
# Targets #
###########

include $(SW_ROOT)/SoC/common/Makefile

$(OBJ_DIR)/%.o: $(MODEL_DIR)/%.c
	$(MKDIR)
	$(CC) -o $@ $^ $(LIB_INC_LIST) $(CFLAGS) -Wno-unused-variable

# Regenerate gen/ from the trained model (needs the TVM 0.16 environment:
# ~/tvm-env and ~/tvm-0.16, see doc/TVM_PLAN.md). The accuracy table it
# prints goes to gen/host_accuracy.txt.
REF_ROOT ?= $(HOME)/maintenance_prediction
TVM_ENV  ?= $(HOME)/tvm-env
TVM_HOME ?= $(HOME)/tvm-0.16
gen:
	cd $(REF_ROOT) && PYTHONPATH=$(TVM_HOME)/python:. $(TVM_ENV)/bin/python -c \
		"from scripts.export_tvm import export_tvm; export_tvm('$(CURDIR)/$(GEN_DIR)')" \
		> $(CURDIR)/$(GEN_DIR)/host_accuracy.raw
	sed -n '/^format/,/^(healthy/p' $(GEN_DIR)/host_accuracy.raw > $(GEN_DIR)/host_accuracy.txt
	rm $(GEN_DIR)/host_accuracy.raw
	cat $(GEN_DIR)/host_accuracy.txt

# Load the ELF and ae_ride's ride blob over GDB and run to the end:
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
