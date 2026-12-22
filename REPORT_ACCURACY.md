# BTO40 accuracy experiments

The real Gamma test uses 744 AOs with symmetry disabled and 25% HSE
exchange. Acceptance requires both absolute SCF errors at most 0.1
mHa/atom and distortion error at most 5 meV per cell. The preferred
limits are 0.05 mHa/atom and 2 meV.

## Dunlap diagnostic

In 3840604 the minimum outer changes were 4.685e-6 eV on iteration
36 (ideal) and 8.409e-5 eV on iteration 20 (distorted). The last
changes grew to 0.08305 and 4.80943 eV. The ideal run reached its
iteration cap. The distorted run timed out on iteration 87.

The native LRI_CV same-center branch stores half a coefficient.
Each directed block belongs to its first atom. Projecting C plus its
transpose against identical real AO factors yields twice the directed
projection. The gradient differentiates both factors. The small GPU
test perturbs the symmetric off-diagonal pair with a directed block.

Job 3844528 replays the converged native density through the same
rounded-grid builder and update as the SCF path. The independent scalar
contracts projected C with VZ and subtracts the bilateral quadratic form.
For the one-spin half density D, the variation is 2 Tr(H dD).
The perturbation is symmetric with entries sin((i+1)(j+1))/744 and
step 0.001. The spectrum is that of minus the symmetrized exchange
Hamiltonian in the original AO coordinates. Negative eigenvalues
signal loss of positive semidefiniteness. They do not by themselves
identify the unstable SCF mode.

| native density | scalar FD | analytic | max asymmetry | min eig(-H) | negative count |
|---|---:|---:|---:|---:|---:|
| ideal | 0.1859872275 | 0.1859872173 | 0 | -0.001005566 | 13 |
| distorted | 0.1923491542 | 0.1923491529 | 0 | -0.000860312 | 15 |

The scalar and trace energies agreed within 1e-6 Ry. This test
supports the implemented derivative along the tested direction.
It does not establish equivalence to the native four-index tensor.

| bilateral error in meV/cell | ideal | distorted | distorted minus ideal |
|---|---:|---:|---:|
| native density and transferred grid | 1881.518410 | 1880.730527 | -0.787883 |
| native density and rounded grid | 1881.518410 | 1914.947264 | 33.428854 |
| relaxed density and rounded grid | 1597.805633 | 1655.456939 | 57.651306 |

Rounding and reselection contributed +34.216737 meV. Relaxation
contributed +24.222452 meV. Both grid variants used 13 bohr support.
The relaxed totals are from 3840097 against 3837789. The replay
reproduces the earlier transferred-grid difference to 0.002 meV.

## Representative clusters

The CP2K grid_objective routine in ri_rs_grid_optimization.F uses
normalized three-center errors on representative clusters. This branch
uses the regularized coefficient error for the central RI atom with AO
neighbors through 1.4 times the nearest distance. This is a surrogate
for the integral objective. Grid coordinates are bounded within 0.25
bohr per component of the pivoted initial grid. The Python parent
uses SciPy L-BFGS-B for up to 25 iterations, checking a centered
directional derivative before optimization. Cartesian offsets are
shared by species, passed in memory and reused on the distorted cell.
The global spin-independent fit and the local objective use the same
diagonal regularizer. Optimized-grid ionic derivatives are disabled.

## Full SCF gate

| job | alpha | lambda | ideal mHa/atom | distorted mHa/atom | distortion meV |
|---|---:|---:|---:|---:|---:|
| 3844640 | 10 | 1e-8 | 4.511307 | 4.553978 | 46.44556 |
| 3844981 | 10 | 1e-6 | 3.568633 | 3.618192 | 53.94183 |
| 3844978 | 12 | 1e-8 | 2.899872 | 2.938761 | 42.32889 |
| 3845053 | 14 | 1e-8 | 1.815192 | 1.783888 | -34.07229 |
| 3845054 | 16 | 1e-8 | 1.952582 | 1.957801 | 5.68123 |

All five bilateral runs failed the absolute and differential gates.
For alpha 16 the Ba/Ti/O local objectives decreased from
0.148854/0.041831/0.015304 to 0.138970/0.038403/0.011241.
These improvements do not predict the global energy. A single O
orientation for three inequivalent bond axes is a limitation.
For alpha 14 and 16 the initial owned pool was too small. Jobs
3844979 and 3844980 failed before SCF. Refinement now increases the
radial count only when needed. The GPU test checks Voronoi tie ownership.

For coarse and fine product maps Bc and Bf, the symmetric nested
approximation is Bf V Bf^T minus (Bf-Bc) V (Bf-Bc)^T.
It requires the mixed contraction on the same density. Independently
optimized grids are not nested, and subtracting relaxed SCF totals
cannot measure this correction. No nested SCF result is claimed.

Optimized Dunlap job 3845177 used alpha 16 and lambda 1e-8.
The ideal outer change bottomed at 2.28175228e-5 eV on update 25
and rose on eleven successive updates to 6.48718203e-5 eV.
I cancelled this trial after observing the reversal. It does not
establish eventual divergence. There is no converged ideal or distorted
Dunlap pair. The hard gate failed and Stage 2 was not launched.
The Tyagi 2612.18643 text was not independently verified in this run.

## Reproduction and accounting

Use the Open-SAI build environment described in REPORT.md and set
d=source/source_lcao/module_ri/streaming from the project root.
Run sbatch --export=ALL,RIRS_REPLAY=1 "$d/paired.sbatch" for the
two native replays. Once built, sbatch "$d/accuracy.sbatch" 16 1e-8
bilateral runs a shared-offset pair. Substitute dunlap for the final
argument to test the robust update. The driver requires SciPy 1.13.1
from conda/anaconda3. GPU tests passed in 3844594 and 3845034.

Raw logs and accuracy_*.csv are in /home/xjc/abacus-rirs-cp2k-runs.
Use replay_results.py 3844528, accuracy_results.py 3840604 3845177,
and scan_results.py with one job,alpha,lambda,method argument per row.
The reference polaron_scf.csv belongs to the preceding campaign.
Slurm accuracy_account.psv includes the failed compilation and both
candidate failures. Total use was 4 x 3135 + 2 x 97 = 12734 GPU seconds
(3.5372 GPU hours). The remaining allowance is 54000 - 12734 = 41266
GPU seconds. All submitted jobs reached terminal states.
