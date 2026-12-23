# BTO40 raw three-center audit

## GPU accounting for the adaptive experiments

The raw allocation ledger is
`/home/xjc/abacus-rirs-cp2k-runs/adaptive_ledger.psv`.
ElapsedRaw times allocated GPUs includes retries and incomplete runs.
Through 3860438 the cost was 387198 GPU seconds (107.555 GPU hours).
The final single-loop job 3861068 used 6174*16 = 98784 GPU seconds.
The total for this ledger is 387198 + 98784 = 485982 GPU seconds
(134.995 GPU hours). The ledger includes failed and cancelled jobs.

| work | GPU seconds |
|---|---:|
| fixed density and electronic derivatives | 6223 |
| three pairs of full SCFs | 54000 |
| force builds, three force checks and adaptive translation | 38817 |
| default and extended native translation attempts | 10880 |
| spin builds and initial failed launch | 998 |
| spin separate loops, 4*9014 + 16*14326 | 265272 |
| isolated restart check | 11008 |

## Constrained collinear spin on distorted BTO40

Both spin calculations use nspin 2 and nupdown 2 on the original
distorted cell, alpha 6, Gaussian width 0.015 Ry, Broyden charge
mixing 0.4 and magnetic mixing 1.6. This tests a prescribed magnetic
excitation. It does not establish the unconstrained ground state.

Job 3855506 used full outer replacement on four GPUs and timed out
after 9014 seconds. At outer step 20 the energy change was 0.00461344 eV,
inner residual 5.72e-9, total/absolute moments 2 and 2.20683 muB.
The spin-up gap grew from 0.0174 to 0.6015 eV from steps 10 to 13,
while the spin-down gap fell from 2.7894 to 0.0448 eV. The inner
residual stayed below 1e-8. Gap changes suggest frontier level
rearrangement. The original run did not print band occupations.
Its two-channel charge restart contains 465301 G vectors, with
no matching wavefunctions, density matrix or Fock checkpoint.
It can initialize charge but cannot resume the hybrid outer iteration.

The control 3857817 started again from atomic charge and changed
exx_mixing_beta to 0.8. In a separate loop, Exx_Info passes this
coefficient to Mix_DMk_2D::set_mixing_plain. prepare_exx_density
splits the mixed matrices into spin channels before the adaptive fit.
The first exchange update uses the unmixed initial density.
The 16-GPU run agrees with four GPUs at this step to 4.5e-9 eV in
total energy and the printed EXX is identical at -950.4872990501 eV.
Job 3857795 had stopped before grid exchange at the previous rank
guard. Only the adaptive branch now allows variable rank count.
The 4464 offsets were transferred before the spin SCF.
Both GPU count and mixing changed. At outer step nine, the 16-GPU
control has delta 0.00188961 eV versus 0.00158172 on four GPUs.
The first update logs both sampled offsets (0 and 163840) for all
40 atoms. The unique atom point counts sum to 16751803, implying
1040 batches of up to 16384 points each per pass. Atom ownership
is cyclic, giving three atoms each on ranks 0 through 7 and two
on ranks 8 through 15. Only the sampled offsets are logged.
The spin-down gap dropped from 2.74336 eV at step 14 to 0.05025 eV
at step 15 and reopened to 0.56851 eV by step 29. Occupation of
spin-down band 160 fell from 0.51831 at step 14 to 0.23768 at
step 19 and 0.03516 at step 29. The spin populations remain 161
and 159. Free energy kept decreasing during this rearrangement,
from -28660.679638 eV at step 14 to -28660.988002 eV at step 29.
See adaptive_spin.csv and adaptive_spin_bands.csv in the runs directory.

The separate LCAO exchange loop tests convergence of the inner SCF
on its first iteration after updating exchange. Here scf_thr is 1e-8
and scf_ene_thr is -1, disabling the alternative energy criterion.
The loop can also exit at exx_hybrid_step 100 regardless of residual.
Only the former constitutes density convergence. Slurm timeout is
independent of both. The CSV reports the first and last inner
residual and number of inner steps for every completed outer step.

3857817 reached the 100-update cap. Its last first-step residual
was 4.71202e-6, still 471 times the target. It took eight inner
steps to reach 5.12346e-9. The final outer change was 7.73454e-6 eV.
The last free energy -28661.0260072739 eV and mixed EXX
-954.0095238619 eV are unconverged. Any forces from this step
are excluded from acceptance. The fixed moment is 2 muB per
cell and the absolute moment is 2.21193 muB.

Step 51 still needed eleven inner iterations. Its first residual
4.63707e-5 was down from 6.27213e-5 at step 46. A constant geometric
ratio of 0.9414 would require another 140 steps, exceeding both
the remaining 49 steps and the wall time at that checkpoint. This
is an extrapolation only.

Restart options were checked against the run directory and source.
3857817 also has only the charge restart. Source inspection finds
that the adaptive update fills the same replicated Hexxs consumed by
exx_iter_finish. With out_mat_exx 1 17 and out_app_flag 0 the CSR
writer filters by 2D owner, drops entries of magnitude up to 1e-10
and writes each spin separately on the first inner step. The R-space
OperatorEXX reader for init_exx=file requires both spin files and
uses the mixed E_exx header from the first.

