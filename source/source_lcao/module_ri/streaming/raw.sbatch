#!/bin/bash
#SBATCH -A abacus-group
#SBATCH -p 16V100
#SBATCH --qos=flood-1o2gpu
#SBATCH --gpus-per-node=1
#SBATCH --ntasks=1
#SBATCH --time=00:06:00
set -e
bash source/source_lcao/module_ri/streaming/build.sbatch
source /etc/profile
module load abacus/3.11.0-beta15-auto
export TMPDIR=$PWD/tmp OMP_NUM_THREADS=7 OPENBLAS_NUM_THREADS=1
export LD_LIBRARY_PATH=$PWD/prefix/lib:$LD_LIBRARY_PATH
export ABACUS_RAW_PROBE=1
if [[ -n ${RIRS_VCHECK:-} ]]; then
    export RIRS_LIB=$PWD/fine.so
    nvcc -arch=sm_70 -O3 -shared -Xcompiler -fPIC source/source_lcao/module_ri/streaming/fine.cu -lcublas -o "$RIRS_LIB"
fi
exe=$PWD/build/abacus_std_gpu
cp -r cases/BaTiO3-40 "$SLURM_JOB_ID-probe"
cd "$SLURM_JOB_ID-probe"
if [[ -n ${RIRS_EXTENT:-} ]]; then
    printf '\nexx_ccp_rmesh_times %s\n' "$RIRS_EXTENT" >> INPUT
fi
mpirun -np 1 --bind-to none "$exe" > stdout
