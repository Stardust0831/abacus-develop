# Adaptive RI-V stress and charged BTO

All jobs ran on Open-SAI 16V100 in the isolated directory
`rirs-233-dc38c64b`. The matching local archives are in
`/home/xjc/abacus-rirs-cp2k-runs/stress-polaron-233`.

## Analytic cell derivative

The cell rows transform as A F^T at fixed fractional atom positions.
The interpolation offsets are Cartesian vectors attached to their atoms.
The Becke radial and angular nodes also translate with their atom, so the
radial Jacobian stays fixed. A point at R_a + u evaluated against an
image R_b + T has displacement R_a + u - R_b - T. Its variation is
delta F times (R_a - R_b - T). The implementation contracts this
separation with the sample gradient and the analytic partition-weight
gradient before folding periodic images onto the same physical atom.
This includes self-image stress. Bounds on the integer translations use
the norms of the dual lattice vectors and apply to sheared cells.

The global fit, equilibrated regularization and inverse-metric response
reuse the force adjoint. A reciprocal vector q transforms as F^(-T) q.
For one real or imaginary Fourier column chi with radial transform f,
angular function Y and scale S = sqrt(multiplicity K(q^2)/volume), its
fixed-fractional derivative is

```text
d chi / d F_ij = -q_i [ S phase (f' q_j Y / |q| + f d_j Y)
                         + chi q_j d ln K / d(q^2) ] - delta_ij chi / 2.
```

The two phase variations cancel exactly. The zero vector contributes
only the volume term. Radial values and derivatives use the same cubic
Hermite polynomial on a 0.003 bohr^-1 grid with spherical Bessel values
and slopes at the knots. Solid-harmonic gradients on the unit sphere
are projected tangentially. The full metric adjoint multiplies chi before
the stress contraction. The native force/stress driver supplies the
hybrid fraction once, and retains the usual nonexchange and Pulay terms.

## Strain checks

The neutral distorted BTO40 cell has volume 3442.951 bohr^3. Jobs 3866884,
3866885, 3866886, 3866887 and 3866888 used the center, xx+, xx-, xy+ and
xy- cells respectively. The shear is x' = x + h y, with h = +/- 0.0001.
Both stresses use (E_minus - E_plus)/(2 |h| volume), converted from
eV/bohr^3 to kbar by 10812.0309575774. The force convention is positive
compression. Only the six independent entries of the symmetric part
enter the constitutive response.

All five jobs use alpha 6, cosine 60 x 974 quadrature, weight threshold
1e-12, global shared fit and extent 4.2. Keeping the plane-wave shell
fixed required ecutwfc 100.012 Ry and ecutrho 400.048 Ry. The original
100 Ry unstrained reference and all five runs have a 100^3 FFT grid and
465301 density plane waves. All fits keep the same 658213 reciprocal
half-space indices through radius 68. Each job transfers the same 4464
Cartesian offsets from the undeformed ideal cell. The archived digests
in strain_scf.csv verify this independently of point ordering assumptions.
All five cases converged at the first inner step of hybrid update 10.

The four- and eight-GPU native stress attempts exceeded their memory
allocations. The 16-GPU run 3866805 reached the trial limit of 25 hybrid
updates with first residual 7.46e-8. The declining residual justified a
longer run at the unchanged threshold. That trial saved only charge, so
the reference started independently. Initial adaptive attempts with a
stale translation unit were stopped or failed before validation. Only
the binary rebuilt in 3866848 was used for the five verified strain
calculations.

The fine Becke quadrature retains only nonzero contributions above
the pruning threshold. Its point counts in center, xx+, xx-, xy+ and
xy- order are 1061957, 1062005, 1061811, 1061916 and 1061917. They vary
with the physical partition even though the interpolation offsets and
reciprocal indices remain fixed. The one-sided xy difference is compared
with the symmetrized analytic tensor.

The independent default LibRI stress run 3867015 converged on outer
update 73 with first density residual 9.1389e-9. It used 16 V100s and
568 s. The five fit jobs used four V100s each. The largest off-diagonal
asymmetry in the native table was 1.373e-6 kbar. The fit returns the
symmetric stress. The comparison uses the native upper triangle.