### Measured restart check

Job 3859878 used the same geometry, nupdown 2 and scf_thr 1e-8.
The three stages in paired.py with RIRS_TEST_CASE=spin-restart
were each capped at one exchange update. adaptive_restart.py
compares the writer's last frozen-exchange solve with each reader's
first inner solve, before any further update. The charge-only and
charge-plus-EXX directories both point read_file_dir to the writer.

| stage | first residual | inner steps | total eV | mixed EXX eV |
|---|---:|---:|---:|---:|
| write | 0.0168398 | 19 | -28660.4115820591 | -950.4872990501 |
| both | 4.90714e-6 | 4 | -28660.4115820591 | -950.4872990501 |
| charge only | 0.0220044 | 21 | -28659.2048448175 | 0 |

Both CSR reads and the binary charge read are confirmed in the
reader log. Across 194 bands per channel the maximum eigenvalue
and occupation discrepancies after reloading all three files are
5.874e-7 eV and 2.427e-8. Populations remain 161 and 159.
The charge-only reader starts semilocal, 1.206737 eV above the
source. The test checks observables, without an elementwise
comparison of the entire Hamiltonian. Neither outer step nor
mixer history is restored. The single-update cap precludes a
converged hybrid result. See adaptive_restart.csv. The isolated
test used 16*688 = 11008 GPU seconds.

### Single-loop spin control

After 3857817 completed at the iteration limit, job 3861068 loaded
the three matching files from 3859878-write. No data from 3857817
entered this restart. Both CSR paths and the binary charge path
were confirmed in running_scf.log. With exx_separate_loop=0 the
first four iterations under frozen exchange reproduced the source
free energy of -28660.4115820591 eV at residual 1.84491e-9.
The following SCF uses the native charge mixer and updates adaptive
exchange at every electronic step. See adaptive_spin_direct.csv
for the two phases. In adaptive_spin_bands.csv the signed index is
negative during this initialization and positive during single-loop
updates. The run keeps the same electron count, magnetic constraint,
geometry, smearing and 1e-8 density threshold.

The direct residual fell from 1.80919e-3 at update 1 to 3.16309e-4
at update 8. It rose from 1.10734e-4 at update 13 to 1.47713e-4 at
update 16 before dropping to 4.90790e-5 at update 19. The two
populations then summed to 161 and 159, with spin-down occupation
0.55174 on band 160 and absolute magnetization 2.09673 muB.

The owner stopped spin verification. Slurm recorded 3861068 as
CANCELLED after 6174 seconds. At actual update 47 the residual
was 5.62713e-6, above 1e-8. The 47 updates had maximum absolute
spin-channel Euler discrepancy 8.442e-12 Ry. Occupations summed
to 161 and 159 with absolute moment 2.09891 muB. The electronic
identity was verified, but this spin test did not reach hybrid
self-consistency. No spin energy or force is accepted.

## Adaptive ionic derivatives at alpha 6

The reverse pass differentiates the atom-attached samples, AO and
potential values at moving quadrature nodes, normalized Becke weights
and reciprocal metric phases. ABACUS supplies the remaining terms
including Pulay forces. Adaptive stress is disabled.

On distorted BTO40, job 3854616 gives Ti1x +0.0048649128 eV/Angstrom.
Independent converged SCFs 3854617 and 3854618 at +/-0.001 Angstrom
give +0.00439850919 by central difference. The absolute discrepancy
0.000466404 passes 0.001. This checks one component at one step.
Against default LibRI 3840100, all 120 components give maximum
0.0029076039 and RMS 0.00070474244 eV/Angstrom, within 0.02 and 0.01.
See adaptive_fd.csv and adaptive_forces.csv in the runs directory.
The three four-GPU runs used 4*(2622+2184+2176) = 27928 GPU seconds.

### Rigid translation of distorted BTO40

All 40 atoms move by +0.023 Angstrom in x. The script checks both
geometries, the 100 Ry cutoff, 100^3 charge grid, SCF threshold 1e-8,
Gamma real HSE settings and convergence. Default native LibRI uses
extent 1.5 and the adaptive fit uses 4.2. E_exx is the final mixed
exchange contribution printed in eV. All differences are shifted
minus original. For the last row the two force changes are subtracted
component by component before taking their maximum and RMS.

| method and jobs | total meV | EXX meV | force max eV/Angstrom | RMS eV/Angstrom |
|---|---:|---:|---:|---:|
| adaptive 3854616, 3855505 | -4.844854 | -0.847679 | 0.0131528682 | 0.0058905158 |
| LibRI 3840100, 3856422 | -4.817591 | -0.829374 | 0.0131238440 | 0.0058749657 |
| adaptive minus LibRI | -0.027263 | -0.018305 | 0.0001130388 | 0.0000244243 |

The two methods share most of the drift. This subtraction cannot
isolate the source of the shared error or remove changes in the
self-consistent density. A native 4.2 control exhausted 120 GiB
in 3856437. The 240 GiB retry 3856636 on the original geometry
diverged from 0.160 to 93.716 eV outer differences and was stopped.
No matched 4.2 native force pair is available. Job 3840154 used an
earlier fit with forces disabled and is excluded.

