# BTO40 raw three-center audit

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
