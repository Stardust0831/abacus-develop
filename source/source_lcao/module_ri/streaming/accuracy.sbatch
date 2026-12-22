#!/bin/bash
#SBATCH -A abacus-group
#SBATCH -p 16V100
#SBATCH --qos=flood-gpu
#SBATCH --gpus-per-node=4
#SBATCH --ntasks=4
#SBATCH --time=00:15:00
set -e
source /etc/profile
module load conda/anaconda3
export TMPDIR=$PWD/tmp OPENBLAS_NUM_THREADS=1
export RIRS_ALPHA=$1 RIRS_LAMBDA=$2 METHOD=$3
python3 source/source_lcao/module_ri/streaming/optimize.py
