# Four-GPU BTO quadrature and compact AO support

All timings use Open-SAI 16V100, four V100s on one node, four MPI ranks,
seven OpenMP threads per rank and one OpenBLAS thread. The SCF cases use
nonmagnetic Gamma HSE, 100 Ry, 4.2 times the auxiliary mesh extent, alpha 6,
equilibrated regularization 1e-8 and a density threshold of 1e-8. See
[the adaptive derivation and original checks](REPORT_RAW3C.md).

## Fixed-density screening

Job 3863202 reuses the ideal BTO40 single-spin density from 3851724. Each row
of `grid_summary.csv` requires exactly ranks 0 through 3 of the same job,
grid, mapping, threshold and reuse state. Stage times below average the
four ranks. The total is the maximum time including MPI barriers. The
one-time interpolation grid, Fourier metric and whitening took 1.278,
23.966 and 0.607 s respectively. The metric inverse is applied through
the full whitening factor.

Starting with build 3863798, each rank accumulates its Fourier blocks on
the device and transfers the resulting matrix once. The reverse pass
uploads the complete metric adjoint once per rank. Radial splines are
shared by species. Job 3863849 measured 11.312 s for metric construction
and 0.546 s for whitening in the ideal cell. These setup costs are
separate from the recurring exchange times.

| 256 x 3470 stage, seconds | First | Reuse |
|---|---:|---:|
| Becke weights and coordinates | 6.078 | 0 |
| AO and screened auxiliary sampling in both passes | 132.985 | 133.004 |
| Forward projection and Y(D) | 27.484 | 27.541 |
| XD and unsquared Gram | 0.120 | 0.120 |
| Equilibration, fit and energy | 0.895 | 0.801 |
| Grid adjoint contractions | 32.061 | 32.099 |
| Matrix adjoint and AO gradient | 1.069 | 1.016 |
| Transfers, packing, collectives and other overhead | 5.726 | 5.666 |
| Total | 206.419 | 200.248 |

Sampling and contractions are separated by device synchronization. Matrix
products include blocking downloads. Reuse preserves the geometry, X,
whitening, quadrature coordinates and weights. AO and auxiliary values
stream in batches. A changed grid invalidates the quadrature cache.
The fixed-density table gives warm seconds per exchange and HSE exchange
differences against 256 x 3470 in meV per cell. Both maps integrate 0 to
10 bohr, using the midpoint of each interval in the transformed variable.

| Radial x angular | Cosine s | Cosine meV | Quadratic s | Quadratic meV | Cosine pruned s | Kept points |
|---|---:|---:|---:|---:|---:|---:|
| 40 x 302 | 8.479 | -115.308 | 9.778 | -117.602 | 8.390 | 219424 |
| 60 x 302 | 9.971 | -117.315 | 11.682 | -117.052 | 9.668 | 330688 |
| 60 x 434 | 11.965 | -43.347 | 14.207 | -43.203 | 11.433 | 473872 |
| 80 x 590 | 16.400 | -16.147 | 20.838 | -16.132 | 15.964 | 858736 |
| 100 x 770 | 22.860 | -6.619 | 29.559 | -6.603 | 22.094 | 1400144 |

The cosine mapping uses 5(1 - cos(pi t)) and the quadratic mapping uses
10 t squared. The unpruned grids already exclude exactly zero partition
weights. Discarding absolute quadrature weights up to 1e-12 changed the
cosine results by less than 0.000002 meV at this density. The fixed-density
change with angular order motivates testing more angular points with fewer
radial shells. This table alone cannot certify self-consistent forces.

## Full SCF comparison

Each configuration starts independently. The distorted cell inherits the
ideal interpolation offsets. The baseline for exchange timing is the
256 x 3470 run 3853790 at 199.9255 and 199.7556 s per update, including
assembling D and H. Energy references are the default LibRI pair 3837789
and forces use 3840100. Reported distortion errors are fitted minus
reference differences, each evaluated as distorted minus ideal. Each
final outer cycle must converge at its first inner step with density
residual below 1e-8. Timings excluding the first update are also recorded
in `production_scf.csv`.

| Job | Grid | Mean seconds ideal / distorted | Warm speedup ideal / distorted | Distortion error meV | Force max / RMS eV per angstrom |
|---|---|---:|---:|---:|---:|
| 3863462 | 60 x 434 | 10.190 / 10.295 | 19.63 / 19.40 | +8.179 | 0.022345 / 0.005184 |
| 3863667 | 80 x 590 | 15.176 / 15.012 | 14.65 / 14.65 | +4.167 | 0.010397 / 0.002433 |
| 3863849 | 60 x 974 | 14.098 / 14.103 | 14.19 / 14.18 | +1.255 | 0.002819 / 0.000804 |
| 3864210 | 60 x 1202 | 18.871 / 18.654 | 11.76 / 11.75 | +0.801 | 0.002692 / 0.000700 |

