#!/bin/bash
#SBATCH -A abacus-group
#SBATCH -p 16V100
#SBATCH --qos=flood-gpu
#SBATCH --gpus-per-node=8
#SBATCH --ntasks=8
#SBATCH --time=00:06:00
#SBATCH -o logs/test-%j.log
set -e
source env.sh
cmake --build build -j8 --target rirs_fit_check
if [[ -n ${RIRS_FIT_135:-} ]]; then
    RIRS_STRIPE_SOLVE=1 mpirun -np "$SLURM_NTASKS" --map-by "$MAP_OPT" build/rirs_fit_check
fi
mpirun -np "$SLURM_NTASKS" --map-by "$MAP_OPT" build/rirs_fit_check