| Component | Fit kbar | LibRI kbar | Fit minus LibRI | Central difference | Fit minus difference |
|---|---:|---:|---:|---:|---:|
| xx | -60.824426 | -60.162858 | -0.661568 | -60.910052 | +0.085626 |
| xy | 0.156951 | 0.160728 | -0.003778 | 0.145770 | +0.011181 |
| xz | 0.157192 | 0.160730 | -0.003537 | | |
| yy | -60.823844 | -60.162859 | -0.660985 | | |
| yz | 0.156585 | 0.160730 | -0.004144 | | |
| zz | -60.824057 | -60.162860 | -0.661196 | | |

The two self-consistent central differences pass 0.2 kbar at this strain
size. The approximately -0.661 kbar diagonal offset to native LibRI
remains. The other four components were checked against LibRI only.
The mean diagonal fit-minus-native shift of -0.66125 kbar combines
+9.88379 kbar in the exchange term with -10.54504 kbar in all remaining
terms. These differences compare two independently converged densities.
They include electronic relaxation. They do not isolate a fixed-density
exchange error, and the diagonal shift cannot be attributed to noise.
To regenerate the tables run stress_results.py in the run archive with
arguments 3866884 3866885 3866886 3866887 3866888 3867015.

## Charged localization protocol

The distorted template retains its off-center Ti1. Six oxygen neighbors
move radially from the corresponding ideal Ti site by 0.09 angstrom.
The initial moment is +1 on Ti1 and zero elsewhere. Both spin channels
are free, with one extra electron, 321 total for the small cell. The
Hartree G=0 convention supplies the uniform background. No finite-size
electrostatic correction is included. Native and fit use auxiliary mesh
extents of 1.5 and 4.2 respectively. Local moments are reported from
Mulliken up minus down populations. They need not equal the total spin.

Job 3866731 hit 25 native outer steps at the default Gaussian width of
0.015 Ry. The first-step residual rose from 2.52e-7 at update 19 to
9.11e-5 at update 25. Spin-down bands 161 and 162 split by 0.01994 eV
had populations 0.52744 and 0.47235. The width was 0.204 eV. The final
Mulliken values of -0.99991 total and -0.69528 on Ti1 are diagnostic
only. The reduced width in 3867194 and 3867195 is 0.0005 Ry.

Job 3866741 reached 25 fit updates at 0.015 Ry. Its first residual
was still 4.80e-6, net moment -0.99996 and Ti1 -0.83275. Both broad
smearing trials use the earlier cubic binary. Neither is a force reference.

At 0.0005 Ry both methods settled at +1 total spin. The native first
residual fell from 1.2257e-5 to 1.1211e-5 over updates 20 to 25.
Extrapolating this ratio over another 55 updates would leave 4.2e-6.
The fit fell from 1.8611e-5 to about 1.77e-5 between 14 and 18.
The two slowly moving separate loops were stopped after preserving
individual charge plus spin-resolved HSE matrices in snapshot-3867194
(native, 30) and snapshot-3867195 (fit, 18). Each was copied after the
inner loop finished, before the next EXX matrices were emitted. Readback
validates geometry, K point and INPUT including spin, width and extent.
It restores neither the prior step counter nor the mixing history.
3867717 and 3867896 use these independent snapshots with single-loop
mixing. On 3867717 frozen EXX reached 6.89e-10 in four steps. The
first actual hybrid update had residual 9.9747e-6.

The native run 3867717 dropped below 6e-7 at update 17 and stalled
for the following 25 steps. The fit 3867896 failed with a GPU Cholesky
error during update 8. In single-loop Broyden mixing an extrapolated D
can leave the positive semidefinite cone. The Cholesky failure alone
does not establish the spectrum of D. No regularization threshold was
changed. Native 3867969 started from the same native snapshot with
charge and magnetization coefficients both 0.4 and a history of 24
instead of 8. It stalled, then improved late, reaching 3.61e-8 on step
93. It exited at the 100-step cap with residual 8.27e-8 and an explicit
nonconvergence message. Its Ti1 moment of 0.82079 is diagnostic.
3868535 read the complete final triplet from 3867969 and returned to
unmixed separate-loop updates at the original threshold.
It converged after six frozen steps followed by four actual hybrid
updates. The last update used one inner step at 9.71676e-9. Energy was
-28650.96182278708 eV. Mulliken moments in Bohr magnetons were +1.0 in
total, +0.82078458 on Ti1, and at most +0.16148280 on any other Ti.
The two channels contain 161 and 160 occupied bands respectively.
Their gaps are 1.15440 and 2.91402 eV. The final force table contains
all 120 components.

