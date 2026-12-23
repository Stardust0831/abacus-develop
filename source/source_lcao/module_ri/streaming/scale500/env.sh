source /etc/profile
source /opt/sai/runtime/mps_mapping.d/16V100.bash
module load abacus/3.11.0-beta15-auto cmake/3.31.6
export TMPDIR=$PWD/tmp
export CUDA_CACHE_PATH=$TMPDIR/cuda-$SLURM_JOB_ID
export MP=/opt/devtools/nvidia/mp_libs
export NCCL=/opt/devtools/nvidia/nccl_2.29.3_cuda12.9_sai_v2.29.3-1-sai.1
export CUDA=/opt/devtools/nvidia/cuda-12.9.1
export BLAS=/opt/devtools/saiblas/2603-gnu-avx2
export LD_LIBRARY_PATH=$MP/lib:$NCCL/lib:$CUDA/lib64:$BLAS/lib:$PWD/prefix/lib:$LD_LIBRARY_PATH
export OMP_NUM_THREADS=7 OPENBLAS_NUM_THREADS=1 MAP_OPT
