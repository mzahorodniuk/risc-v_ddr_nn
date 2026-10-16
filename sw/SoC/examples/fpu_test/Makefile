# Description:
#   Conformance test of the CV32E40P FPU in FP32, FP16 (Xf16) and BF16
#   (Xf16alt), against vectors from sw/host/gen_fp_vectors.py.

################
# Program Name #
################

# Get program name from directory name
PROGRAM_NAME = $(shell basename $$PWD)

#############
# Toolchain #
#############

DFLAG = -O2 -g

# fadd.h & co. (the CV32E40P decodes Zfh's encoding as Xf16)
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

# The vectors (~480 KB) go to DDR through the .ddr.* rule of ae_ddr.ld
LDFLAGS += -T$(CURDIR)/../ae_common/ae_ddr.ld
OBJCOPY += -R .ddr

###########
# Targets #
###########

include $(SW_ROOT)/SoC/common/Makefile

SEED   ?= 1
RANDOM ?= 24
$(INC_DIR)/fp_vectors.h: $(SW_ROOT)/host/gen_fp_vectors.py
	@mkdir -p $(INC_DIR)
	python3 -I $< --seed $(SEED) --random $(RANDOM) > $@

# order-only: the common rule compiles $^
$(OBJ_DIR)/main.o: | $(INC_DIR)/fp_vectors.h

clean: clean_vectors
clean_vectors:
	-$(RM) $(INC_DIR)/fp_vectors.h

# Load the ELF over OpenOCD and run to the end (OpenOCD must be running)
GDB_PORT ?= 3004
run: bin/$(PROGRAM_NAME).elf
	$(RV_PREFIX)gdb -q -batch bin/$(PROGRAM_NAME).elf \
		-ex 'set confirm off' \
		-ex 'target extended-remote :$(GDB_PORT)' \
		-ex 'load' \
		-ex 'b _exit_wfi_ok' \
		-ex 'b _exit_wfi_error' \
		-ex 'c'

.PHONY: run clean_vectors