Reproduce from the runs directory with the streaming script
`adaptive_forces.py 3854616 3854617 3854618 3855505 - 3856422-translatep`.
The energies and 120 component differences are in
adaptive_translation_energy.csv and adaptive_translation_residual.csv.

## Adaptive fit

All six four-card SCFs converged, with 9 ideal and 10 distorted
updates. Errors relative to default LibRI pass 0.1 mHa/atom and
5 meV/cell. The values below come from adaptive_scf.csv and
adaptive_steps.csv in /home/xjc/abacus-rirs-cp2k-runs.

| job | alpha | ideal eV | distorted eV | errors mHa/atom | difference error meV | mean update s |
|---|---:|---:|---:|---|---:|---|
|3853790|6|-28663.473494307|-28662.71386171737|-0.097008 / -0.096616|0.426120|199.93 / 199.76|
|3853874|8|-28663.47409028383|-28662.71444816604|-0.097555 / -0.097155|0.435648|219.98 / 220.35|
|3853877|10|-28663.47415789145|-28662.71451692773|-0.097617 / -0.097218|0.434494|245.40 / 245.04|

Alpha 6 has up to 21 negative modes below -1e-8 with minimum
-0.00046658 in the distorted geometry. Both larger grids have none.
The paired runs cost 4*(4070+4456+4974) = 54000 GPU seconds.

The first-density native replay 3853406 gives raw Ry -279.648413485799
at extent 1.5 and -279.654106631580 at 4.2. Using reconstructed C
instead gives -279.648411386815 and -279.654104532637. Relative to
these last two, global V on the same C differs by about -0.1191
and -0.1013 mHa/atom. Default LibRI remains the acceptance reference.

For A=X D X^T and G=A elementwise squared, solve
(G+lambda diag(G)) Z=Y U diag(v^-1/2) with V eigenpairs U,v.
The tested scalar F=tr(Z^T G Z) has raw closed-shell energy -2F Ry.
The adjoint solve uses G Z and includes the diagonal regularizer
derivative. Four ranks retain V whitening and partition points per
geometry. Forward and reverse passes regenerate AO and potential
samples per block. The first alpha 6 update took 204.28 seconds.
For the 3851724 original D the F derivative at step 1e-5 differed
by 4.10e-4 with an explicit inverse. Whitening reduced this to
1.54e-8 and the Euler residual to 5.68e-14. See direction.csv,
native.csv and combined.psv under 3852374-fixed. Through 3853665
the diagnostic jobs used 6223 GPU seconds including failed compilation.

## Occupied-space and overlap controls

Ideal BTO40 jobs 3852374 and 3852508 reused 3851724 C and the
five-site translated grids with lambda 1e-8. No SCF ran. For 7440
and 8928 points respectively, 2754 and 3335 were outside the cell.
The maximum discrepancy over all 744 columns between X and the CUDA
Phi sampler was 2.72005e-15 before folding and 2.04359e-15 after
folding into the 15.1 bohr cube. This tests the combined image sums,
real harmonics, normalization and Hermite interpolation at these points.
The check uses the same image list with 10 bohr AO support.

| basis | alpha | max packed error | relative F | cross eV | quadratic eV | total vs global V eV |
|---|---:|---:|---:|---:|---:|---:|
|744 AO|10|0.022030623006160432|0.00425657|-1.451261|-0.072692|-1.523953|
|744 AO|12|0.022020300768462064|0.00423401|-1.766798|-0.066030|-1.832828|
|160 occupied|10|0.000756125|0.000133334|0.00007768|-0.00003355|0.00004414|
|160 occupied|12|0.000419104|0.000067754|0.00003179|-0.00001218|0.00001961|
|744 orthogonal|10|0.0297841|0.00739386|-0.002582|-0.345388|-0.347971|
|744 orthogonal|12|0.0284208|0.00627787|-3.739771|-0.273340|-4.013111|

The previous 14-significant-digit norm.csv maxima agree with the
17-digit replay. Zero-based (m,n,P) are (88,88,1674) on Ti atom 9
and (4,4,1506) on Ti atom 8, both s channels. Exact and fitted
values are 2.76126813 and 2.73923750, then 2.76095970 and 2.73893940.
Diagonal pairs contribute -0.123215 and -0.145193 eV, off-diagonal
pairs -1.400738 and -1.687635 eV. The packed index is
m(m+1)/2+n+12880P. Off-diagonal entries carry sqrt(2) for ranking.

Occupied Y uses the packed grid pair matrix transposed times direct B.
Expanding B gives the weighted integral of the elementwise square
of Xocc Phiocc^T. The Gram uses squared Xocc Xocc^T entries.
Full orthogonalization uses X S^-1 Phi^T with no dropped S modes
(minimum 7.55632e-5). The occupied improvement exceeds what changing
the full-space metric achieved here. C^T S C agrees within 3.84e-7.
The global V offset of -0.1191 mHa/atom versus native remains.

