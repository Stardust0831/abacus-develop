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
out=${KS_BUILD_DIR:-build}
cmake -S src -B "$out" -DCMAKE_CUDA_ARCHITECTURES=70 -DUSE_CUDA=ON \
    -DENABLE_LIBRI=ON -DENABLE_LIBRI_GPU=ON -DENABLE_ELPA="${ENABLE_KS_ELPA:-OFF}" -DENABLE_JSON=OFF \
    -DENABLE_LIBXC=ON -DENABLE_LIBXC_CUDA=OFF \
    -DLIBRI_DIR="$PWD/LibRI-gpu" -DLIBCOMM_DIR="$PWD/LibComm" \
    -DENABLE_CUSOLVERMP=ON -DENABLE_CUBLASMP=ON
cmake --build "$out" -j${BUILD_JOBS:-25} --target abacus_std_gpu rirs_quadrature
cp "$out/librirs_quadrature.so" "$out/fine-$SLURM_JOB_ID.so"
"$out/abacus_std_gpu" --version
if [[ ${ENABLE_KS_ELPA:-OFF} == ON ]]; then
    module list
    pkg-config --modversion --cflags --libs elpa_openmp
    ldd "$out/abacus_std_gpu"
fi
