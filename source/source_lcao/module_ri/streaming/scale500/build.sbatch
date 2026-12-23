#!/bin/bash
#SBATCH -A abacus-group
#SBATCH -p 16V100
#SBATCH --qos=flood-gpu
#SBATCH --gpus-per-node=4
#SBATCH --ntasks=4
#SBATCH --time=01:20:00
#SBATCH -o logs/build-%j.log
set -e
source env.sh
export CMAKE_PREFIX_PATH=$PWD/prefix:$MP:$NCCL:$CMAKE_PREFIX_PATH
cmake -S src -B build -DCMAKE_CUDA_ARCHITECTURES=70 -DUSE_CUDA=ON \
    -DENABLE_LIBRI=ON -DENABLE_LIBRI_GPU=ON -DENABLE_ELPA=OFF -DENABLE_JSON=OFF \
    -DENABLE_LIBXC=ON -DENABLE_LIBXC_CUDA=OFF \
    -DLIBRI_DIR="$PWD/LibRI-gpu" -DLIBCOMM_DIR="$PWD/LibComm" \
    -DENABLE_CUSOLVERMP=ON -DENABLE_CUBLASMP=ON
nvcc -arch=sm_70 -O3 -shared -Xcompiler -fPIC src/source/source_lcao/module_ri/streaming/fine.cu -lcublas -o "build/fine-$SLURM_JOB_ID.so"
cmake --build build -j${BUILD_JOBS:-25}
build/abacus_std_gpu --version