test_occ_response.py checks an occupied-space directional variation.
Frozen Z and density-updated Z give -322.263 and +283.540 respectively,
each within 3e-8 relative of its own finite difference. Updating Z
requires differentiating both the right-hand side and regularized
Gram. Freezing the initial projector instead defines a different
functional, with reference-orbital response required for ionic forces.
No self-consistent energy or force conclusion follows yet.

Run fixed.sbatch with RIRS_FACTORS=1 and RIRS_OCC=1, adding
RIRS_ORTH=1 for the control. Run occ_results.py in
/home/xjc/abacus-rirs-cp2k-runs/3852374-fixed with 3852508-fixed
alongside. See points.csv, top.csv, pairs.csv, occ.csv and account.psv.
Mode 0 is AO, 1 occupied and 2 full orthogonal. The two single-card
jobs used 361+353=714 GPU seconds.

## Fixed density contraction and error decomposition

Job 3852161 reused 3851724 Cocc and regenerated the same ideal
five-site translated grids before any SCF iteration. Both contractions
use single-spin D=C C^T, double occupation and a mixed Ry prefactor
of -2 times 0.25. The old Dspin discrepancy of 5.49e-8 is separate.
One calculation forms the packed occupied products times Z explicitly.
The other contracts the elementwise square of X D X^T with the
V-eigenbasis columns of Z. Across 40 combinations the maximum
absolute and relative differences are 1.223e-13 Ry and 1.746e-15.
Maximum decomposition residual is 4.823e-14 Ry.

With delta = fitted B minus direct B, the cross and quadratic columns
use the common prefactor times 2 <B,delta> and <delta,delta> in
the inverse V metric. At lambda 1e-8, full V, direct -69.92163131148 Ry:

| alpha | fit Ry | cross Ry | quadratic Ry | cross eV | quadratic eV | total error eV |
|---|---:|---:|---:|---:|---:|---:|
|10|-70.0336397942|-0.10666573|-0.00534276|-1.451261|-0.072692|-1.523953|
|12|-70.0563416983|-0.12985724|-0.00485314|-1.766798|-0.066030|-1.832828|

| alpha | raw Gram minimum / condition | equilibrated minimum / condition | Z Frobenius | relative B Frobenius | max absolute B error |
|---|---|---|---:|---:|---:|
|10|3.6881e-9 / 2.279e9|5.7059e-7 / 9.382e7|4200.48|0.00425657|0.022031|
|12|3.2352e-9 / 4.400e9|1.4100e-7 / 4.297e8|2550.60|0.00423401|0.022020|

Of the packed entries, 39655032 have absolute direct value below
1e-12. Their maximum absolute errors are 0.0035174 and 0.0012606.
Among the rest the maximum componentwise relative errors reach
1.757e9 and 1.744e8, sensitive to small denominators.

Relative thresholds 1e-10, 1e-8, 1e-7 and 1e-6 drop 0, 66, 204 and
457 modes. Direct shifts are 0, 0.256, 1.733 and 17.712 meV.
At default lambda the last threshold changes the same-threshold
fit error by only 0.485 and 0.465 meV. The linear term dominates.
Increasing lambda to 1e-4 changes the full-spectrum errors to
-1.452710 and -1.986249 eV. Neither scan removes the bias.
This tests the contractions on one semilocal density only.

Run fixed.sbatch with RIRS_FACTORS=1, then factor_results.py in
/home/xjc/abacus-rirs-cp2k-runs/3852161-fixed. See scan.csv for all
energies and closures, gram.csv and norm.csv for diagnostics and
account.psv for Slurm records. Failed compile 3852139 plus 3852161
cost 14+394=408 GPU seconds, leaving 852 of 1260 and 21992 overall.

## Ideal BTO40 first semilocal density

Job 3851724 stopped at the first converged semilocal density after
13 iterations (DRHO 5.1054e-9). Native LibRI ran once at extent 1.5.
No hybrid SCF iteration or native 4.2 control was run. All entries
below use a 0.25 exchange fraction, with raw Ry also retained in CSV.

| method | mixed Ry | mHa/atom | vs native eV | vs native mHa/atom | vs global V eV |
|---|---:|---:|---:|---:|---:|
|LibRI|-69.91210337|-873.901292|0|0|0.129636|
|global V|-69.92163142|-874.020393|-0.129636|-0.119101|0|
|global SVS|-69.92009844|-874.001230|-0.108778|-0.099938|0.020857|
|II 10|-70.03363990|-875.420499|-1.653589|-1.519207|-1.523953|
|II 12|-70.05634180|-875.704273|-1.962464|-1.802980|-1.832828|

For this density the larger shift occurs in the grid fit. The global
comparison also includes the native and extended potential difference.
The diagnostic uses five independent site grids translated eight ways,
unlike independent selection at all 40 sites. It cannot establish
relaxed HSE errors or a unique cause. The two alpha grids and direct
integrals use the same quadrature and potential tables with separate
sampling passes. Occupied pairs use 12880 rows weighted by sqrt(2)
off diagonal and a raw energy factor of -2 in Ry.

