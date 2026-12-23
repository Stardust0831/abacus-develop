#!/bin/bash
#SBATCH -A abacus-group
#SBATCH -p 16V100
#SBATCH --qos=flood-gpu
#SBATCH --gpus-per-node=8
#SBATCH --ntasks=8
#SBATCH --time=00:35:00
set -e
source /etc/profile
source /opt/sai/runtime/mps_mapping.d/16V100.bash
module load abacus/3.11.0-beta15-auto
export LD_LIBRARY_PATH=$PWD/prefix/lib:$LD_LIBRARY_PATH
export TMPDIR=$PWD/tmp OMP_NUM_THREADS=7 OPENBLAS_NUM_THREADS=1
exe=$PWD/native
if [[ ${CHARGED:-0} == 1 ]]; then
    python3 -B source/source_lcao/module_ri/streaming/charged_input.py cases/BaTiO3-40-dist "$SLURM_JOB_ID-native" --breathing .09 --extent 1.5
else
    cp -r cases/BaTiO3-40-dist "$SLURM_JOB_ID-native"
    printf '\ncal_stress 1\nexx_hybrid_step 90\ntest_stress 1\n' >> "$SLURM_JOB_ID-native/INPUT"
fi
cd "$SLURM_JOB_ID-native"
mpirun -np "$SLURM_NTASKS" --map-by "$MAP_OPT" "$exe" > stdout
