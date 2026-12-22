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
if [[ -n ${RIRS_NATIVE_D:-} ]]; then
    export RIRS_NATIVE_D=$PWD/3851724-fixed
    unset RIRS_FIXED RIRS_RAW
    for radius in 1.5 4.2; do
        folder="$SLURM_JOB_ID-native-$radius"
        cp -r cases/BaTiO3-40 "$folder"
        printf '\nexx_ccp_rmesh_times %s\n' "$radius" >> "$folder/INPUT"
        (cd "$folder" && mpirun -np 1 --bind-to none "$exe" > stdout)
    done
    exit
fi
cp -r cases/BaTiO3-40 "$SLURM_JOB_ID-fixed"
cd "$SLURM_JOB_ID-fixed"
if [[ -n ${RIRS_FACTORS:-} ]]; then
    export RIRS_FACTORS="$PWD/../3851724-fixed"
fi
mpirun -np 1 --bind-to none "$exe" > stdout
