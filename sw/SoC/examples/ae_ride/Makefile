# Author: Stefano Mercogliano <stefano.mercogliano@unina.it>
# Author: Salvatore Santoro <sal.santoro@studenti.unina.it>
# Description:
#   This Makefile defines the project name and paths for the common Makefile.
#   Optionally, a user can define additional targets here.

################
# Program Name #
################

# Get program name from directory name
PROGRAM_NAME = $(shell basename $$PWD)

#############
# Toolchain #
#############

# Override the default -O0. The Stage 1 cycle baseline is only meaningful for
# optimised code; -O0 inflates the integer kernel several-fold.
DFLAG = -O2 -g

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

# Where the network lives: WEIGHTS=ddr (default) links it into DDR3 (see
# ../ae_common/ae_ddr.ld), WEIGHTS=bram leaves it in BRAM. The ride is in DDR3
# either way. Run `make clean` when switching.
WEIGHTS ?= ddr
ifeq ($(WEIGHTS),ddr)
# -fdata-sections gives every array its own .rodata.<name> input section,
# which ae_ddr.ld picks by name
CFLAGS  += -fdata-sections -DAE_WEIGHTS_IN_DDR=1
LDFLAGS += -T$(CURDIR)/../ae_common/ae_ddr.ld
# The .bin is a flat image from address 0: with .ddr at 0x1000_0000 it would be
# 256 MiB. Leave .ddr out of it; GDB loads the ELF, which does contain it.
OBJCOPY += -R .ddr
else ifneq ($(WEIGHTS),bram)
$(error WEIGHTS must be ddr or bram)
endif

# Ride blob in DDR3, loaded by GDB (see `run`). It must not overlap .ddr (the
# network, ~4 KB at 0x1000_0000).
RIDE_BASE ?= 0x10100000
CFLAGS    += -DRIDE_BASE=$(RIDE_BASE)u

# Integer-only, but 64-bit accumulators need libgcc's __muldi3 / __divdi3.
# Those are ordinary integer helpers, not soft-float. The shared LDFLAGS pass
# -nostdlib, which excludes libgcc, so add it back for the correct multilib.
LIBGCC   := $(shell $(CC) -march=$(ARCH) -mabi=$(ABI) -print-libgcc-file-name)
LDFLAGS  += $(LIBGCC)

###########
# Targets #
###########

include $(SW_ROOT)/SoC/common/Makefile

# Build the ride blob with the Python reference (needs its venv with torch):
#   make blob HOP=10
HOP      ?= 10
REF_ROOT ?= $(HOME)/maintenance_prediction
RIDE_BIN ?= ride_hop$(HOP).bin
blob:
	$(REF_ROOT)/.venv/bin/python $(SW_ROOT)/host/ae_ride_export.py --hop $(HOP) --ref $(REF_ROOT) --out $(RIDE_BIN)

# Load the ELF and the ride blob over OpenOCD and run to the end:
#   make run HOP=10        (OpenOCD must be running: make -C hw/xilinx openocd_run)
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

.PHONY: blob run
