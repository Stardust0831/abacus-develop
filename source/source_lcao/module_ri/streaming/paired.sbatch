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
    export RIRS_LIB=$PWD/fine-$SLURM_JOB_ID.so
    nvcc -arch=sm_70 -O3 -shared -Xcompiler -fPIC "$d/fine.cu" -lcublas -o "$RIRS_LIB"
fi
export OMP_NUM_THREADS=7 OPENBLAS_NUM_THREADS=1 MAP_OPT
if [[ -n ${RIRS_MONITOR:-} ]]; then
    nvidia-smi --query-gpu=timestamp,index,uuid,memory.used,memory.total --format=csv,noheader,nounits -lms 500 > "$SLURM_JOB_ID-gpu.csv" &
    gpu=$!
    (
        exe=$(readlink -f "${RIRS_EXE:-$PWD/build/abacus_std_gpu}")
        while true; do
            when=$EPOCHREALTIME
            ps -u "$USER" -o pid=,rss= | while read -r pid kib; do
                if [[ /proc/$pid/exe -ef $exe &&
                      $(readlink /proc/$pid/cwd) == "$PWD/$SLURM_JOB_ID-"* ]]; then
                    printf '%s,%s,%s\n' "$when" "$pid" "$kib"
                fi
            done
            sleep .5
        done
    ) > "$SLURM_JOB_ID-rss.csv" &
    rss=$!
    trap 'kill "$gpu" "$rss" 2>/dev/null || true' EXIT
fi
if [[ -n ${RIRS_DIRECTION:-} ]]; then
    export RIRS_DIRECTION="$PWD/3851724-fixed/Dspin.bin" RIRS_IDEAL=1 ABACUS_POLARON=bilateral
    exe=$PWD/build/abacus_std_gpu
    cp -r cases/BaTiO3-40 "$SLURM_JOB_ID-dir"
    cd "$SLURM_JOB_ID-dir"
    printf '\nexx_ccp_rmesh_times 4.2\n' >> INPUT
    mpirun -np 4 --map-by "$MAP_OPT" "$exe" > stdout
else
    python3 "$d/paired.py"
fi