The saved single-spin D was factored in eight translation sectors
with 20 occupied states each. Reconstructed C C^T differs from D
by at most 5.49245e-8. Numerical AO overlap gives max abs C^T S C
minus identity 3.83619e-7 and twice its trace 319.999999774.
The direct and fitted methods use this common symmetry-restored C.
Native used D before restoration. Dspin.bin and Cocc.bin are native
FP64 column-major arrays of shapes 744 by 744 and 160 by 744 in
/home/xjc/abacus-rirs-cp2k-runs/3851724-fixed. Run fixed_results.py
there to validate the output of fixed.sbatch and generate pbe_fixed.csv.
The single V100 used 479 GPU seconds including compilation, leaving
1080-479 = 601 in this step and 22879-479 = 22400 overall.

## Native density availability

Job 3837789 retained neither AO density matrices nor LCAO coefficients
for either geometry. The case output directories contain a scalar charge
restart, eigenvalues and occupations, logs and metadata. DMK, DMR and
LCAO wavefunction output were disabled. No matching orbitals or density
matrices were found in the independent run archives. Job 3835398 maps
to the excluded rirs4563 project in Slurm. Its inputs and density are
unverified, so it cannot be substituted.

Each Gamma occupation list has 160 doubly occupied states (320 electrons,
nspin=1). For spin-summed D=2 Cocc Cocc^T, the intended tests are
Cocc^T S Cocc=I, Tr(DS)=320 and D S D=2D. Without the occupied
coefficients the scalar density restart cannot certify these identities
or recover the original nonlocal exchange contraction. A closed-shell
pair sum uses one copy per ordered spatial pair before HSE mixing.
The saved SWEEP native values multiplied by 0.25 agree with the last
printed E_exx within 7e-8 Ry. The latter values are -70.0962875132
and -70.1080523376 Ry, giving -160.068649 meV distorted minus ideal
from the printed eV columns. The native convolution extent was 1.5,
omega was 0.11 inverse bohr. No 4.2 native control was available.

No fixed-D global RI or path II energies were obtained. The relaxed
SCFs below cannot separate global and grid errors. No new SCF or GPU
job was launched. The 2160 GPU second allocation and 22879 overall
remain intact. See fixed_native.csv and fixed_account.csv under
/home/xjc/abacus-rirs-cp2k-runs.

## Path II potential check

The ideal-cell check contracts the periodic plain auxiliary functions
with the periodic native screened potential on the 10 bohr 256 x 3470
Becke grid. Five site contributions and eight translation permutations
reconstruct all 4504 squared entries. Each axis includes images from
-4 through +4. The 52.04 bohr maximum center distance for a contributing
image is below the 60.4 bohr minimum displacement of the next image
shell relative to wrapped centers. Production uses the same sampler.

| job | extent multiplier | radius bohr | max Ba row error | Ti | O |
|---|---:|---:|---:|---:|---:|
|3847625|3.5|35.02|5.81059e-4|6.94341e-4|2.90207e-4|
|3849840|4.2|42.04|1.16168e-5|6.23068e-6|2.90762e-6|

Only 4.2 passed the 1e-4 gate against the radius-68 reciprocal V.
The tighter 1e-6 goal was missed. The probe reports counts at 1e-6
in CELL_V column three. The Ba s boundary magnitude fell from
7.5170e-6 to 2.4095e-8. A separate distorted full-matrix check was
not performed. Use raw.sbatch with RIRS_PERIODIC=1, RIRS_VCHECK=1,
RIRS_RAW=II, RIRS_FINE=1 and RIRS_EXTENT set to the table multiplier.
For paired.sbatch omit the probe flags, keep RIRS_EXTENT=4.2 and
set RIRS_ALPHA to 10 or 12.

## Path II full SCF on four V100s

All four calculations converged with final DRHO below 1e-8. The 7440
or 8928 ideal offsets were transferred in memory per atom. The radius-68
V retained all 4504 modes with minima 4.760819e-6 and 4.847929e-6.
The kernel was Z V^-1 Z^T. No eigenvalues of -H_exx fell below -1e-8
in any of the 9 ideal or 11 distorted updates per alpha.

| job | alpha | geometry | total eV | signed error mHa/atom | build s | mean EXX s | minimum -H_exx |
|---|---:|---|---:|---:|---:|---:|---:|
|3849897|10|ideal|-28665.18947839161|-1.673539|164.972|0.216919|8.27087e-6|
|3849897|10|distorted|-28664.44634180313|-1.688303|166.116|0.213694|8.59793e-6|
|3850175|12|ideal|-28665.47485341358|-1.935722|176.575|0.275285|7.75770e-6|
|3850175|12|distorted|-28664.74415260818|-1.961912|173.229|0.275498|8.00148e-6|

Relative to native LibRI at 759.206470 meV, the distortion energies
743.136588 and 730.700805 meV have errors -16.069881 and -28.505664
meV per cell. Both energy gates fail. The differences from path I are
under 0.08 meV per cell. Neither comparison isolates global RI bias.

In /home/xjc/abacus-rirs-cp2k-runs run test_fourier.py and
raw_results.py 3849897,II,10 3850175,II,12 from the streaming source
directory using absolute script paths. Outputs are screened_scf.csv
and screened_steps.csv. Probe records are probe_3847625.csv and
probe_3849840.csv. Slurm screened_account.psv gives
220+163+4*(565+582) = 4971 GPU seconds, leaving 2229 of 7200
and 22879 of 27850 overall. No forces were run.

