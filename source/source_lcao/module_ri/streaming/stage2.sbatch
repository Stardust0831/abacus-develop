#!/bin/bash
#SBATCH -A abacus-group
#SBATCH -p 16V100
#SBATCH --qos=flood-gpu
#SBATCH --gpus-per-node=4
#SBATCH --ntasks=4
#SBATCH --time=01:00:00
set -e
bash source/source_lcao/module_ri/streaming/build.sbatch
source /etc/profile
source /opt/sai/runtime/mps_mapping.d/16V100.bash
module load abacus/3.11.0-beta15-auto
export LD_LIBRARY_PATH=$PWD/prefix/lib:$LD_LIBRARY_PATH
export TMPDIR=$PWD/tmp
export OMP_NUM_THREADS=7 OPENBLAS_NUM_THREADS=1
exe=$PWD/build/abacus_std_gpu
dir=$PWD/$SLURM_JOB_ID-BaTiO3-135-dist
cp -r cases/BaTiO3-135-dist "$dir"
cd "$dir"
if [[ -n ${ABACUS_POLARON:-} ]]; then
    printf '\ncal_force 1\ncal_stress 1\n' >> INPUT
    if [[ -n ${RELAX_STEPS:-} ]]; then
        sed -i 's/^calculation scf$/calculation relax/' INPUT
        printf 'relax_nmax %s\n' "$RELAX_STEPS" >> INPUT
    fi
else
    export ABACUS_RIRS135=1
fi
nvidia-smi --query-gpu=timestamp,pci.bus_id,memory.used,utilization.gpu --format=csv,noheader,nounits -lms 500 > gpu.csv &
gpu=$!
(
    while true
    do
        ps -u "$USER" -o pid=,rss=,comm= | while read -r pid kib comm
        do
            if [[ $comm == abacus_std_gpu && /proc/$pid/cwd -ef "$PWD" ]]; then
                printf '%(%s)T %s %s\n' -1 "$pid" "$kib"
            fi
        done
        sleep 0.5
    done
) > rss.log &
rss=$!
trap 'kill "$gpu" "$rss" 2>/dev/null || true' EXIT
TIMEFORMAT='launcher_seconds=%3R'
time mpirun -np 4 --map-by "$MAP_OPT" "$exe" > stdout
grep -E 'RIRS135|POLARON' stdout
