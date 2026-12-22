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
