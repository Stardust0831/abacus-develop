#!/bin/bash
#SBATCH -A abacus-group
#SBATCH -p 16V100
#SBATCH --qos=flood-1o2gpu
#SBATCH --gpus-per-node=2
#SBATCH --ntasks=2
#SBATCH --time=00:55:00
set -e
source /etc/profile
module load abacus/3.11.0-beta15-auto cmake/3.31.6
export TMPDIR=$PWD/tmp
g++ -O2 source/source_lcao/module_ri/streaming/test_becke.cpp -o test_becke
./test_becke
nvcc -arch=sm_70 -O3 -shared -Xcompiler -fPIC source/source_lcao/module_ri/streaming/fine.cu -lcublas -o check_fine.so
export CMAKE_PREFIX_PATH=$PWD/prefix:$CMAKE_PREFIX_PATH
nvcc -arch=sm_70 -Isource source/source_lcao/module_ri/streaming/test_gpu.cpp -lcublas -lcusolver -o test_gpu
./test_gpu
cmake --build build -j8
