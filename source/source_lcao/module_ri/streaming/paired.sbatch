#!/bin/bash
#SBATCH -A abacus-group
#SBATCH -p 16V100
#SBATCH --qos=flood-gpu
#SBATCH --gpus-per-node=4
#SBATCH --ntasks=4
#SBATCH --time=00:45:00
set -e
d=source/source_lcao/module_ri/streaming
if [[ -z ${RIRS_RAW:-} ]]; then bash "$d/build.sbatch"; fi
source /etc/profile
source /opt/sai/runtime/mps_mapping.d/16V100.bash
module load abacus/3.11.0-beta15-auto
export LD_LIBRARY_PATH=$PWD/prefix/lib:$LD_LIBRARY_PATH
export TMPDIR=$PWD/tmp
if [[ -n ${RIRS_FINE:-} ]]; then
    export RIRS_LIB=$PWD/fine.so
    nvcc -arch=sm_70 -O3 -shared -Xcompiler -fPIC "$d/fine.cu" -lcublas -o "$RIRS_LIB"
fi
export OMP_NUM_THREADS=7 OPENBLAS_NUM_THREADS=1 MAP_OPT
python3 "$d/paired.py"
