# Description:
#   The autoencoder over whole rides in fp32, fp16 (Xf16) and bf16 (Xf16alt),
#   checked bit-exactly against sw/host/ae_float_ref.c.

################
# Program Name #
################

# Get program name from directory name
PROGRAM_NAME = $(shell basename $$PWD)

#############
# Toolchain #
#############

# Optimised like the Stage 1 baseline. No FP contraction: the kernels state
# every fused multiply-add explicitly, as the host reference does.
DFLAG = -O2 -g -ffp-contract=off

# _Float16 arithmetic (the CV32E40P decodes Zfh's encoding as Xf16)
ZFH_EXTENSION = Y

#####################
# Paths and Folders #
#####################

SRC_DIR     = src
OBJ_DIR     = obj
INC_DIR     = inc
STARTUP_DIR = $(SW_SOC_ROOT)/common
LIB_DIR	    = $(SW_SOC_ROOT)/lib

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

# The network stays in BRAM (fp32 weights 5.9 KB, plus the fp16/bf16 copies
# made at start-up); the ride and the reference scores are loaded into DDR.
RIDE_BASE ?= 0x10100000
REF_BASE  ?= 0x10400000
CFLAGS    += -DRIDE_BASE=$(RIDE_BASE)u -DREF_BASE=$(REF_BASE)u

# extract_features() needs libgcc's 64-bit integer helpers (see ae_ride)
LIBGCC   := $(shell $(CC) -march=$(ARCH) -mabi=$(ABI) -print-libgcc-file-name)
LDFLAGS  += $(LIBGCC)

###########
# Targets #
###########

include $(SW_ROOT)/SoC/common/Makefile

# Expected scores from the host reference, for the ride blob of ae_ride:
#   make ref HOP=104
HOP      ?= 104
RIDE_BIN ?= ../ae_ride/ride_hop$(HOP).bin
REF_BIN  ?= ae_float_ref_hop$(HOP).bin
HOST_CC  ?= gcc
REF_TOOL  = $(OBJ_DIR)/ae_float_ref
$(REF_TOOL): $(SW_ROOT)/host/ae_float_ref.c
	@mkdir -p $(OBJ_DIR)
	$(HOST_CC) -O2 -mfma -frounding-math -ffp-contract=off -I../ae_common $< -o $@ -lm
$(REF_BIN): $(REF_TOOL) $(RIDE_BIN)
	$(REF_TOOL) $(RIDE_BIN) $@
ref: $(REF_BIN)

# Load the ELF, the ride and the reference over OpenOCD and run to the end:
#   make run HOP=104       (OpenOCD must be running: make -C hw/xilinx openocd_run)
GDB_PORT ?= 3004
run: bin/$(PROGRAM_NAME).elf $(REF_BIN)
	$(RV_PREFIX)gdb -q -batch bin/$(PROGRAM_NAME).elf \
		-ex 'set confirm off' \
		-ex 'target extended-remote :$(GDB_PORT)' \
		-ex 'load' \
		-ex 'restore $(RIDE_BIN) binary $(RIDE_BASE)' \
		-ex 'restore $(REF_BIN) binary $(REF_BASE)' \
		-ex 'b _exit_wfi_ok' \
		-ex 'b _exit_wfi_error' \
		-ex 'c'

.PHONY: ref run
