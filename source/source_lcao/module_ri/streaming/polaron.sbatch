#!/bin/bash
#SBATCH -A abacus-group
#SBATCH -p 16V100
#SBATCH --qos=flood-gpu
#SBATCH --gpus-per-node=4
#SBATCH --ntasks=4
#SBATCH --time=00:30:00
set -e
source /etc/profile
source /opt/sai/runtime/mps_mapping.d/16V100.bash
module load abacus/3.11.0-beta15-auto
export LD_LIBRARY_PATH=$PWD/prefix/lib:$LD_LIBRARY_PATH
export TMPDIR=$PWD/tmp OMP_NUM_THREADS=7 OPENBLAS_NUM_THREADS=1
mode=$1
shift
exe=$PWD/native-1c3bf97
if [[ $mode != native ]]; then
    exe=$PWD/${BINARY:-build/abacus_std_gpu}
    export ABACUS_POLARON=$mode
fi
for name in "$@"
do
    dir=$PWD/$SLURM_JOB_ID-$name
    cp -r cases/$name "$dir"
    if [[ -n ${RIRS_EXTENT:-} ]]; then
        printf '\nexx_ccp_rmesh_times %s\n' "$RIRS_EXTENT" >> "$dir/INPUT"
    fi
    printf '\ncal_force %s\ncal_stress %s\n' "${FORCE:-1}" "${STRESS:-1}" >> "$dir/INPUT"
    (cd "$dir" && time mpirun -np "$SLURM_NTASKS" --map-by "$MAP_OPT" "$exe" > stdout)
    tail -n 5 "$dir/stdout"
done
