#!/bin/bash
#SBATCH -A abacus-group
#SBATCH -p 16V100
#SBATCH --qos=flood-1o2gpu
#SBATCH --gpus-per-node=2
#SBATCH --ntasks=2
#SBATCH --time=00:15:00
#SBATCH -o logs/build-%j.log
set -e
source env.sh
if [[ ${TRACE_KS_REBUILD:-0} == 1 ]]; then
    touch src/source/source_hsolver/{diag_lcao.cpp,diago_elpa_native.cpp,diago_cusolvermp.cpp,kernels/cuda/diag_cusolvermp.cu}
    touch src/source/source_lcao/module_ri/{exx_lri_interface.cpp,lri_cv.cpp,streaming/fine.cu}
fi
out=${KS_BUILD_DIR:-build}
cmake --build "$out" -j8 --target abacus_std_gpu
cmake --build "$out" -j8 --target rirs_quadrature rirs_sample_rows
"$out/source/source_lcao/module_ri/streaming/rirs_sample_rows"
printf 'row partition and assembly passed\n'
cp "$out/librirs_quadrature.so" "$out/fine-$SLURM_JOB_ID.so"
"$out/abacus_std_gpu" --version