Job 3863462 used all AO columns. Job 3863667 included one extra dense
evaluation in the first update of each geometry. The compact and dense
evaluations at identical D differed by at most 5.69e-14 Ry in unscaled
exchange and 1.05e-11 in the unsymmetrized AO derivative. The fraction of
retained AO columns, weighted by quadrature points, was 98.09 percent.
The angular quadrature change dominates the observed improvement over
the preceding grid. The 80 x 590 pair still misses the 2 meV criterion.
The first two runs had zero process write_bytes increments in all recorded phases.

The selected 60 x 974 pair, with cosine mapping and 1e-12 pruning,
converged in 9 and 10 exchange updates with final first-step residuals
6.3116e-9 and 9.3595e-9. Energies were -28663.4761388614 and
-28662.7156775464 eV. The signed errors were -108.2331 and -106.9783 meV
per cell, or -0.09944 and -0.09828 mHa per atom. The distortion energy
was 760.461315 meV against 759.206470 meV for default LibRI. It meets
the 2 meV target and misses the 1 meV stretch target. The full means
including the first update give 14.18 and 14.16 times speedup. This job
used 568 x 4 = 2272 GPU seconds. Slurm batch MaxRSS was 21198612 KiB,
the sampled four-process RSS peak was 21754956 KiB, and the highest GPU
sample was 3048 MiB. Six-permutation symmetry residuals over 120 force
components were 0.000085155 max and 0.000025466 RMS in eV per angstrom.

The 60 x 1202 pair reached the 1 meV stretch target with 760.007587 meV
distortion energy. The full update speedups were 10.59 and 10.71 even
including the extra dense evaluations. Each first update agreed with its
dense reference to the displayed energy precision and 1.34e-15 in the
unsymmetrized derivative. Rank zero alone owned the fit. The measured
symmetry residual was 0.000085138 max and 0.000025465 RMS. Job 3864210
used 648 x 4 = 2592 GPU seconds. We used 60 x 974 for BTO135 to keep
the lower update cost while meeting the 2 meV criterion on BTO40.

## Compact support and measurement

For each quadrature batch, the largest distance to its central atom bounds
which periodic images may contribute AO values. The union of their AO
columns defines the gather and the reverse scatter. The explicit ionic
derivative uses the same mapping and image table. Screened auxiliary
functions retain their own radial support of about 42 bohr. The global
metric and fit adjoint retain every entry. Rank zero can own the
factorizations and broadcast the full responses while all ranks integrate.
The reciprocal step is 2 pi divided by the cubic cell edge. Increasing the
integer sphere radius from 68 to 102 for BTO135 preserves the physical
cutoff, including the phase derivatives.

Build 3864201 also bounds the list of auxiliary periodic images for
each batch. A retained image may still have exactly zero values at
individual points. In 3864210, all auxiliary columns had possible
support and approximately 64.7 percent of the original candidate images
were retained in the distorted cell. The column and image fractions in
`production_auxiliary.csv` are weighted by the number of points in each
batch. The same image list feeds forward sampling and both adjoints,
including the map back to the physical atom in the ionic derivative.
In this build the grid and interpolation derivatives finish before
broadcasting the full V adjoint. Their source arrays are released first.

The monitor samples GPU memory at 500 ms and the simultaneous RSS sum of
the four ABACUS processes about every 0.54 s. The latter may count shared
pages multiple times and can miss sub-sample peaks. Slurm batch MaxRSS is
reported separately. Each rank reads Linux process write_bytes at entry
and exit. Grid and reverse-grid passes nest within exchange or force,
so adding all phases would double count. This counter measures storage
writes charged to the process. Standard output passes through MPI and
the launcher, and monitoring CSV files are written by separate processes.
The axis-permutation check tests same-species symmetry and cannot detect
a common symmetric error.

## Distorted BTO135

The original 3 x 3 x 3 cell has a single Ti1 displaced along [111] and
six displaced neighboring oxygen atoms. Only those seven sites differ
from the nearest ideal fractional multiple of 1/6, checked modulo lattice
translations. This rules out a repeated five-atom distortion. The central
calculation explicitly requested forces. The two displacements change
only Ti1 by 0.001 angstrom along the normalized [111] direction, one in
each sign. Each run started a separate SCF and completed nine exchange
updates. The energy and force analyses validate the input positions,
final density residuals and every force label.

| Job | Ti1 offset, angstrom | Total eV | Final first-step residual | Seconds |
|---|---:|---:|---:|---:|
| 3864120 | 0 | -96723.24409170116 | 9.2904e-9 | 3466 |
| 3864534 | +0.001 | -96723.24316448237 | 9.2902e-9 | 2642 |
| 3864550 | -0.001 | -96723.24500212068 | 9.2906e-9 | 2623 |

The projected analytic force was -0.917874029 eV/angstrom. The negative
central energy derivative was -0.918819154 eV/angstrom. The absolute
difference was 0.000945125 eV/angstrom at this one step size. It narrowly
meets 0.001 for one direction. All 405 components were checked under six
axis permutations with a one-to-one species-preserving map. Deviations
from the group mean were 0.000116403 max and 0.0000289442 RMS, with
0.000196139 maximum spread in eV/angstrom. There is no matched native
LibRI reference for the 135-atom distortion. This test cannot measure
the absolute error of all 405 components against LibRI. The historical
bilateral run 3840551 is a different approximation.

