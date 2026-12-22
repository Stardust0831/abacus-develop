# BTO40 HSE06 fixed-density screening

Base develop 95331ca. The native SCF runs separately for each structure.
At the end of the outer loop the experimental hook rebuilds the unmixed
density and evaluates native EXX on it. All three grid sizes use this same
density. No approximate SCF or variational cross-term Hamiltonian is implemented.

## Method

The grid uses logarithmic radial shells, ABACUS Lebedev rules, a moving
1.4 nearest-distance cluster and pivoted Cholesky of the AO-product Gram
matrix. Only central candidates are pivoted, with the cluster defining the
AO columns. Voronoi rejection precedes maximin completion. There is no
coordinate optimization. A change of the discrete pivots can affect
distortion energies even when individual configurations look similar.

CP2K ri_rs_grid_optimization.F, ri_rs_grid_atomic_clusters.F and ri_rs_setup.F
guided the implementation. See also [Tyagi et al.](https://arxiv.org/abs/2612.18643)
Eqs. 17–21 and [Duchemin and Blase](https://arxiv.org/abs/1902.00066) II.C.
The native HSE06 LRI_CV routine applies the pair metric inverse internally.
We fit its directed coefficients C, including both AO orders. Tyagi fits
raw three-center integrals in a truncated metric. The distinction matters
because each fitted center here sees only the directed part assigned to it.
The normal matrix is the elementwise square of the AO Gram matrix.
Jacobi scaling and 1e-8 Tikhonov regularization precede LAPACK DPOSV.

Each MPI rank owns centers modulo four. Analytic blocks are batched by eight
images. Job 3837305 projected the blocks directly. The final code folds
translations within one center before GPU projection, then frees the center.
The cross term requires another pass over the directed coefficients.
Local Z and AO samples are broadcast to all ranks. Each rank constructs
its own rows of V, then V Z^T and Z V Z^T tiles in memory. No RI-RS FFT
is used. Native SCF still uses its normal FFT and retains native LibRI
objects. This screening run does not establish production memory scaling.

Errors below are signed. For unweighted exchange in Ry, the HSE06
error in mHa per atom is (approximate − native) × 0.25 × 500 / 40.
Distortion error in meV is (distorted error − ideal error) in Ry ×
0.25 × 13605.693123. Dunlap uses twice the cross term minus the bilateral term.

## Reproduction

Use a fresh remote directory with source, cmake and CMakeLists.txt from
this checkout and the supplied cases/BaTiO3-40 and cases/BaTiO3-40-dist.
Place upstream tarballs there under these names.

| File | Repository | Revision |
|---|---|---|
| cereal.tgz | USCiLab/cereal | v1.3.2 |
| LibComm.tgz | abacusmodeling/LibComm | 965bf90 |
| LibRI-gpu.tgz | abacusmodeling/LibRI | 589f6f8c6df3916575a1ba41e840de919d40d345 |
| DDLA.tgz | userchba/LibDDLA | v0.0.7 |

On the authorized Open-SAI account, run each step after its predecessor
succeeds. The last submission adds neighbor points within 3 Å of the RI
center using the minimum image. This tests fit support, without L-BFGS.

```bash
d=source/source_lcao/module_ri/streaming
sbatch "$d/probe.sbatch"
sbatch "$d/build.sbatch"
sbatch "$d/stage1.sbatch" BaTiO3-40 BaTiO3-40-dist
sbatch --export=ALL,ABACUS_RIRS_EXTEND=1 "$d/stage1.sbatch" BaTiO3-40 BaTiO3-40-dist
python3 "$d/compare.py" "$job-BaTiO3-40/stdout" "$job-BaTiO3-40-dist/stdout"
```

## Verification

The standalone grid and fit tests passed locally using GCC 14, ABACUS
Lebedev and system LAPACK. On 16V100 the CUDA test exercised both GEMM
layouts and the modified ABACUS executable linked in job 3837468.
The measured I/O interval runs from entry to the screening routine
through the final energy reduction, before printing the results.
The metric is the sum of per-process Linux /proc/self/io write_bytes
deltas. It excludes native SCF and does not count all possible writes
to network filesystems. The screening implementation contains no
intermediate file writer. The initial job lacked this counter.

## Central grid only (3837305)

| alpha | method | ideal mHa/atom | distorted mHa/atom | difference meV |
|---:|:---|---:|---:|---:|
| 6 | cross | 72.691306 | 71.062204 | -1773.2048 |
| 6 | bilateral | 125.183173 | 122.275979 | -3164.3504 |
| 6 | Dunlap | 20.199440 | 19.848429 | -382.0592 |
| 8 | cross | 48.414660 | 58.743983 | 11243.0085 |
| 8 | bilateral | 82.994047 | 100.802464 | 19383.6690 |
| 8 | Dunlap | 13.835272 | 16.685502 | 3102.3481 |
| 10 | cross | 34.572738 | 37.755621 | 3464.4259 |
| 10 | bilateral | 58.862600 | 64.382998 | 6008.7071 |
| 10 | Dunlap | 10.282876 | 11.128243 | 920.1448 |

## Extended fit (3837475)

| alpha | method | ideal mHa/atom | distorted mHa/atom | difference meV |
|---:|:---|---:|---:|---:|
| 6 | cross | 18.444637 | 16.810185 | -1779.0291 |
| 6 | bilateral | 30.435888 | 27.091370 | -3640.3590 |
| 6 | Dunlap | 6.453386 | 6.528999 | 82.3008 |
| 8 | cross | 3.279185 | 6.728471 | 3754.3949 |
| 8 | bilateral | 1.426256 | 7.986540 | 7140.5764 |
| 8 | Dunlap | 5.132113 | 5.470403 | 368.2134 |
| 10 | cross | -2.383301 | -2.352257 | 33.7901 |
| 10 | bilateral | -9.072179 | -9.242901 | -185.8234 |
| 10 | Dunlap | 4.305578 | 4.538388 | 253.4036 |

Both runs reported write_bytes=0 across all four ranks in screening.
At alpha 10, adding neighboring points reduced the absolute cross-term
distortion error from 3464.43 to 33.79 meV. The two individual errors
still exceed 0.05 mHa/atom and the difference exceeds 5 meV. Dunlap
worsens the best cross-term result. No candidate passed screening.
Full variational SCF acceptance remains open. Stage 2 was not run.

## Accounting

Open-SAI abacus-group, 16V100. The compilation jobs 3837271, 3837281,
3837302, 3837467 (failed GPU test compile), and 3837468 used
110 + 2 × 205 + 42 + 2 + 42 = 606 GPU seconds. The two four-GPU
jobs used 4 × (1067 + 1179) = 8984 GPU seconds. Total 9590 / 3600 =
2.6639 GPU hours, leaving 12.3361 of 15 GPU hours. Local logs are in
/home/xjc/abacus-rirs-cp2k-runs under the corresponding job IDs.

## Fixed offsets and support sweep

CP2K ri_rs_setup.F lines 314–320 define the support radius by adding
the RI metric cutoff and the radius of the most diffuse RI function.
Lines 424–432 select support with minimum-image distances at Gamma.
The Gaussian cutoff parameters do not directly transfer to HSE06 LRI.
Here 11, 13 and 14 bohr are empirical support tests. The 3 Å case
controls for the narrower support used in the preceding run.

Following the relative-grid convention of ri_rs_first_geometry_restart.F,
the four ranks select the ideal grid once at alpha 10, using the same
Lebedev candidate rule and 1.4 nearest-distance cluster as before.
The parent holds Cartesian offsets in memory between two MPI launches
through an abstract Linux socket. The distorted geometry adds those
offsets to its own atom positions without reselecting any points.
Only the fit sphere uses minimum-image distances. Every grid point
occurs once in the Gamma grid, while AO samples and HSE integrals sum
over periodic images. For the 15.1 bohr cubic cell the maximum possible
minimum-image distance is 7.55 × sqrt(3) = 13.077 bohr.

Each rank handles ten RI centers. The shared timer covers grid setup,
AO sampling, Gram construction, directed C projection and V folding.
For each radius, the additional timer covers selection, equilibrated
GPU Cholesky, Z distribution, V Z^T, and construction and reduction
of the full bilateral kernel. The sum estimates a single-radius build
on top of initialized native radial tables. It excludes the native SCF,
density-dependent cross projection and exchange energy evaluation.
The process write counters cover shared setup and each radius separately.
The fixed-density screening still uses native SCF objects, dense global
matrices and per-rank folded coefficients during the shared phase.

After the dependency probe, submit `sbatch "$d/paired.sbatch"` from
the same prepared directory. The script builds the executable and runs
the GPU unit test before both SCFs. Run
`python3 "$d/sweep_results.py" "$job-BaTiO3-40/stdout" "$job-BaTiO3-40-dist/stdout"`
with the returned job number.

### Results for job 3837789

| Radius | Method | Ideal mHa/atom | Distorted mHa/atom | Difference meV |
|---|---|---:|---:|---:|
| 3 Å | cross | -2.383301 | -1.773924 | 663.2801 |
| 3 Å | bilateral | -9.072179 | -7.972451 | 1197.0049 |
| 3 Å | Dunlap | 4.305576 | 4.424603 | 129.5553 |
| 11 bohr | cross | 0.969336 | 0.930633 | -42.1268 |
| 11 bohr | bilateral | 1.772110 | 1.696894 | -81.8685 |
| 11 bohr | Dunlap | 0.166563 | 0.164372 | -2.3851 |
| 13 bohr | cross | 0.935478 | 0.935699 | 0.2409 |
| 13 bohr | bilateral | 1.728613 | 1.727890 | -0.7862 |
| 13 bohr | Dunlap | 0.142344 | 0.143509 | 1.2680 |
| 14 bohr | cross | 0.935478 | 0.935699 | 0.2409 |
| 14 bohr | bilateral | 1.728613 | 1.727890 | -0.7862 |
| 14 bohr | Dunlap | 0.142344 | 0.143509 | 1.2680 |

| Geometry | Radius | Points per center | Shared s | Additional s | Sum s | Shared + additional bytes |
|---|---|---:|---:|---:|---:|---:|
| ideal | 3 Å | 1427 to 1811 | 25.113 | 1.801 | 26.913 | 0 + 0 |
| ideal | 11 bohr | 7107 to 7258 | 25.113 | 4.007 | 29.120 | 0 + 0 |
| ideal | 13 bohr | 7440 to 7440 | 25.113 | 4.232 | 29.345 | 0 + 0 |
| ideal | 14 bohr | 7440 to 7440 | 25.113 | 4.072 | 29.184 | 0 + 0 |
| distorted | 3 Å | 1406 to 1817 | 24.572 | 1.841 | 26.413 | 0 + 0 |
| distorted | 11 bohr | 7098 to 7270 | 24.572 | 3.882 | 28.453 | 0 + 0 |
| distorted | 13 bohr | 7440 to 7440 | 24.572 | 4.105 | 28.677 | 0 + 0 |
| distorted | 14 bohr | 7440 to 7440 | 24.572 | 4.351 | 28.923 | 0 + 0 |

| Native SCF | Outer iteration | First-step residual | Absolute energy change (eV) |
|---|---:|---:|---:|
| ideal | 1 | 1.8350e-02 | 2.329774e+00 |
| ideal | 2 | 1.6511e-03 | 1.396701e-01 |
| ideal | 5 | 8.9737e-06 | 9.156282e-04 |
| ideal | 10 | 5.4562e-07 | 4.095433e-06 |
| ideal | 20 | 7.7449e-09 | 5.877797e-10 |
| distorted | 1 | 1.8439e-02 | 2.299658e+00 |
| distorted | 2 | 1.6664e-03 | 1.403176e-01 |
| distorted | 5 | 9.0709e-06 | 9.025018e-04 |
| distorted | 10 | 6.9312e-07 | 8.018862e-06 |
| distorted | 20 | 1.1134e-07 | 3.333144e-07 |
| distorted | 29 | 5.8025e-08 | 1.071925e-07 |
| distorted | 30 | 5.4754e-08 | 1.175559e-10 |
| distorted | 31 | 5.2258e-08 | 8.715227e-08 |
| distorted | 32 | 4.9046e-08 | 7.882436e-08 |
| distorted | 33 | 4.7397e-08 | 6.923983e-07 |
| distorted | 34 | 4.4054e-08 | 6.461246e-08 |
| distorted | 40 | 3.7304e-08 | 3.628148e-08 |
| distorted | 50 | 3.1518e-08 | 1.417477e-08 |
| distorted | 60 | 1.6354e-08 | 5.952043e-09 |
| distorted | 70 | 3.0189e-08 | 2.567669e-09 |
| distorted | 74 | 9.6753e-09 | 1.658158e-09 |

The ideal 3 Å cross error reproduces job 3837475 within 0.000001 mHa/atom.
Carrying the offsets to the distorted cell at fixed 3 Å increased the
cross difference error from +33.79 to +663.28 meV. Increasing support
with those same offsets reduced it to −42.13 meV at 11 bohr and +0.24 meV
at 13 bohr. All centers already included every point at 13 bohr in both
geometries, so the identical 14 bohr result is expected. This saturation
depends on the cell size. Neither a universal radius nor transfer to a
larger cell follows from this comparison.

The 13 and 14 bohr cross, bilateral and Dunlap differences all meet
the 5 meV screening threshold. Even the smallest absolute error pair,
Dunlap at full coverage, exceeds 0.05 mHa/atom. The native outer loop
was nonmonotone around iterations 30–33. Both final first-step residuals
passed 1e-8. These are fixed-density comparisons only.

The build and GPU tests, both native SCFs and all four radii shared one
four-card job on abacus-group. It ran 1020 seconds. Including previous
jobs, 9590 + 4 × 1020 = 13670 GPU seconds (3.7972 GPU hours), leaving
40330 GPU seconds (11.2028 GPU hours). BTO135 remained paused.

## Stage 2. Distorted BTO135

The input is the non-repeated distorted 3 × 3 × 3 cell. The experiment
constructs an ideal reference by rounding the atomic image centers to
the 3.775 bohr half lattice of this specific structure. Each atom carries
its own ideal alpha 10 offsets to the actual distorted positions. The
13 bohr sphere uses Gamma minimum-image distances. The 22.65 bohr cube
has a maximum minimum-image distance of 19.615 bohr. Coverage and
accuracy cannot be inferred from the smaller cell.

With ABACUS_RIRS135 enabled the native radial tables are initialized,
but the normal full LibRI ion cache is bypassed. The benchmark runs
once the first semilocal density converges, then exits the outer loop.
Do not use the final total energy as an HSE SCF result. Three timed
evaluations use that same density. Each assembles the distributed
density, evaluates the grid density, multiplies by the bilateral
kernel, forms the AO exchange matrix and reduces it across ranks.
The reported raw exchange energy excludes the 0.25 mixing factor.

The kernel timer includes ideal point generation, AO sampling, local
fits using streamed LRI_CV images, V projection, and distributed kernel
assembly. It excludes preparation of the density and native radial
tables. Cross and Dunlap contractions are not timed here. The full
kernel is split into contiguous column slabs. Ranks own atom indices
congruent to their rank modulo four and broadcast their local Z tiles.
The GPU handles GEMMs and Cholesky. CPU work includes image enumeration,
integral projection bookkeeping, scaling, slab accumulation, the
pointwise kernel product and MPI communication.

Run `sbatch "$d/stage2.sbatch"` after the dependency probe, with
`cases/BaTiO3-135-dist` present. Run
`python3 "$d/stage2_results.py" "$job-BaTiO3-135-dist"` to check partitioning
and summarize measurements. GPU memory and utilization come from
nvidia-smi polling at approximately 0.5 second intervals. RSS sums
simultaneous process samples, which can count shared pages more than
once. The Slurm batch memory metric is listed separately.

### Validation

Job 3838087 is excluded from performance and energy results. A redundant
transpose of the density projection changed the layout of multi-column
tiles. The largest antisymmetric matrix difference was 0.5523 even
though all three energies agreed. The regression now includes a
three-point, two-column sample with a hand-computed answer, in addition
to the two single-column tests. The corrected implementation uses
X (D X_local^T) with no transpose of the intermediate. The analysis
script rejects the original job's output. This failed trial consumed
684 × 4 = 2736 GPU seconds and is included in the budget.

### Historical comparison

The dispatch supplied a 73 minute (4380 second) single-GPU kernel
construction for 195 and a LibRI GPU out-of-memory result at 62 GiB.
Neither historical job was rerun or accessed. The timer boundaries,
algorithm and GPU count differ, and the benchmark bypasses full native
LibRI object construction. These comparisons cover elapsed kernel time
and completion under the stated memory allocation only. There is no
matched speedup or HSE SCF accuracy measurement for BTO135.

### Accepted job 3838157

Open-SAI 16V100, abacus-group, flood-gpu, four V100s, 32 CPUs and
60 GiB host allocation. The semilocal density converged in 22 steps
to a residual of 8.0233e-9. Of 25110 points for 2511 AOs, each fit
included 18139 to 18896 points (72.2 to 75.3 percent). No center
covered the whole cell.

| Kernel phase | Seconds |
|---|---:|
| Grid and AO samples | 6.794412 |
| C projection, local fits and Z broadcast | 219.660034 |
| V and V Z^T | 80.133535 |
| Slab assembly and distribution | 136.535207 |
| Total | 443.123189 |

The four-GPU kernel took 7.39 minutes versus the historical 73 minutes
on one GPU. The three fixed-density EXX times were 2.748285, 2.696885
and 2.791154 seconds (mean 2.745441). Each returned −931.073569319924
Ry before mixing. The largest absolute matrix asymmetry was 2.97e-14.
ABACUS reported 652 seconds. MPI launch through exit took 654.122 s,
including density preparation and teardown. Slurm recorded 701 s with
incremental compilation and tests. These are separate timing scopes.

| Rank | PCI | Atoms | Columns [start,end) | Points per fit | Peak GPU MiB | Peak utilization |
|---:|---|---:|---|---|---:|---:|
| 0 | 05:00.0 | 34 | 0,6277 | 18139–18840 | 6654 | 100% |
| 1 | 08:00.0 | 34 | 6277,12555 | 18147–18798 | 6626 | 100% |
| 2 | 0c:00.0 | 34 | 12555,18832 | 18145–18798 | 6626 | 100% |
| 3 | 0d:00.0 | 33 | 18832,25110 | 18147–18896 | 6686 | 100% |

The four process RSS samples peaked together at 48743156 KiB
(46.485 GiB). Slurm batch MaxRSS was 37853968 KiB (36.100 GiB).
This configuration completed within 60 GiB despite the historical
LibRI GPU failure at 62 GiB. All four process write_bytes deltas
were zero in both kernel and EXX intervals. Slurm batch MaxDiskWrite
was 258.60M including build and output activity. Process counters do
not cover every possible network filesystem write.

Raw evidence is in /home/xjc/abacus-rirs-cp2k-runs/3838157-BaTiO3-135-dist
and the adjacent slurm-3838157.out. Stage 2 used 4 × (684 + 701) = 5540
GPU seconds including the discarded run. Cumulative use was 13670 +
5540 = 19210 GPU seconds (5.3361 GPU hours). The remaining allowance is
54000 − 19210 = 34790 GPU seconds (9.6639 GPU hours).

## Polaron branch from 1c3bf97

This section uses a fresh 54000 GPU-second allowance. The current implementation
is experimental. The bilateral force error exceeds both the target and route A.
All measurements below use real Gamma HSE06, symmetry off, alpha 10 and
13 bohr support. The EXX path uses no 3D FFT or intermediate files. ABACUS
still uses its ordinary density FFT, writes logs and produces SCF output.
Grid references use the nearest ideal 3.775 bohr half-cell coordinates.
Each atom carries its Cartesian offsets. Support membership is discrete.
The derivative holds that membership fixed, including under strain.

### Self-consistent BTO40

| method and job | ideal eV | distorted eV | distortion error meV/cell |
|---|---:|---:|---:|
| native 3837789 | -28663.36790575735 | -28662.60869928750 | 0 |
| bilateral 3840097 | -28661.77010012431 | -28660.95324234869 | +57.65131 |

Absolute errors are 1.46796 and 1.52092 mHa/atom (divide eV by
40 × 27.211386 and multiply by 1000). Both fail 0.05 mHa/atom.
The earlier frozen-density distortion error cannot be used as an SCF estimate.
Native force-only job 3840100 reproduced the distorted reference within
4e-9 eV. Native simultaneous force and stress exceeded the Slurm memory
limits at 60 and 120 GiB (3840043 and 3840057).
Job 3840154 with unpolarized nspin=2 produced -28660.95324234858 eV
with one kernel construction and nine two-spin updates. This checks spin
normalization and sharing, leaving a localized magnetic state untested.

### Derivatives

Job 3840386 built in 34.767 s and differentiated in 96.199 s.
The four ranks each handled ten atoms with all 7440 points in support.
Construction write_bytes deltas were zero on all ranks and the derivative
reported zero on rank zero. The derivative contracts the native dC and dV
blocks, backpropagates through the regularized local solve and differentiates
the moving AO samples. The stress virial uses the grid owner's position.
The off-diagonal tensor is asymmetric (xy 1.9911 versus yx 1.6537 kbar).
Further stress validation is needed.

| observable | analytic | central SCF difference | analytic minus numerical |
|---|---:|---:|---:|
| Ti1 x eV/Å | -0.75495041 | -0.75505492 | 0.00010452 |
| O1 z eV/Å | 1.88167774 | 1.88245532 | -0.00077758 |
| xx kbar | 13.341647 | 13.164430 | 0.177217 |

Self-SCF coverage is 2/120 force components and 1/6 independent
strain directions. Force max and RMS on those two components are
0.00077758 and 0.00055478 eV/Å. The xx mismatch is 0.177217 kbar
(0.017722 GPa).
The negative energy slope uses eV and Å directly. For stress divide
by the unstrained volume in Å³ and multiply by 1602.176634 kbar per
eV/Å³. Only one step size per observable was available.
Run audit.py after polaron_results.py to verify all six endpoint
geometries and recompute polaron_endpoints.csv.

Every endpoint retained 7440/7440 support points on every rank.
Rounded ideal center indices were unchanged in the supplied coordinates.
The evidence excludes a support change here. It cannot exclude pivot
ties or wrapping differences without the selected offsets themselves.
The earlier fixed-density sweep transferred offsets from the actual ideal
geometry. SCF reconstructs ideal image centers by rounding to 3.775 bohr.
The change from -0.7862 to +57.6513 meV includes this implementation
difference and orbital relaxation. A same-kernel frozen-density replay
would be needed to isolate the latter. For symmetric D and K the
bilateral contraction is quadratic in D and its derivative contains
both equivalent terms. The density directional test and two ionic
differences support this normalization. No unique corrective factor
is justified for the remaining native mismatch or the stress asymmetry.

Jobs 3840140 and 3840154 used ±0.001 Å or ±0.0001 strain and
the negative central energy derivative. A rigid +0.023 Å x shift
changed the cell energy by -5.21841 meV. This single translation probes
the combined eggbox and grid reconstruction sensitivity.
All 120 distorted force components versus native give max/RMS
0.762723/0.179387 eV/Å, worse than route A at 0.246/0.053.
The largest discrepancy is Ti1 x. Agreement with two self differences
does not establish accuracy relative to LibRI.
BTO5 stress comparison is invalid. Native 3840427 oscillated and ended
at inner step 100 with residual 1.84e-7. Bilateral 3840438 exhausted
100 EXX updates. Their raw stress values are retained only for diagnosis.

### Dunlap and BTO135

The Dunlap update contracts both density derivatives of C V Ctilde^T
and subtracts the bilateral term. It retains folded C in memory.
Job 3840604 failed convergence. Ideal ended at 100 EXX updates with
0.08305 eV outer change. Distorted timed out at 87 updates with a last
reported change of 4.8094 eV. No Dunlap distortion energy is valid.
Dunlap ionic derivatives are disabled. GPU tests cover the two-term
cross gradient on a synthetic matrix and the local fit adjoint.
A complete variational check on converged Dunlap states is outstanding.

BTO135 job 3840551 completed full bilateral SCF, force and stress on
four V100s with a 60 GiB allocation. Total energy was -96715.28331249 eV,
last density residual 8.0785e-9 and final outer change 6.31e-10 eV.
No native BTO135 accuracy inference follows from the BTO40 comparison.
Construction including sampling, fit and assembly took 436.308 s with
34/34/34/33 atoms and 18139 to 18896 points per fit. All four build
write_bytes deltas were zero. Eleven EXX updates averaged 2.95797 s
(2.887 to 2.979), including density communication and Hamiltonian
assembly. The EXX derivative took 984.893 s with zero rank-zero
write_bytes delta. Total cal_force was 998.56 s. Launcher wall time
was 2197.934 s and allocation time 2205 s. The update write counter
was added subsequently. The historical 73-minute single-GPU build
and 62 GiB LibRI OOM used different implementations and resources.

Half-second sampling recorded 9376/9334/9332/9422 MiB on buses
05/08/0c/0d and 100% maximum utilization each. Four simultaneous
process RSS values peaked in aggregate at 66644372 KiB (63.557 GiB).
Exactly four distinct PIDs were found. Shared pages can be counted
more than once. Slurm batch MaxRSS was 58602872 KiB (55.888 GiB).
The allocation succeeded but 60 GiB is not an upper bound on summed RSS.

### Relaxation

Job 3841393 reached the second ionic step. The first build took
436.486 s with reuse=0. The EXX derivative took 974.303 s.
Across 405 force components the maximum difference from job 3840551
was 1e-10 eV/Å at printed precision. The largest gradient was
2.814874 eV/Å. This tests repeatability for the same input.
All eleven first-step exchange updates reported zero aggregate write_bytes.
All four ranks reported reuse=1 on step two. Support changed to
18095–18908 points. The build took 431.588 s with zero write_bytes
on every rank. Ten exchange updates averaged 2.98241 s, each reporting
zero aggregate write_bytes. Density residual reached 7.9026e-9 and
the final outer change was 5.445e-10 eV before force evaluation.
Slurm stopped the job at its time limit during second-step forces.
The second force and longer relaxation stability remain unverified.
Relaxation sampled peak RSS was 63.964 GiB summed over four processes,
with device peaks 9430, 9380, 9432 and 9422 MiB.

### Polaron accounting

ElapsedRaw times allocated GPUs, including builds and failures, gives
31142 GPU seconds before relaxation. Final sacct for 3841393 reported
TIMEOUT at 3841 seconds. Total use was 31142 + 4 × 3841 = 46506 GPU
seconds (12.9183 GPU hours), leaving 54000 − 46506 = 7494 GPU seconds.
No retry was launched.

### Reproduction

Use the existing GPU build environment and the three case directories
under cases. Run from the remote project root on Open-SAI.
The native executable name in polaron.sbatch refers to the unmodified
1c3bf97 build. Submit each measurement separately within the allocation.

```bash
d=source/source_lcao/module_ri/streaming
python3 "$d/perturb.py"
sbatch "$d/build.sbatch"
# After GPU tests and compilation
sbatch --export=ALL,FORCE=0,STRESS=0 "$d/polaron.sbatch" bilateral BaTiO3-40 BaTiO3-40-dist
sbatch "$d/polaron.sbatch" bilateral BaTiO3-40-dist
sbatch --export=ALL,STRESS=0 --ntasks=8 --gpus-per-node=8 "$d/polaron.sbatch" native BaTiO3-40-dist
sbatch --export=ALL,FORCE=0,STRESS=0 "$d/polaron.sbatch" bilateral Tip Tim Op Om
sbatch --export=ALL,FORCE=0,STRESS=0 "$d/polaron.sbatch" bilateral strainp strainm translatep spinp
sbatch --export=ALL,FORCE=0,STRESS=0 "$d/polaron.sbatch" dunlap BaTiO3-40 BaTiO3-40-dist
sbatch --export=ALL,ABACUS_POLARON=bilateral "$d/stage2.sbatch"
sbatch -t 64 --export=ALL,ABACUS_POLARON=bilateral,RELAX_STEPS=2 "$d/stage2.sbatch"
```

Raw stdout, running logs, GPU and RSS samples and polaron_*.csv live in
/home/xjc/abacus-rirs-cp2k-runs. From that directory use the absolute
streaming directory as d. The force and FD comparison IDs are bound to
this experiment in polaron_results.py.

```bash
python3 "$d/polaron_results.py" 3837789 3840097 3840100 3840140 3840154 3840386 3840427 3840438 3840551 3840604 3841393
python3 "$d/stage2_results.py" 3840551-BaTiO3-135-dist
python3 "$d/stage2_results.py" 3841393-BaTiO3-135-dist
```

### BTO135 with a 3 × 3 × 3 k mesh

No multi-k benchmark was run. The measured Gamma dimensions are 2511 AOs
and 25110 points. The input geometry audit in polaron_translations.csv
counts directed center pairs at distances strictly below twice the
10 bohr AO cutoff. Since the cube side is 22.65 bohr and coordinates
are in the primary cell, any translation component outside [-1,1]
precludes overlap. All 27 translations have overlaps. There are
52947 atom pairs and 18481203 AO pairs including 14775 and 5130207
at the origin. Opposite translations have equal counts.

For the grid adjoint W(R) proportional to a spin sum of squared
projected density magnitudes, non-overlapping AO centers can still
couple through off-diagonal density blocks. The overlap mask guarantees
zero removable translations. With nonzero sampled occupied density
the central block is nonzero. Thus 1 to 27 blocks can be nonzero,
giving a block zero fraction between 0 and 26/27. Element sparsity
has no useful geometric guarantee. In a time-reversal symmetric case
W(-R) is related by transpose, so 14 representative blocks suffice
for storage with reconstruction. This symmetry alone still costs
65.77 GiB for dense W.

The storage model uses 2511 AOs
and 25110 points. In a real translation representation 27 dense D(R)
matrices per spin require 27 × 2511² × 8 bytes = 1.268 GiB. An AO
exchange Hamiltonian costs the same. The two-index grid kernel K(R)
and its force adjoint W(R) each require 126.84 GiB at 27 × 25110² × 8.
Complex storage doubles these figures. Current dense storage has zero
structural sparsity in D, K and W. The 72.2–75.3% local fit coverage
is a Z statistic. Numerical sparsity of individual translations is
unidentifiable after Gamma summation. At retained fractions fK and fW
the two grid arrays cost 126.84 × (fK + fW) GiB before indexing.
A pilot must histogram per-translation block norms and measure omitted
energy, force and stress versus a dense small-cell reference.

| dense real arrays | total host GiB | per 4-way rank GiB | per 8-way rank GiB |
|---|---:|---:|---:|
| D and AO Hamiltonian | 2.54 | 0.63 | 0.32 |
| grid K and W | 253.68 | 63.42 | 31.71 |
| single translation K and W | 9.40 | 2.35 | 1.17 |

These are array costs, excluding solver workspaces, replicated AO
samples, local fits and MPI buffers. Adding 26 K and 27 W arrays to
the four-rank Gamma summed RSS gives about 313 GiB before additional
density buffers. With eight ranks the same 249 GiB grid increment
applies and replication could double the 63.56 GiB base. Full residency
exceeds 16 GiB per V100 even on eight GPUs. Streaming one translation
at a time adds at most 2.35 or 1.17 GiB for two evenly distributed slabs
to a 9.20 GiB measured four-card device peak, assuming unchanged workspaces.

An independent dense replay model on four cards costs 27 × 436.31 =
11780 s for construction, 27 × 2.958 = 79.9 s per EXX update and
27 × 984.89 = 26592 s for derivatives. Ideal eight-way scaling halves
those figures. Reusing local fits may reduce construction. Phase transforms,
translation convolutions and MPI can increase costs. No k-SCF wall
time is established. A rough engineering estimate is 2–3 person-weeks
for translation-resolved AO, C/V and D transforms, 2–3 for distributed
slabs and screening, 3–5 for adjoints, image virials and regression.
Validate Hermiticity and small-cell finite differences before scaling.
