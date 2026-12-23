#!/bin/bash
#SBATCH -A abacus-group
#SBATCH -p 16V100
#SBATCH --qos=flood-gpu
#SBATCH --gpus-per-node=4
#SBATCH --ntasks=4
#SBATCH --time=04:00:00
#SBATCH -o logs/run-%j.log
set -e
source env.sh
dir=$PWD/runs/$SLURM_JOB_ID
mkdir "$dir"
mkdir "$dir/build" "$dir/cases"
out=${KS_BUILD_DIR:-build}
cp "$out/abacus_std_gpu" "$out/fine-$BUILD.so" "$dir/build/"
cp -r "cases/BaTiO3-$NAT-dist" "$dir/cases/"
if [[ -d cases/BaTiO3-$NAT ]]; then cp -r "cases/BaTiO3-$NAT" "$dir/cases/"; fi
if [[ -n ${KS_SOLVER:-} ]]; then
    case "$KS_SOLVER" in
        scalapack_gvx|cusolvermp|elpa) ;;
        *) exit 1 ;;
    esac
    sed -i "s/^ks_solver .*/ks_solver $KS_SOLVER/" "$dir"/cases/*/INPUT
    export RIRS_KS_TRACE=1
    ldd "$dir/build/abacus_std_gpu"
    nvidia-smi --query-gpu=index,uuid,pci.bus_id,memory.total --format=csv
    printf 'KS_SOLVER=%s KS_WINDOW=%s KS_RELEASE=%s\n' "$KS_SOLVER" "${KS_WINDOW:-0}" "${RIRS_KS_RELEASE:-0}"
fi
cp src/source/source_lcao/module_ri/streaming/paired.py monitor.py "$dir/"
cd "$dir"
export RIRS_FINE=1 RIRS_RAW=II RIRS_EXTENT=4.2 RIRS_ALPHA=6 RIRS_ADAPT=1 RIRS_NAT=$NAT
export RIRS_COMPACT=1 RIRS_DISTRIBUTED=1 RIRS_QUAD=60x974:0:1e-12 RIRS_TEST_CASE=force
export RIRS_LIB=$dir/build/fine-$BUILD.so RIRS_PROFILE=1
if [[ $NAT == 135 ]]; then export RIRS_COMPARE_SUPPORT=1; fi
printf 'commit=%s build=%s size=%s ranks=%s\n' "$COMMIT" "$BUILD" "$NAT" "$SLURM_NTASKS"
nvidia-smi --query-gpu=timestamp,index,uuid,memory.used,memory.total --format=csv,noheader,nounits -lms "${GPU_SAMPLE_MS:-500}" >gpu.csv &
gpu=$!
python3 -u monitor.py >rss.csv &
rss=$!
trap 'kill "$gpu" "$rss" 2>/dev/null || true' EXIT
time python3 -u paired.py
