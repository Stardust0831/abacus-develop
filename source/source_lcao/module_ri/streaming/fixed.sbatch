#!/bin/bash
#SBATCH -A abacus-group
#SBATCH -p 16V100
#SBATCH --qos=flood-1o2gpu
#SBATCH --gpus-per-node=1
#SBATCH --ntasks=1
#SBATCH --time=00:17:00
set -e
d=source/source_lcao/module_ri/streaming
bash "$d/build.sbatch"
source /etc/profile
module load abacus/3.11.0-beta15-auto
export TMPDIR=$PWD/tmp OMP_NUM_THREADS=7 OPENBLAS_NUM_THREADS=1
export LD_LIBRARY_PATH=$PWD/prefix/lib:$LD_LIBRARY_PATH
export RIRS_FIXED=1 RIRS_RAW=II RIRS_LIB=$PWD/fixed.so
nvcc -arch=sm_70 -O3 -shared -Xcompiler -fPIC "$d/fine.cu" -lcublas -o "$RIRS_LIB"
exe=$PWD/build/abacus_std_gpu
cp -r cases/BaTiO3-40 "$SLURM_JOB_ID-fixed"
cd "$SLURM_JOB_ID-fixed"
if [[ -n ${RIRS_FACTORS:-} ]]; then
    export RIRS_FACTORS="$PWD/../3851724-fixed"
fi
mpirun -np 1 --bind-to none "$exe" > stdout
