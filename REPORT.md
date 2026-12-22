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
