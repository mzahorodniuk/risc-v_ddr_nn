#!/bin/bash
# Author: Stefano Mercogliano <stefano.mercogliano@unina.it>
# Description:
# This script downloads cv32e40p cv32e40p_v1.8.3 sources and flattens them into the rtl directory

RED='\033[1;31m'
GREEN='\033[1;32m'
YELLOW='\033[1;33m'
NC='\033[0m' # No Color
IP_NAME=$( basename $(dirname $( realpath ${BASH_SOURCE[0]} ) ))

# Create rtl dir
mkdir rtl

# clone repo (Release v1.8.3 Jul 15 2024)
GIT_URL=https://github.com/openhwgroup/cv32e40p.git
GIT_TAG=cv32e40p_v1.8.3
CLONE_DIR=cv32e40p
printf "${YELLOW}[FETCH_SOURCES $IP_NAME] Cloning source repository${NC}\n"
git clone ${GIT_URL} -b ${GIT_TAG} --depth 1 ${CLONE_DIR}
cd ${CLONE_DIR};

# Download Bender
BENDER_VERSION=0.29.1
printf "${YELLOW}[FETCH_SOURCES $IP_NAME] Download Bender ${BENDER_VERSION}${NC}\n"
curl --proto '=https' --tlsv1.2 https://pulp-platform.github.io/bender/init -sSf | sh	-s -- ${BENDER_VERSION}

# Download dependencies (specify Target RTL and FPGA)
printf "${YELLOW}[FETCH_SOURCES $IP_NAME] Resolve dependencies with Bender${NC}\n"
# Inject pre-solved conflicts
# - package `riscv` requires `^0.1.1`
# - package `common_cells` requires `^0.2.11`
cp ../assets/cv32e40_Bender.lock Bender.lock
# Checkout
./bender checkout
BENDER_TARGETS="-t xilinx -t fpga"
./bender script flist ${BENDER_TARGETS} > rtl.flist
./bender script flist > rtl.flist
cp cv32e40p_fpu_manifest.flist ../local.flist

# Process remote.flist (just save the .bender files)
printf "${YELLOW}[FETCH_SOURCES $IP_NAME] Create final rtl file list${NC}\n"
grep .bender ../remote.flist > ../rtl.flist

# Process local.flist
cd rtl;
DIR=$(pwd)
cd ../..;
grep -v '^/' local.flist > local_tmp.flist
grep -v '^+' local_tmp.flist > local_tmp_2.flist
sed 's/${DESIGN_RTL_DIR}/DESIGN_RTL_DIR/g' local_tmp_2.flist > local_tmp_3.flist
sed -i "s|DESIGN_RTL_DIR|$DIR|" local_tmp_3.flist
cat local_tmp_3.flist >> rtl.flist

# Copy all RTL files into rtl dir
printf "${YELLOW}[FETCH_SOURCES $IP_NAME] Copy all sources into rtl${NC}\n" s
for rtl_file in $(cat rtl.flist) ; do
    cp $rtl_file rtl
done;

# Swap the sim-only clock gate (forbidden for synthesis by its own header)
# for an FPGA pass-through
printf "${YELLOW}[FETCH_SOURCES $IP_NAME] Swap in the FPGA clock gate${NC}\n"
rm -f rtl/cv32e40p_sim_clock_gate.sv
cp assets/cv32e40p_fpga_clock_gate.sv rtl/

# Enable FP16 (Xf16) and BF16 (Xf16alt) next to FP32. The T-Head divider in
# FPnew is FP32-only ($fatal otherwise), so switch to the PULP iterative
# divider and add its sources, which the upstream flist leaves out
printf "${YELLOW}[FETCH_SOURCES $IP_NAME] Enable FP16 and BF16 with the PULP divider${NC}\n"
cp ${CLONE_DIR}/rtl/vendor/pulp_platform_fpnew/src/fpnew_divsqrt_multi.sv rtl/
for mvp_file in defs_div_sqrt_mvp control_mvp div_sqrt_top_mvp iteration_div_sqrt_mvp \
                norm_div_sqrt_mvp nrbd_nrsc_mvp preprocess_mvp ; do
    cp ${CLONE_DIR}/.bender/git/checkouts/fpu_div_sqrt_mvp-*/hdl/${mvp_file}.sv rtl/
done;
# FPnew includes "common_cells/registers.svh": flatten it into rtl like the
# other units do
cp ${CLONE_DIR}/rtl/vendor/pulp_platform_common_cells/include/common_cells/registers.svh rtl/
sed -i 's#`include "common_cells/registers.svh"#`include "registers.svh"#' rtl/fpnew_*.sv
sed -i 's/parameter bit C_XF16 = 1.b0;/parameter bit C_XF16 = 1'"'"'b1;/'       rtl/cv32e40p_pkg.sv
sed -i 's/parameter bit C_XF16ALT = 1.b0;/parameter bit C_XF16ALT = 1'"'"'b1;/' rtl/cv32e40p_pkg.sv
sed -i 's/\.PulpDivsqrt   (1.b0)/.PulpDivsqrt   (1'"'"'b1)/'                    rtl/cv32e40p_fp_wrapper.sv
# Decoder bug in the Xf16alt path: for BF16 sgnj, min/max and compare the
# decoder passed rm[2] on to FPnew. Clear rm[2] for every format
perl -0pi -e 's/(fpu_src_fmt_o = cv32e40p_fpu_pkg::FP16ALT;\n\s*end) else begin\n(\s*fp_rnd_mode_o = \{1.b0, instr_rdata_i\[13:12\]\};)\n\s*end/$1\n$2/g' \
    rtl/cv32e40p_decoder.sv
# FPU pipeline registers (FPU_ADDMUL_LAT / FPU_OTHERS_LAT > 0) go into the
# operation (DISTRIBUTED) instead of after its whole combinational path
# (AFTER). With latency 0 nothing changes
sed -i 's/PipeConfig: fpnew_pkg::AFTER}/PipeConfig: fpnew_pkg::DISTRIBUTED}/'      rtl/cv32e40p_fp_wrapper.sv
if ! grep -q "parameter bit C_XF16 = 1'b1;"    rtl/cv32e40p_pkg.sv ||
   ! grep -q "parameter bit C_XF16ALT = 1'b1;" rtl/cv32e40p_pkg.sv ||
   ! grep -q "\.PulpDivsqrt   (1'b1)"         rtl/cv32e40p_fp_wrapper.sv ||
   ! grep -q "PipeConfig: fpnew_pkg::DISTRIBUTED}" rtl/cv32e40p_fp_wrapper.sv ||
   grep -q "end else begin" <(grep -A1 "FP16ALT;$" rtl/cv32e40p_decoder.sv) ||
   [ ! -f rtl/div_sqrt_top_mvp.sv ] ; then
    printf "${RED}[FETCH_SOURCES $IP_NAME] FPU patch did not apply${NC}\n"
    return 1
fi

# Info
printf "${GREEN}[FETCH_SOURCES $IP_NAME] Completed${NC}\n"