The optional RIRS_MIX_OPERATOR path uses ABACUS Broyden on the two
complete exchange operators in one vector, keeping the occupied D from
each inner solution for all quadrature and adjoint evaluations. The
first step with residual below threshold on a mixed operator triggers
another physical exchange build. Only a first-step solution on the
physical operator qualifies. Energies during extrapolation are excluded.
The first test 3868195 used the original fit snapshot at update 18.

A separate anisotropy check used x/y/z oxygen shifts of 0.10/0.09/0.08
angstrom in 3868084 and 3868085. The native first density residual rose
from 2.2580e-5 at update 11 to over 2.6e-5 at update 25, when the energy
change was 9.47e-5 eV. Its matched triplet was preserved before stopping.
This geometry is distinct from the equal-breathing pair.
3868085 also stalled, and was stopped after its 25th update. On the
equal-breathing branch 3868195 fell to 7.53e-7 at step 10 but then
oscillated up to 2.12e-4 at step 25. It was stopped for lack of progress.

## Charged BTO40 comparison

The comparison concerns a single local solution of the two methods.
To select the same orbital branch, 3868692 read the matched charge and
both spin operators of converged native 3868535 at startup. The physical
fit was then rebuilt on the 4.2 mesh. No spin populations were fixed.
The calculation does not demonstrate independent cold-start localization
of the fit or uniqueness of this state. It used build 3868165, in which
an unsuccessful physical confirmation could return to mixed operators.
The mixed first residual passed 1e-8 on steps 11, 14 and 18. Physical
checks on 12, 15 and 19 gave 3.2364e-8, 3.3530e-8 and 2.0456e-8.
Step 25 was explicitly physical. It coincided with the iteration cap,
but met the actual criterion independently in one step at 7.21676e-9.
The final energy change was 1.69967e-6 eV relative to the preceding
extrapolation. No energy threshold was substituted for density convergence.

| Observable | Default LibRI 3868535 | Adaptive 3868692 |
|---|---:|---:|
| Total eV | -28650.96182278708 | -28651.07309817952 |
| Occupied up, down | 161, 160 | 161, 160 |
| Spin gaps up, down eV | 1.15440, 2.91402 | 1.15353, 2.91917 |
| Total moment in Bohr magnetons | +1.00000 | +1.00000 |
| Ti1 | +0.820785 | +0.833002 |
| Next largest Ti (Ti2) | +0.161483 | +0.164999 |
| Final allocation seconds | 196 | 1123 |

The fit-minus-native total is -0.11127539244 eV or -0.102232 mHa/atom.
The largest absolute Mulliken difference is 0.0122171 on Ti1, with
RMS 0.00232610 over all 40 atoms. Moments extend onto neighboring
sites. The Ti1 moment is below one Bohr magneton in both solutions.
The maximum absolute force difference is 0.00370849 eV/angstrom at O1z,
with RMS 0.000891343 eV/angstrom across all 120 Cartesian components.
These meet both the 0.01 maximum and the 0.005 RMS targets. No rotation
of axes, relabeling of atoms or spin reversal was applied. To reproduce
the full component tables use charged_results.py with arguments
3868535-native 3868692-BaTiO3-40-dist --output . in the archive.

## Charged BTO135

Job 3869082 uses the same 0.09 angstrom breathing and width 0.0005 Ry,
with an independent atomic initialization at 1081 electrons. The
four-card allocation is 60 GiB in total and the queue limit is four
hours. Build 3869020 remains on physical operators after first switching
back for confirmation. Charge and both EXX files are requested as
restart material outside the instrumented compute phases.

The cold run started at +1 on Ti1. The free-spin semilocal stage
changed to net -1 and the hybrid updates preserved this sign.
The first physical update took 397.174 s for exchange and 250.25 s
for 17 inner steps. The first density residual fell from 1.9302e-2
to 1.1166e-8 on step 11, then rose to 3.4037e-8 on 16. After a drop to
2.0630e-8 on 17 it rose again to 2.1817e-8 on 18. Updates 2 through
18 used mixed operators. None qualified. The first job was stopped
at 9849 s to avoid exhausting its allocation while extrapolating.

Each of snapshot-3869082-step{1,7,12,18} contains its own charge and
two spin matrices. The matrices were written before the inner loop
and the charge after it converged. They were copied together before
the next matrix write. Only step 1 contains a physical operator.
Step 12 was the closest saved candidate to the local residual minimum
on 11. The subsequent increase shows why a low mixed residual alone
cannot be used to accept the result.

