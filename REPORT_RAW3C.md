# BTO40 raw three-center audit

## Follow-up quadrature experiment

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
