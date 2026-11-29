# Experimental real-space separable RI exchange

This prototype fits ABACUS's existing localized RI coefficients to products of
numerical atomic orbitals evaluated at real-space points. It computes the
resulting HSE exchange matrix with FP64 cuBLAS and feeds that matrix into the
normal LCAO SCF loop. It is an additional approximation to LRI, and its accuracy
must be checked as the sampling space grows.

The scope is real Gamma-point, screened HSE, energy-only CUDA calculations.
Complex/k-mesh calculations, unfolded hybrid images, EXX symmetry reconstruction,
forces and stress are rejected when the prototype is selected. There is no
change to diagonalization, occupation weights, DMR or grid integration.

## Construction

Write the symmetric, periodically folded LRI coefficients as `C[P,mu,nu]` and
the auxiliary Coulomb metric as `V[P,Q]`. The fit is

```
C[P,mu,nu] ~= sum_l Z[P,l] X[mu,l] X[nu,l]
W = transpose(Z) V Z
K = X { W .* [transpose(X) D X] } transpose(X)
```

`X` contains normalized columns of sampled Gamma Bloch orbitals. Evaluation sums
all orbital images within the orbital cutoff, including for cells smaller than
the orbital diameter. Candidate points combine atom-centred shells and a
uniform Halton sequence. Pivoted Cholesky selects independent orbital-product
columns. A Gram pseudoinverse determines `Z`; projections are accumulated from
atom-pair blocks without constructing a global three-index coefficient array.
Periodic folding, additive MPI assembly and whole-block C/V/DM screening retain
the existing ordering and thresholds. The final spin and energy factors are
applied by the existing EXX caller.

Rank zero constructs the selected grid and fit once, then distributes the same
columns and coefficients on the EXX communicator. Each MPI rank owns rows of `W`.
Four DGEMMs and an elementwise CUDA kernel form its contribution to `K`. The
contraction includes host/device copies and a CUDA synchronization; MPI sums the
contributions and restores the existing atom-block exchange interface. Use one
visible GPU per local MPI rank as with GPU LRI.

## Private trial selection

No INPUT parameter or build option is added. A build with CUDA and GPU LibRI uses
these private environment variables:

- `ABACUS_RIRS_MODE=off` or unset: existing LRI exchange.
- `ABACUS_RIRS_MODE=gpu`: RI-RS exchange is used by SCF.
- `ABACUS_RIRS_MODE=verify`: SCF still uses RI-RS; also compute LRI exchange for
  the same density and print maximum-element and relative Frobenius errors.
  This diagnostic does not assert an application-specific accuracy tolerance.
- `ABACUS_RIRS_POINTS`: maximum sampling points per AO, integer 1–64, required
  when enabled. There is no generally validated default. The maximum is also
  bounded by the symmetric AO-product dimension. More points generally reduce
  fitting error, but can increase cost and ill-conditioning.

The `RI_RS_GRID`, `RI_RS_FIT`, `RI_RS_GPU` and `RI_RS_VERIFY` records distinguish
selection, retained fitting rank, actual GPU contractions and numerical checks.
Use `device_exx gpu`, `gamma_only 1`, `precision double`, `symmetry -1`, and
`cal_force 0` / `cal_stress 0` for the supported SCF path. Opt-in requests outside
the implemented scope fail rather than silently selecting the reference path.

## Limits and verification

This is a prototype, not an established reduction of memory or elapsed time.
It still computes the original LRI integrals during initialization. The auxiliary
metric and fitted coefficients are replicated across MPI ranks during setup;
orbital samples remain replicated during SCF. Selection and Gram-eigensolver
workspaces exist on rank zero. The effective interaction and GPU intermediates
are partitioned. The dense grid interaction has quadratic storage, and setup
cost can dominate a short SCF. Increasing the rank count does not remove
replicated storage. Sparse screened LRI can be preferable for large insulating
supercells.

The unit tests cover dependent/zero product columns, exact symmetric-product
reconstruction, uneven partitions including empty partitions, and GPU exchange
against an explicit four-index reference with fractional density entries.
`08_RI_rirs_gpu` runs the two-atom periodic Si HSE Autotest with two MPI ranks and
an energy reference from LRI. That small full-product-space case validates
integration; it is not evidence of useful compression or large-system scaling.
Convergence of energies and density matrices must be established separately
for each reduced sampling space. Nonzero-k, derivatives and production-scale
strong scaling remain future work.

The separable real-space fitting approach follows the RI-RS idea also used in
CP2K. This implementation refits ABACUS's localized RI reference and does not
port CP2K's global RI fitting, point optimisation or periodic GW/RPA algorithms.
