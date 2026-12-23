# Variational RI-RS for periodic HSE exchange

This experimental CUDA path evaluates exchange and its analytic ionic forces
on a uniform Born-von Karman mesh. It requires a LibRI build, a single
untruncated screened Coulomb kernel, collinear spin (`nspin 1` or `2`),
and either the full mesh (`symmetry -1`) or time reversal (`symmetry 0`).
Use `cal_stress 0` on the Bloch path. The existing real Gamma BTO40 and
BTO135 path retains its stress support.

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
interpolation and auxiliary dimensions, image classes and the number of
real components integrated per translation. One component requires both
a real input density and an untwisted gauge. Shifted meshes and complex
densities retain both components, with no cutoff on their amplitudes.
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
Becke partition. For Bloch grids the pair switch composes the cubic twice
in both the forward and force evaluations. This broadens the angular
transition and retains a C3 cutoff at a distance difference of 2.5 bohr.
The original Gamma partition uses three compositions. At fixed lattice
vectors the image phases are constant.
Remove the gauge from the Hermitian exchange derivative before assembly.
Twisted or complex blocks go directly through `add_Hexx` with the positive
Bloch phase and one hybrid fraction. Real periodic blocks use the native
real-space fold. The two assembly routes are exclusive.

## Measurement and limits

Each rank owns a subset of the q solves. The complex density, coarse
Gram and right-hand-side arrays still scale linearly in the number of
cells on each rank. The phase table is quadratic in that number. Fine
orbital batches can be reused within a geometry, subject to a device
memory budget. The radial decomposition favors splitting large grids
over duplicating samples. The writable sample copy needed by the force
kernel is batched separately from the cache budget. Real periodic grids
can gather and sum translated blocks directly on the GPU. When forces
are requested each spin retains its last pair of reduced grid integrals
on the host, while the metric and ionic derivatives are evaluated after
the SCF. Large meshes can be much slower than native exchange.
Converge the AO and auxiliary bases as well as both quadrature dimensions.
The global variational fit and native local RI can differ even on a dense
grid.

`RIRS_IO` records phase, rank, local elapsed seconds and the change in
Linux process `write_bytes`. Use the maximum rank time for each exchange
and average across calls. Grid records are nested and can have group-local
rank numbers. The counters do not measure total application output or
physical writes to a network filesystem.

Set `RIRS_PROFILE=1` to emit `RIRS_MEMORY` on the Bloch path when the
tracked grid allocation reaches a new high within a grid call. After
the phase and group-local rank, columns give byte counts for cached
samples, temporary sample buffers, other grid buffers and device-wide
memory use from `cudaMemGetInfo`. The last value includes unrelated
device allocations. Measure process wall time and sampled device peaks
independently.
