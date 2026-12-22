#!/bin/bash
#SBATCH -A abacus-group
#SBATCH -p 16V100
#SBATCH --qos=flood-1o2gpu
#SBATCH --gpus-per-node=1
#SBATCH --ntasks=1
#SBATCH --time=00:08:00
set -e
source /etc/profile
module load abacus/3.11.0-beta15-auto cmake/3.31.6
export TMPDIR=$PWD/tmp
mkdir -p "$TMPDIR"
for dep in DDLA cereal LibRI-gpu LibComm
do
    mkdir -p "$dep"
    tar xzf "$dep.tgz" --strip-components=1 -C "$dep"
done
export CMAKE_PREFIX_PATH=$PWD/prefix:$CMAKE_PREFIX_PATH
cmake -S cereal -B bc -DJUST_INSTALL_CEREAL=ON -DCMAKE_INSTALL_PREFIX=$PWD/prefix
cmake --install bc > cereal.log
cmake -S DDLA -B bd -DCMAKE_INSTALL_PREFIX=$PWD/prefix -DDDLA_USE_CUDA=ON -DCMAKE_CUDA_ARCHITECTURES=70
cmake --build bd -j4 --target install > ddla.log
cmake -S . -B build -DUSE_CUDA=ON -DCMAKE_CUDA_ARCHITECTURES=70 -DENABLE_LIBXC=ON -DENABLE_ELPA=OFF -DENABLE_LIBRI=ON -DENABLE_LIBRI_GPU=ON -DLIBRI_DIR=$PWD/LibRI-gpu -DLIBCOMM_DIR=$PWD/LibComm
