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
d=src/source/source_lcao/module_ri/streaming
nvcc -arch=sm_70 -O3 -shared -Xcompiler -fPIC "$d/fine.cu" -lcublas -o "build/fine-$SLURM_JOB_ID.so"
cmake --build build -j8
build/abacus_std_gpu --version
