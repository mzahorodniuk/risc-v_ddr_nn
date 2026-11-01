# Description:
#   Model flags shared by ae_bench and ae_ride. Include before config.mk; after
#   it, add AE_CFLAGS, AE_LDFLAGS and AE_OBJCOPY to CFLAGS, LDFLAGS, OBJCOPY.
#
#   MODEL   = onnx_fp32 | tvm_bw8a8 | tvm_bw4a8     (default onnx_fp32)
#             onnx_fp32: PyTorch -> ONNX -> emx-onnx-cgen, fp32
#             tvm_*:     Brevitas QAT -> ONNX QDQ -> TVM, int8 / int4 weights
#   IO      = float | int    TVM only: int = no float per window (default float)
#   WEIGHTS = bram | ddr     where the model's constants are linked (default bram);
#                            code, stack and activations stay in BRAM
#   CORE    = cv32e40p_fpu | cv32e40p_int | ibex | mbv32 | mbv32_fpu
#             the ISA of the build (default cv32e40p_fpu). The libraries must be
#             built for it: make -C sw/SoC lib F_EXTENSION=<Y with an FPU, N otherwise>.
#             Run `make clean` when switching CORE.
#
#   Each MODEL / IO / WEIGHTS builds its own bin/<example>_<variant>.elf.
#   `make gen` regenerates the model files of MODEL (needs the reference venvs).

AE_COMMON := $(abspath $(dir $(lastword $(MAKEFILE_LIST))))

MODEL   ?= onnx_fp32
IO      ?= float
WEIGHTS ?= bram
CORE    ?= cv32e40p_fpu

ifeq ($(filter $(MODEL),onnx_fp32 tvm_bw8a8 tvm_bw4a8),)
$(error MODEL=$(MODEL): onnx_fp32, tvm_bw8a8 or tvm_bw4a8)
endif
ifeq ($(filter $(IO),float int),)
$(error IO=$(IO): float or int)
endif
ifeq ($(MODEL)$(IO),onnx_fp32int)
$(error IO=int is for the TVM models only)
endif
ifeq ($(filter $(WEIGHTS),bram ddr),)
$(error WEIGHTS=$(WEIGHTS): bram or ddr)
endif
ifeq ($(filter $(CORE),cv32e40p_fpu cv32e40p_int ibex mbv32 mbv32_fpu),)
$(error CORE=$(CORE): cv32e40p_fpu, cv32e40p_int, ibex, mbv32 or mbv32_fpu)
endif

F_EXTENSION   = $(if $(filter $(CORE),cv32e40p_fpu mbv32_fpu),Y,N)
# The CV32E40P with FPU also decodes Zfh (Xf16); unused here, but the measured
# builds had it in -march
ZFH_EXTENSION = $(if $(filter $(CORE),cv32e40p_fpu),Y,N)

# export and format, as in the BENCH line: onnx fp32, tvm bw8a8[-int], ...
AE_EXPORT = $(firstword $(subst _, ,$(MODEL)))
AE_FORMAT = $(lastword $(subst _, ,$(MODEL)))$(if $(filter int,$(IO)),-int)
VARIANT   = $(MODEL)$(if $(filter int,$(IO)),-int)_$(WEIGHTS)

ifeq ($(AE_EXPORT),onnx)
MODEL_DIR  = $(AE_COMMON)/models/onnx
MODEL_SRCS = $(MODEL_DIR)/ae_model_fp32.c
AE_INC     = -I$(AE_COMMON)
AE_DEFS    = -DAE_ONNX
else
MODEL_DIR  = $(AE_COMMON)/models/tvm/$(AE_FORMAT)
MODEL_SRCS = $(wildcard $(MODEL_DIR)/*.c)
AE_INC     = -I$(AE_COMMON) -I$(MODEL_DIR) -I$(AE_COMMON)/models/tvm/runtime_include
AE_DEFS    = -DAE_TVM $(if $(filter int,$(IO)),-DAE_INT_IO)
endif

PROGRAM_NAME = $(notdir $(CURDIR))_$(VARIANT)
OBJ_DIR      = obj/$(VARIANT)
SRCS         = $(wildcard src/*.c) $(MODEL_SRCS)

AE_CFLAGS  = $(AE_DEFS) -DAE_CORE=\"$(CORE)\" -DAE_EXPORT=\"$(AE_EXPORT)\" \
             -DAE_FORMAT=\"$(AE_FORMAT)\" -DAE_WEIGHTS=\"$(WEIGHTS)\"
# The startup code does not zero .bss: zero-initialised globals (TVM's static
# workspace among them) go to .data instead, which GDB loads
AE_CFLAGS += -fno-zero-initialized-in-bss

# The generated code may call libm and libgcc (soft-float, 64-bit multiply and
# shifts); the shared LDFLAGS pass -nostdlib, so add both back for the multilib
AE_LDFLAGS = $(shell $(CC) -march=$(ARCH) -mabi=$(ABI) -print-file-name=libm.a) \
             $(shell $(CC) -march=$(ARCH) -mabi=$(ABI) -print-libgcc-file-name)
AE_OBJCOPY =
ifeq ($(WEIGHTS),ddr)
# The model's read-only data into DDR (ae_model_ddr.ld, picked by object name)
AE_LDFLAGS += -T$(AE_COMMON)/ae_model_ddr.ld
# The .bin is a flat image from address 0: with .ddr at 0x1000_0000 it would be
# 256 MiB. Leave .ddr out of it; GDB loads the ELF, which does contain it.
AE_OBJCOPY = -R .ddr
endif

.DEFAULT_GOAL := all

$(OBJ_DIR)/%.o: $(MODEL_DIR)/%.c
	$(MKDIR)
	$(CC) -o $@ $^ $(LIB_INC_LIST) $(CFLAGS) -Wno-unused-variable

# Regenerate the model files from the trained model (~/maintenance_prediction).
# The accuracy table the export prints goes to models/<export>/host_accuracy.txt.
REF_ROOT ?= $(HOME)/maintenance_prediction
TVM_ENV  ?= $(HOME)/tvm-env
TVM_HOME ?= $(HOME)/tvm-0.16
GEN_OUT   = $(AE_COMMON)/models/$(AE_EXPORT)
gen:
ifeq ($(AE_EXPORT),onnx)
	cd $(REF_ROOT) && .venv/bin/python -c \
		"from scripts.cpu_fp32 import export_onnx; export_onnx('$(GEN_OUT)')" > $(GEN_OUT)/host_accuracy.raw
else
	cd $(REF_ROOT) && PYTHONPATH=$(TVM_HOME)/python:. $(TVM_ENV)/bin/python -c \
		"from scripts.cpu_tvm import export_tvm; export_tvm('$(GEN_OUT)')" > $(GEN_OUT)/host_accuracy.raw
endif
	sed -n '/^format/,/^(healthy/p' $(GEN_OUT)/host_accuracy.raw > $(GEN_OUT)/host_accuracy.txt
	rm $(GEN_OUT)/host_accuracy.raw
	cat $(GEN_OUT)/host_accuracy.txt

.PHONY: gen