Job 3872937 started on four V100s from the matching step-12 triplet.
The allocation of 130 minutes allows ten approximately 445 s updates,
restart overhead and about 1300 s for the two-spin force calculation
based on the previous neutral result. The run uses the same binary,
cell, quadrature, threshold, electron count and spin freedom. It omits
RIRS_MIX_OPERATOR and uses the separate loop with exx_mixing_beta 1.
All newly built operators use physical D. The four frozen startup
steps (last residual 2.3881e-9) do not count as physical updates.

3872937 completed normally in 2020 seconds. The first freshly built
two-spin physical operator took 392.967401 seconds and the next density
evaluation took 14.25 seconds. Its residual was 8.52666e-9 in one inner
step, below 1e-8 before the ten-update limit. The change from the frozen
initialization was 1.16992916e-6 eV. The two Euler residuals were
-2.16e-12 and +2.19e-11 Ry. The analytic exchange force took 1294.06609 s.

The final energy is -96711.15134333985 eV with 540 occupied up and
541 occupied down bands. The Mulliken sum is -1.00000000 Bohr magneton,
with -0.78930070 at Ti1. The next largest absolute Ti moment is
0.06027480 at Ti2. The observed spin reversal is retained in the tables.
All 135 atomic moments and all 405 Cartesian forces were matched against
the actual STRU and checked for finite values and unique labels. The
largest force component is O11y at -1.072510757 eV/angstrom. Net
Cartesian forces are within 5.1e-10 eV/angstrom of zero. With the
--collinear option, bto_force_symmetry.py gives RMS 2.92523e-5 and
maximum 1.18820e-4 eV/angstrom relative to the six axis-permutation
mean, with largest spread 1.94273e-4 eV/angstrom. This is a spatial
self-check only. There is no native 135-atom charged force reference.

## Resources and archive

| Job | Slurm state | s | batch MaxRSS KiB | Four-process RSS KiB | Samples | Device peaks MiB |
|---|---|---:|---:|---:|---:|---|
| 3869082 | CANCELLED after diagnosis | 9849 | 41248212 | 37442368 | 18195 | 9314, 4600, 4600, 4600 |
| 3872937 | COMPLETED | 2020 | 40090944 | 38954400 | 3688 | 9686, 5046, 5046, 5046 |

Both allocations used four 16 GiB V100s and 60 GiB total host memory.
The largest batch MaxRSS was 39.34 GiB. The maximum concurrent sum of
four process RSS samples was 37.15 GiB. These are different measurements.
The GPU and RSS monitors sampled approximately every half second, so
brief peaks can be missed. The monitor initially assumed a fixed binary
name. Empty RSS sample fields for older BTO40 runs are unavailable data.

All measured write_bytes deltas are zero for every rank in both BTO135
jobs. Each rank supplied 36 forward, 36 reverse and 18 exchange records
in the first allocation. In the second it supplied four forward, four
reverse, two ionic, one exchange and one force record. This covers
360 + 48 phase records with nested intervals. It excludes the regular
logs and restart outputs. The last charge restart is 69072776 bytes
and the EXX files are 184685544 and 184696074 bytes on disk. These
are file sizes, not cumulative device writes.

The BTO135 path took 9849 + 2020 = 11869 allocated seconds, including
initialization, the interrupted attempt and verification. The charges
are 39396 + 8080 = 47476 GPU seconds, or 13.187778 GPU hours. Other
item 233 work used 89217 GPU seconds. The 34-job total including all
builds, failed jobs and diagnostics is 136693 GPU seconds, or 37.970278
GPU hours. Independent PR verification in pr8650-ctx6d70 consumed
872 GPU seconds (0.242222 GPU hours) separately.

The archive contains sacct.psv, ledger.csv, write_bytes.csv, all 34
Slurm logs, the strain CSVs, charged_trace.csv, charged_bands.csv,
charged_moments.csv, charged_forces.csv and charged_summary.csv. Failed
and cancelled runs without a final table are marked interrupted in
the trace summary and differentiated by job in ledger.csv. Diagnostic
energies at iteration limits are excluded from the force comparison.
Matched triplets remain in the isolated Open-SAI directory. Build
3871391 recompiled the experiment after guarding the CUDA-only mixer
access for other builds. It passed the Becke and GPU tests, compiled
fine.cu and linked the full GPU program. The production BTO135 pair ran
the previously frozen build 3869020. No CPU-only build was run.
