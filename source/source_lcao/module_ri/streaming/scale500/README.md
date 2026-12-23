# Distributed BTO experiment

Use an isolated job root on one 16V100 node. The source goes under
`src`, with sibling copies of the same LibRI-gpu, LibComm and DDLA/cereal
prefix used for 3864120. Copy this directory's scripts into the job root.
Create `tmp`, `runs`, `logs`, `build` and `cases/BaTiO3-135-dist` there.
The reference run supplies STRU, KPT, the three pseudopotentials and three
orbital files. Remove the cal_force and exx_ccp_rmesh_times lines from a
copy of its INPUT because paired.py adds them at launch. Keep both source
and input copies independent of the production directory.

```sh
d=src/source/source_lcao/module_ri/streaming
python3 "$d/scale_cases.py" cases
sbatch --job-name=solve232-libxc build.sbatch
sbatch --job-name=solve232-fit test.sbatch
sbatch --job-name=solve232-135 --export=ALL,NAT=135,COMMIT=d4320c0,BUILD=3868646 run.sbatch
```

Run build first and check its success. For subsequent builds update all
streaming sources, including CUDA headers, then run incremental.sbatch.
Check the C++ and CUDA compile and link lines before using the new build.
Substitute the actual build ID and revision into the last command. Each
job starts by making private copies of the executable and shared library.
Keep the build unchanged until this copy completes. For 320 and 500, set NAT and request
`--ntasks=8 --gpus-per-node=8`. Keep one rank per V100. The driver uses
an in-memory socket to deliver offsets from a separate ideal-cell process.
The 135-atom first update also evaluates all AO columns as a control.
A single Ti moves 0.10 angstrom along [111]. Its six O neighbors move
0.09 angstrom outwards. The 4 x 5 x 5 cell has reciprocal increments
(5, 4, 4) in units of 2 pi / (20 times 7.55 bohr), so the integration
sphere has the same physical cutoff as the cubic cases.

## Numerical path

Use only the real Gamma adaptive path with the production integration
grid. With X the interpolation orbitals and D the spin density, set
G = XD X^T and S = G .* G. The old V path returns all eigenvectors and
eigenvalues, checking the smallest is positive. There is no truncation.
For V = LL^T, use T = L^-T so TT^T = V^-1. Changing the orthogonal
orientation of a full-rank whitening factor leaves all contractions
invariant. A failed Cholesky factorization is an error. Keep the original
diagonal scaling, regularization and double precision throughout.

The forward equation is A Z = Y T, with A = S + 1e-8 diag(S) away from
the original 1e-15 floor on the diagonal scaling. The energy before spin
and sign is tr(Z^T S Z). The adjoint B solves A B = S Z and the sampling
response uses B T^T. The Fourier response uses -T (Z^T S Z) T^T.
The grid response uses G .* (ZZ^T - BZ^T - ZB^T), with the last two
diagonals multiplied by 1 + 1e-8. Interpolation rows are unique across
ranks. Accumulate force terms from their row owners and reciprocal blocks
locally before one final sum.

The 128-row cyclic sampling distribution goes through ScaLAPACK
Cpdgemr2d in stripes of at most 2048 columns into the 2 x 2 or 2 x 4
row-major BLACS grid with 512 x 512 blocks. CUDA and CPU arrays are column-major. The
ABACUS CublasMpResources wrapper constructs NCCL and the matching
GPU grid. MPI ranks own disjoint blocks even for the force adjoint.
The fit reuses POTRF. POTRS switches to 2048-column stripes for workspace
above 1 GiB. TRSM reserves its queried workspace plus 512 MiB before
choosing a common output width across ranks. For a forced stripe test,
set RIRS_STRIPE_SOLVE=1. The full T and V blocks coexist only during
whitening. The cached T stores just the nonzero upper triangle in
column-major order. Device panels restore the exact zero padding for
GEMM. The local V derivative stays on its assigned GPU until the sampling
adjoint and explicit ionic inputs have been released. There are at most four local
quadratic device arrays during the fit. The spectral and single-GPU
implementations remain available for the existing small experiments
without RIRS_DISTRIBUTED.

In reciprocal space, group the original half-sphere waves by the three
integer residues modulo the supercell repeats. Translation adds a constant
phase for every wave in a group. Accumulate real and imaginary parts with
cuBLAS on the independent basis channels, keeping a distinct center for
each displaced atom. The left derivative multiplies each complex orbital
by -i G. Recombine the partial results in panels of four translations and
contract local metric derivatives before the final atomic reduction.
RIRS_FOURIER_DIRECT=1 selects the explicit distributed reciprocal sum.
The transposed cuBLASMp product can require several GiB more workspace
than a normal GEMM. Split output rows for the left transpose and columns
for the right transpose, using a full inner dimension and a collective
minimum panel width across all ranks.
Ordinary quadrature uses AO and auxiliary translation modes and the
actual displaced sites. The dense first-step control is direct.
Explicit ionic integrals use translated derivatives with a direct pass at
displaced centers. The in-place transforms use up to 256 rows for ordinary
sampling and 128 for ionic derivatives. ROW_PLAN reports free device bytes
before each row batch. POINT_MEMORY reports the point cap, remaining bytes,
fixed and per-point FP64 elements, reserved bytes and selected point batch
after upload. IONIC_DIRECT and IONIC_TILE show the separate ionic passes.
The first two fields after ROW_BATCH identify rank and phase (0 forward,
1 reverse, 2 ionic). The final field measures process write_bytes across
all row batches, including packing and assembly. RIRS_QUADRATURE includes
the runtime path returned by dladdr for the loaded kernel.

