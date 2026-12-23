#!/bin/bash
#SBATCH -A abacus-group
#SBATCH -p 16V100
#SBATCH --qos=flood-gpu
#SBATCH --gpus-per-node=8
#SBATCH --ntasks=8
#SBATCH --time=00:06:00
#SBATCH -o logs/test-%j.log
set -e
source env.sh
testdir=$PWD/tmp/test-$SLURM_JOB_ID
mkdir "$testdir"
src=$PWD/src/source/source_lcao/module_ri/streaming/unittests/test_distributed_fit.cpp
cd build/source
opts=$(sed -n 's/^CXX_[A-Z]* = //p' source_lcao/module_ri/CMakeFiles/ri.dir/flags.make)
c++ $opts -c "$src" -o "$testdir/test.o"
target=CMakeFiles/abacus_std_gpu.dir
sed "s|$target/source_main/main.cpp.o|$testdir/test.o|" "$target/objects1.rsp" > "$testdir/objects.rsp"
sed "s|@$target/objects1.rsp|@$testdir/objects.rsp|;s| -o ../abacus_std_gpu | -o $testdir/test |;s|$target/link.d|$testdir/link.d|" "$target/link.txt" > "$testdir/link.txt"
cmake -E cmake_link_script "$testdir/link.txt"
mpirun -np "$SLURM_NTASKS" --map-by "$MAP_OPT" "$testdir/test"
