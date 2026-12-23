# Variational RI-RS for periodic HSE exchange

This experimental CUDA path evaluates exchange, analytic ionic forces and stress
on a uniform Born-von Karman mesh. It requires a LibRI build, a single
untruncated screened Coulomb kernel, collinear spin (`nspin 1` or `2`),
and either the full mesh (`symmetry -1`) or time reversal (`symmetry 0`).
Use `cal_stress 1` with or without `cal_force`. Real Gamma BTO40 and
BTO135 cells retain their original implementation.

Build the sampling library from this directory with a CUDA architecture
matching the device. For a V100, use the following commands.

```sh
nvcc -O3 -arch=sm_70 -shared -Xcompiler -fPIC fine.cu -lcublas -o fine.so
export RIRS_LIB="$PWD/fine.so"
export ABACUS_POLARON=bilateral RIRS_RAW=II RIRS_ADAPT=1
export RIRS_ALPHA=6 RIRS_QUAD=256x3470
```

`RIRS_ALPHA` controls interpolation points per orbital. The hybrid fraction
comes from the EXX settings. `RIRS_QUAD` specifies radial and Lebedev counts.
For a common reference grid across small distortions of the tested diamond
Si and perovskite structures, set `RIRS_IDEAL=1`. The reference sites use
quarter fractions for diamond and two sites per perovskite period along
each lattice vector for the 5, 40 and 135 atom cells. Leave this setting
unset for unrelated structures. The force differentiates translations of
the selected points with their owner atom. Discontinuous changes in the
point selection between geometries are outside this derivative.

Use `gamma_only 0` for nonzero k. Set `exx_real_number 0` when a spin mesh
does not contain its time reverse. Complete uniform Direct lists, including
a single point away from Gamma, are supported. Arbitrary weighted lists and
space-group star restoration are outside this implementation. Check the
actual coordinates and weights in `KPT.info`. The line `RIRS_BLOCH` records
the number of unit cells, the mesh origin modulo the mesh step, the AO,
interpolation and auxiliary dimensions, and the number of image classes.
Unset `ABACUS_POLARON` to run native exchange.

## Conventions

For each spin, the input density already contains the k weights. With
spin multiplicity $g=2$ for a spin-degenerate calculation and $g=1$ for
a spin-resolved calculation, the native transform gives
$D_R=\sum_k P_k e^{-2\pi i k\cdot R}/g$. Time-reversed double-weight
stars are split once. The occupied density comes from the current orbitals
because a charge-mixing extrapolate can have negative occupations.

For a mesh shifted by $k_0$, multiply every block and orbital image by
$e^{2\pi i k_0\cdot R}$ before cyclic convolution. A zero-offset even
Monkhorst-Pack mesh can still have a negative boundary multiplier.
The fine grid combines only images with the same cell class and phase.
The Coulomb metric includes the full reciprocal sphere at each transfer
$q=k-k'$. The solve uses $Q_q=G_q+\lambda\,\mathrm{diag}(G_{R=0})$
and $Y_q=Q_q^{-1} B_q$. The exchange energy in Ry is

$$
-\frac{g}{N}\sum_{s,q}\mathrm{Re}\,\mathrm{tr}
\left(Y_q^\dagger G_qY_q V_q^{-1}\right).
$$

A real representation of the complex linear maps doubles the trace.
The reverse pass accounts for this factor, both solves, the diagonal
regularizer, the metric, the moving AO and auxiliary samples and the
Becke partition. At fixed lattice vectors the image phases are constant.
Remove the gauge from the Hermitian exchange derivative before assembly.
Twisted or complex blocks go directly through `add_Hexx` with the positive
Bloch phase and one hybrid fraction. Real periodic blocks use the native
real-space fold. The two assembly routes are exclusive.

At fixed fractional positions and reduced k, a deformation F sends cell
rows to A F^T and each wavevector K = G+q to F^-T K. The phase stays
constant. The grid points follow their owner with fixed Cartesian offsets.
Contract each grid gradient with its own image separation before folding,
including translations of the owner itself. Both real columns of each
complex Fourier sample contribute radial, angular, kernel and inverse
square root volume derivatives. K = 0 contributes only the volume term.
The code sums all transfers once, including self-inverse q, with the
same inverse-metric adjoint and trace weight as the force.

`RIRS_STRESS_RAW_RY_BOHR3` reports the nine row-major exchange entries
before symmetrization and hybrid scaling. The driver receives the symmetric
part of -dE/dF divided by the cell volume. For finite differences keep
the selected Cartesian offsets and the integer reciprocal sets fixed.
A simple shear x' = x + h y uses -dE/dh divided by the volume, with no
extra factor of two.

## Measurement and limits

Each rank owns a subset of the q solves. The complex density, coarse
Gram and right-hand-side arrays still scale linearly in the number of
cells on each rank. The phase table is quadratic in that number. Fine
orbital batches can be reused within a geometry, subject to a device
memory budget. Large meshes can be much slower than native exchange.
Converge the AO and auxiliary bases as well as both quadrature dimensions.
The global variational fit and native local RI can differ even on a dense
grid.

`RIRS_IO` records phase, rank, local elapsed seconds and the change in
Linux process `write_bytes`. Use the maximum rank time for each exchange
and average across calls. Grid records are nested and can have group-local
rank numbers. The counters do not measure total application output or
physical writes to a network filesystem.