## Path I fine-grid full SCF on four V100s

Both alpha values fail the energy gates. All four calculations converged
with final DRHO below 1e-8, using 9 ideal and 11 distorted exchange updates.
The native local LibRI reference (3837789) is -28663.36790575735 and
-28662.60869928750 eV, giving 759.206470 meV per cell for distorted
minus ideal. Signed errors include the unmeasured global RI baseline
shift relative to local LibRI.

| alpha | geometry | total eV | error mHa/atom | build s | mean update s | minimum -H_exx |
|---:|---|---:|---:|---:|---:|---:|
|10|ideal|-28665.17936541650|-1.664248|99.720|0.233|7.89354e-6|
|10|distorted|-28664.43615272838|-1.678942|98.851|0.223|8.22239e-6|
|12|ideal|-28665.46473668359|-1.926428|109.641|0.278|7.45244e-6|
|12|distorted|-28664.73396337066|-1.952550|108.046|0.277|7.69605e-6|

The distortion energies are 743.212688 and 730.773313 meV. Errors
are -15.993782 and -28.433157 meV. No exchange eigenvalue fell below
-1e-8 in any update. Build times take the maximum over ranks.
Production used radius 68 for reciprocal V with minima 4.76082e-6
and 4.84793e-6. Native M minima were 1.23419e-5 and 1.24774e-5.
Neither metric lost any modes at the relative 1e-10 inverse threshold.

Path I uses 256 cosine radial nodes to 10 bohr and 3470 angular nodes,
with a 25 bohr partition neighborhood. Four ranks divide the reciprocal
vectors and distribute grid owners cyclically. CUDA batches of up to
16384 nodes sample periodic functions and contract the weighted square
on device. Two points per atom were checked against CPU sampling in
each run within 1e-8. Full distorted M and endpoint integrals were
not independently revalidated. The ideal offsets (7440 or 8928)
were sent in memory to the corresponding distorted sites.

After build.sbatch, run paired.sbatch with RIRS_FINE=1, RIRS_RAW=I
and RIRS_ALPHA set to 10 or 12. Run raw_results.py 3846660,I,10
3846741,I,12 in /home/xjc/abacus-rirs-cp2k-runs to check the logs
and regenerate fine_scf.csv and fine_steps.csv. The ledger is
fine_account.psv. Build 3846648 and the two pairs consumed
48 + 4*(437+443) = 3568 GPU seconds, leaving 5459-3568 = 1891
for this allocation and 31418-3568 = 27850 overall. That leaves
only 143 GPU seconds above the measured alpha 10 pair for the
longer-range screened basis. Path II and forces were not run.

## Reciprocal metric audit

Ideal BTO40, 15.1 bohr cube, volume 3442.951 bohr cubed. The Gamma
transform uses ABACUS real harmonics, Simpson integration on the native
radial mesh with rab, spherical Bessel functions, 4 pi (-i)^l and
exp(-i G.R). One representative of each nonzero +/-G pair contributes
twice with real and imaginary columns. The same columns divided by
sqrt(volume) give M and, weighted by the square root of
4 pi (1-exp(-G^2/(4 omega^2)))/G^2, V. The zero mode uses pi/omega^2
at omega=0.11 inverse bohr. The 25 percent exchange factor is excluded.
No eigenvalue clipping is applied. Rank counts magnitudes above
1e-12 times the largest eigenvalue.

| integer radius | G max | max abs M minus native | max abs V change | V minimum |
|---:|---:|---:|---:|---:|
|16|6.658|0.70955|initial|2.25908e-6|
|24|9.987|0.09847|0.14231|3.99746e-6|
|32|13.315|0.001221|0.01051|4.75323e-6|
|40|16.644|1.63134e-6|7.95968e-5|4.76070e-6|
|52|21.637|4.42399e-7|4.35259e-8|4.76080e-6|
|68|28.295|6.86942e-8|8.27512e-9|4.76082e-6|
|80|33.288|1.54527e-8|7.34701e-10|4.76082e-6|
|100|41.610|3.76800e-9|1.60433e-10|4.76082e-6|
|120|49.933|3.76801e-9|9.49729e-12|4.76082e-6|

M and V both have rank 4504 and zero negative eigenvalues at every
radius. The final M change is 1.47107e-9. The maximum discrepancy
plateaus near 3.77e-9 over the last two radii. The 1e-12 agreement target
was missed. Radial integration and native table error remain unresolved.
At radius 120 the spectral condition numbers are approximately
1.40e6 for M and 9.29e8 for V. This check constrains
normalization, phase and indexing errors independently of the V table.

The old V has 310 strictly negative modes, minimum -9.357365,
maximum asymmetry 4.97e-14 and max absolute difference 7.40916 from
the reciprocal matrix. The convolved Ba s function still has magnitude
0.390902 at the 15 bohr boundary. Changing only exx_ccp_rmesh_times
to 3 extends the boundary to 30.02 bohr and reduces this to 0.00023536.
V then has 16 negative modes, minimum -0.002593 and maximum entry
error 0.00135645. Both table ranges (25 and 40.02 bohr) fit within
the enumerated +/-4 cells per axis. The radius experiment implicates
convolution truncation as the dominant cause. Residual errors remain.