The central run used build 3863940. The first density was evaluated twice,
with compact AO columns and with the full AO space. Unscaled exchange
differed by 4.55e-13 Ry, the largest discrepancy in the unsymmetrized AO
derivative was 4.50e-10, and the Euler residual was 1.44e-11. Slurm
recorded RIRS_SHARED_FIT=1. A single rank whitened the metric and solved
the full fit. Metric construction took 113.939 s and whitening 11.730 s.
The first doubled update took 407.033 s. The nine-update mean including
that check was 219.959 s and the remaining eight averaged 196.575 s.
The exchange force phase took 641.408 s including the ionic grid.
The point-weighted retained AO fraction was 55.4272 percent.

The displaced runs and the BTO40 60 x 1202 pair used the final build
3864201. This revision logs the fit owner on every rank, prunes only
provably unreachable auxiliary images by batch and reorders the force
temporaries. Both displaced runs retained 100 percent of auxiliary
columns and 60.3068 percent of candidate images. The central run used
pointwise support checks on the larger candidate list and evaluated
the reciprocal force before the grid force. The new force ordering was
exercised on BTO40. There was no second central BTO135 force calculation.

| Job | Slurm batch MaxRSS KiB | Sampled concurrent RSS KiB | GPU 0, 1, 2, 3 maxima MiB |
|---|---:|---:|---|
| 3863849 | 21198612 | 21754956 | 3048, 3046, 3046, 3046 |
| 3864210 | 21036392 | 21762356 | 2970, 2968, 2968, 2968 |
| 3864120 | 40653176 | 42017804 | 9314, 5046, 5046, 5046 |
| 3864534 | 38974792 | 35113812 | 9314, 4600, 4600, 4600 |
| 3864550 | 37324440 | 35141636 | 9314, 4600, 4600, 4600 |

Every rank measured zero storage write_bytes in the instrumented phases.
The central run has 132 records, covering 11 forward and 11 reverse
integrations, 9 full updates, 1 explicit ionic integration and 1 full
force evaluation per rank. Each displaced run has 108 records. The
native charge restart alone is 43955440 bytes per 135-atom case, recorded
separately from logs, eigenvalues, input summaries and monitor traces.
No exchange intermediate matrix files are needed.

## Capacity

For each five-atom formula unit the basis has 93 AOs, 558 interpolation
points and 563 auxiliary functions. Storage below is double precision,
rows times columns times eight bytes divided by 2^30.

| Atoms | AOs | Points | Auxiliary | G GiB | Y GiB | V GiB | X GiB |
|---:|---:|---:|---:|---:|---:|---:|---:|
| 40 | 744 | 4464 | 4504 | 0.148 | 0.150 | 0.151 | 0.025 |
| 135 | 2511 | 15066 | 15201 | 1.691 | 1.706 | 1.722 | 0.282 |
| 500 | 9300 | 55800 | 56300 | 23.198 | 23.406 | 23.616 | 3.866 |

At 500 atoms G, Y and V alone require 70.22 GiB. Even one of them exceeds
16 GiB on the factorization GPU. Each also exceeds the signed 32-bit count
range in MPI collectives and several dense indexing expressions. The
current implementation admits only BTO40 and BTO135 in this path. A larger
system requires tiled global solves, distributed storage and chunked
communication or large-count collectives. Compact AO batches alone do
not resolve these limits.

## Reproduction and accounting

The experiment builds used the Open-SAI ABACUS 3.11.0-beta15-auto
environment, CMake 3.31.6 and sm_70. Jobs 3863940 and 3864201 compiled
and ran test_becke and test_gpu, compiled fine.cu as a shared CUDA
library, and linked abacus_std_gpu. The tests cover Becke normalization
and derivatives, unique grid ownership, periodic support, GPU products,
regularized fitting, exchange and gradient finite differences. The SCF
jobs compile their own ABI-matched library for RIRS_LIB. The benchmark
is limited to the specified nonmagnetic cubic Gamma calculations and
does not validate stress, spin convergence or other materials.

The archived run directory contains grid_ranks.csv, grid_summary.csv,
production_sacct.psv and the production_*.csv tables. Use grid_results.py
with 3863202-dir and production_resources.py on the Slurm export and raw
monitor traces. Regenerate the SCF, force, finite-difference, support,
symmetry and write tables with the following arguments to production_results.py.

```text
3863462,60x434,40 3863667,80x590,40 3863849,60x974,40 3864210,60x1202,40 3864120,60x974,135 --fd 3864120 3864534 3864550
```

All 15 jobs in this experiment consumed 48344 GPU seconds, or 13.428889
GPU hours. This includes 34924 GPU seconds for the three BTO135 runs,
13052 for fixed-D screening and the four BTO40 pairs, and 368 for builds
including the failed build 3863357. Combined with the separately archived
485982 GPU seconds for the preceding adaptive study, the total is 534326
GPU seconds or 148.423889 GPU hours. No 500-atom job was submitted.