## BTO500 on eight GPUs

The first two completed sizes used d4320c0 and build 3868646.
Use the 2d6d723 sources for the three-backend build and the 500-atom
calculation. Run these commands from the isolated job root with the
scripts here copied alongside src, prefix, LibComm and LibRI-gpu.

```sh
sbatch --export=ALL,ENABLE_KS_ELPA=ON,KS_BUILD_DIR=build-release build.sbatch
# Wait for a successful build, then replace BUILD_ID with its job ID.
sbatch --ntasks=8 --gpus-per-node=8 --export=ALL,KS_BUILD_DIR=build-release test.sbatch
sbatch --ntasks=8 --gpus-per-node=8 --export=ALL,NAT=500,COMMIT=2d6d723,BUILD=BUILD_ID,KS_SOLVER=cusolvermp,KS_WINDOW=0,GPU_SAMPLE_MS=200,KS_BUILD_DIR=build-release,RIRS_KS_RELEASE=1 run.sbatch
```

For the existing build tree, incremental.sbatch with TRACE_KS_REBUILD=1
recompiles the instrumented translation units. 3871453 used incremental
build 3870921. KS_WINDOW=0 runs through the usual HSE convergence and
ionic force evaluation. Positive KS_WINDOW values are diagnostic only.
They terminate after three further KS iterations following the requested
number of exchanges. Never count these as production results.

The driver records the GPU PCI identifiers, requested backend, linked
libraries and KS_WINDOW. With RIRS_KS_RELEASE set, the cached native
cuSOLVERMp KS eigensolver is released at each exchange and force entry
before starting separate RI-RS operations. The next native solve rebuilds
the context. The RI-RS BLACS / NCCL grids have their own lifetimes.

## Measurement

Read the full output and synchronous resource scans from runs/JOB.
Preserve stdout and OUT.ABACUS/running_scf.log for the distorted case,
plus input files, gpu.csv, rss.csv, logs/run-JOB.log and Slurm accounting.
Compare 135 to the original central geometry, never a displaced job.

```sh
sacct -P -j JOB --format=JobID,Partition,QOS,State,Start,End,ElapsedRaw,MaxRSS,AllocTRES,ExitCode > runs/JOB/sacct.psv
python3 "$d/scale_results.py" runs/JOB 135 4 --reference reference
# For the full BTO500 trace, retain the Slurm driver log under runs/JOB.
cp logs/run-JOB.log runs/JOB/
python3 "$d/scale_results.py" runs/JOB 500 8
python3 "$d/scale500/ks_results.py" runs/JOB
```

The reference directory contains 3864120-BaTiO3-135-dist. Match all
405 original components by atom label and Cartesian axis. The monitor
queries nvidia-smi every 500 ms (200 ms for the KS comparison and BTO500)
and samples process VmRSS and write_bytes
on each sweep with one timestamp. The resource summary takes the largest
sum over complete simultaneous distorted-case sweeps. Slurm MaxRSS in K
is separately reported for the batch step. RI-RS process counters enclose
build, forward and reverse sampling, full exchange, explicit ionic sampling
and the force phase. Some scopes overlap. Do not add these counters to
estimate total output. Ordinary ABACUS logs, eigenvalues and charge
restart are outside those scopes. The KS summary matches the cluster's
UTC+8 nvidia-smi timestamps to system_clock trace nanoseconds. The peak
of each phase covers completed intervals only, from earliest rank entry
through last rank exit. Use cudaMemGetInfo for instantaneous free bytes
and nvidia-smi for the board peak, because their total memory bases differ.

NVIDIA's [cuSOLVERMp requirements](https://docs.nvidia.com/cuda/cusolvermp/getting_started/index.html)
and [cuBLASMp requirements](https://docs.nvidia.com/cuda/cublasmp/getting_started/index.html)
specify compute capability 7.0 for CUDA 12. CUDA 13 needs 7.5.
The [cuSOLVERMp POTRS API](https://docs.nvidia.com/cuda/cusolvermp/usage/functions.html#cusolvermppotrs)
allows column offsets. Do not infer workspace from local matrix sizes.
At 56300 x 56300 the eight-card probe 3867912 with 512 x 512 blocks
reported 14763212544 bytes per GPU for SYEVD. With 2048 right hand sides
POTRS needed 346030080 bytes. The left TRSM needed 7851737088 bytes even
for a narrow RHS descriptor. The 16V100 flood-gpu QoS allowed four hours
per job at the time of measurement.