## Periodic grid

The probe uses the actual ideal structure and the compact pair switch
of the SCF implementation. Five sites represent eight translations
each. For a grid sphere of radius R, centers beyond 2R+5 cannot
affect any surviving weight with a 2.5 bohr switch. Localized test
integrals sum translated copies of a fixed pair, keeping the two
orbitals on the same translated pair. The first four functions give
16 matrix elements per species. The fine probe adds a last-index test.

| radius | radial x angular | volume error | max on-site M sample | max plain endpoint | max screened endpoint |
|---:|---:|---:|---:|---:|---:|
|7|40 x 302|5.90017|0.002492|1.64e-5|5.10e-4|
|10|40 x 302|5.90551|0.007718|1.64e-5|5.11e-4|
|10|80 x 590|0.77503|3.05e-4|1.71e-6|6.59e-5|
|10|128 x 1202|0.04931|2.53e-5|1.03e-7|4.13e-6|
|10|192 x 2030|0.003774|1.74e-6|7.44e-9|3.38e-7|
|10|256 x 3470|0.0001483|6.53e-8|2.91e-10|2.10e-8|

The first two rows use uniform midpoints. Subsequent rows use
r=R(1-cos(pi u))/2 and the corresponding Jacobian.

Job 3846313 checked complete on-site blocks and all auxiliary and AO
indices on one directed representative bond per species at 256 x 3470.
All 351 AO products per bond were checked against Matrix_Orbs21.
The screened reference shares the native radial truncation. Agreement
with that reference does not establish the long-range accuracy of V.

| center | M entries | max M | entries per endpoint table | max plain | max screened |
|---|---:|---:|---:|---:|---:|
|Ba to O|35344|2.7360e-7|65988|1.7362e-9|4.7679e-8|
|Ti to O|28224|1.4507e-7|58968|3.0022e-9|6.0585e-8|
|O to Ti|4761|7.0561e-8|24219|1.7013e-9|6.0223e-8|

Job 3846432 formed the complete Gamma M from periodic auxiliary sums
on the same 10 bohr cosine grid. The five representative site Grams
were translated by the eight Ba-site permutations before comparison
with the native image sum. All 20,286,016 entries passed 1e-6.
The maximum absolute errors by row species were Ba 3.09248e-7,
Ti 3.20671e-7 and O 9.57806e-8. This translation reduction is specific
to ideal BTO40. No distorted-grid check was made.

## Scope and accounting for the reciprocal audit

At the earlier audit stage the reciprocal implementation was a diagnostic. The SCF kernel then
used the old metric and coarse grid. No new SCF, exchange spectrum,
alpha trend or force result is claimed. The tighter reciprocal M check
remains open. The 396 GPU seconds for five sites include build and
startup. Scaling that entire time by 40/5 gives a rough 3168 GPU seconds
per distorted geometry for a comparable grid pass. Two independent
distorted passes alone would project to 6336 GPU seconds, above the
5459 remaining here. This is a planning estimate, not a lower bound.
Sharing sampled blocks across alphas and distributing the reciprocal
Gram would be needed to reduce the risk of running out of time.

All jobs used one paid V100. Including the failed compile, the charge
was 45+197+281+298+398+343+394+495+694+396 = 3541 GPU seconds.
9000-3541 = 5459 left in this step and 34959-3541 = 31418 overall.
Raw records are in /home/xjc/abacus-rirs-cp2k-runs/fourier_account.psv
and probe_JOBID.csv there. Run streaming/test_fourier.py with that
directory as working directory. Use raw.sbatch with RIRS_RAW=I and
RIRS_FOURIER=1 for the reciprocal probe, adding RIRS_HIGH_G=1 for
80/100/120 or RIRS_EXTENT=3 for the longer convolution. For the grid
use RIRS_PERIODIC=1 with RIRS_FINE=1 and either RIRS_ALL=1 for all
endpoint channels or RIRS_CELL_M=1 for the full periodic overlap.
Allow 22 minutes for the high-G job and 35 minutes for grid probes.

## Earlier coarse-grid SCF experiment

All eight SCFs completed on four V100s. None passed the gate.
The new path samples periodic AO and auxiliary image sums, contracts
X times Phi transpose on GPU, squares each entry before multiplying
by the quadrature weight and contracts the result with the sampled
auxiliary functions. The 1e-8 diagonally regularized grid solve uses
all points. No three-index tensor or intermediate grid file is written.
The 32 rank-local build write_bytes deltas were zero. The EXX path
uses no FFT. Ideal per-atom grid offsets were transferred in memory
to the corresponding distorted atoms without rounding or optimization.

Probe 3845510 used three O sites at the origin and 3.775 bohr along
x and y. At 320 radial midpoints and 5810 Lebedev directions the
maximum error versus Matrix_Orbs21 for the first auxiliary and the
first four by four AO block was 2.57e-11 for plain and 3.06e-11
for screened orbitals. Third-site values 0.00010493549390 and
0.00957137018486 changed by less than 3e-13 from 2030 directions.
This isolated probe uses a distance-scaled Becke switch. The periodic
SCF screen uses a compact 2.5 bohr switch and 40 by 302 nodes per
atom up to 7 bohr. Its quadrature accuracy is unverified. The probe
does not validate every species, channel or periodic grid. The
raw_results.py test checks explicit ordered pairs against packed
double-weighted pairs and the factorization including image cross terms.

| job | route | alpha | ideal error mHa/atom | distorted error mHa/atom | distortion error meV | build seconds ideal/distorted |
|---|---|---:|---:|---:|---:|---:|
|3845667|I|10|-1.5610|-1.2721|314.48|44.47/44.21|
|3845668|I|12|-1.9123|-1.6741|259.28|46.67/45.92|
|3845554|II|10|-705.73|-854.49|-161925|64.25/63.36|
|3845669|II|12|-706.46|-855.29|-161994|66.50/66.65|

Signed errors use the local LibRI totals from 3837789. The global
RI baseline without the grid fit was not independently measured.
These differences combine the baseline, grid fitting, numerical
quadrature, spectral handling and SCF response.
Mean EXX time including diagonalization was about 0.22 s at alpha 10
and 0.28-0.29 s at alpha 12. Increasing alpha worsened absolute errors.

The native assembled V was indefinite with minimum -9.357/-9.346
and maximum 4397.16/4397.58. Route II kept only eigenvalues above
1e-10 times the maximum, dropping 310/308 of 4504 modes. The retained
condition number is bounded by 1e10. No untruncated condition number
was recorded. Route I kept V as assembled between two M inverses.
M had no dropped modes and condition numbers 1.396e6/1.381e6.
Across updates the minimum of minus H reached -0.14939 in I, with
up to 30 eigenvalues below -1e-8. II had no such negative eigenvalues
despite its large energy errors. Neither the origin of the indefinite
metric nor the large II bias has been isolated. Step 2 was withheld.

Run raw.sbatch for the probe, build.sbatch for compilation and
paired.sbatch with RIRS_RAW=I or II and RIRS_ALPHA=10 or 12.
Under /home/xjc/abacus-rirs-cp2k-runs, raw3c_3845510.csv contains
the probe rows. Columns are tag, radial, angular, index, integral,
reference. Indices 32 and 33 have no reference. raw_results.py
extracts raw3c_scf.csv and raw3c_steps.csv from the eight directories.
The Slurm ledger raw3c_account.psv gives 89 + 2 x 80 + 4 x 1512 =
6297 GPU seconds, including 6208 for Step 1B. The continuation cap
has 41256 - 6297 = 34959 GPU seconds left.

## Original provider audit

Step 1 stopped at the integral provider on 75f1713. No GPU job was
submitted. Previous use remains 12734 GPU seconds. The explicit
11.46 GPU-hour continuation cap allows 41256 seconds, ten seconds
less than the arithmetic remainder of 54000 minus 12734.

## Native coverage

In source/source_lcao/module_ri/lri_cv.cpp lines 98-103 the first
orbital in the three-index table is abfs_ccp, the potential-convolved
auxiliary. Lines 387-399 form the same-site integral before applying
the inverse and half weight. Lines 430-443 form the two endpoint
integrals and pair metric. The two orderings change which AO shares
the auxiliary site. Neither supplies an independent third site.
matrix_orbs21.hpp lines 13-59 accept only tauA and tauB. The gradient
and cal_overlap_matrix_all use that same two-position provider.
Matrix_Orbs22 also accepts just two positions.

Route II can reuse the endpoint short-range blocks. Route I would
need unconvolved auxiliaries for the overlap and M. Both need
T(P,A,B) for P distinct from A and B in the global fit. In particular
the missing terms contribute to the grid projection even before
applying V inverse or M inverse V M inverse. Pair-local LibRI solves
each endpoint metric separately. Padding the raw tensor with zeros
and applying a global inverse defines a different approximation.
A spectral cutoff cannot recover missing input channels.

## Reproduction

Run python3 source/source_lcao/module_ri/streaming/test_raw3c.py
/home/xjc/abacus-rirs-cp2k-runs/cases from the repository root.
The CSV is /home/xjc/abacus-rirs-cp2k-runs/raw3c_geometry.csv.
For unordered distinct AO atom pairs and a third atom in the primary
cell, 8807 ideal and 8177 distorted triples place the third center
within both 10 bohr AO spheres. These are geometric witnesses only.
No periodic copies were counted. The synthetic Gaussian example
shows that such an integral can be nonzero and that removing it
changes a two-channel inverse-metric contraction. No physical BTO
integral magnitudes or accuracy bounds follow from the toy model.

The next implementation dependency is a three-position provider,
for example direct local quadrature of both AOs against the auxiliary
or its convolved potential, validated against endpoint integrals.
No M or V spectrum, alpha scan, SCF trajectory, grid optimization,
force, translation or spin validation was produced. The gate is
unevaluated and Step 2 was not started.
