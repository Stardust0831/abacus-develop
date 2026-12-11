# Layered INPUT defaults: first implementation

This implementation begins the migration proposed in
[issue #7719](https://github.com/deepmodeling/abacus-develop/issues/7719) and
[fork design #41](https://github.com/Stardust0831/abacus-develop/pull/41).
It runs through `ReadInput::read_parameters`, including `--check-input` and
ordinary calculations. It covers the 26 scalar registrations listed below;
it is not a complete replacement of legacy default writers.

## Resolution contract

1. Record keyword presence independently of token contents, then validate the
   original tokens before readers or defaults run. Explicit zero, false, and
   legal negative values are requests, not omission markers.
2. Perform the existing `towannier90`/`lcao_in_pw` representation normalization
   before resolving the calculation layer. Preserve its existing semantics;
   this is not permission for ordinary defaults to overwrite explicit input.
3. Resolve **calculation choices**, then **method choices**, then **numerical
   settings**. Every migrated dependency must have a declaration in this
   closed set. A declaration may depend on its own layer or an earlier layer,
   never on a later layer or an unconverted storage initializer.
4. Within a layer, resolve the dependencies of the selected expressions.
   Conditions short-circuit; an explicit value is a fixed root. Detect cycles,
   overlapping cases, missing or mistyped references, nonfinite results, and
   nonintegral/out-of-range integer results. Ordering in INPUT and ordering of
   registrations do not determine the result.
5. Collect existing default-filling requirements **at their targets**. For
   example, `calculation=nscf` supplies `scf_nmax=1` before consumers read it;
   `md_type=npt/msst` can supply `cal_stress=true` after method selection.
   Simultaneous conflicting required defaults fail rather than choosing the
   last writer. Explicit requests bypass default filling and remain subject
   to the existing requirement validation.
6. Validate the resolved scalar domains, then assign through the existing
   single-target scalar readers. Run remaining legacy callbacks as a temporary
   compatibility boundary. Reject a legacy write that changes a migrated
   value after resolution. Finish the existing requirement/domain checks.

The engine accepts immutable typed values and returns typed results. It has
no mutable `Parameter` access, global dependencies, or parameter-name dispatch.
`ReadInput` retains the existing storage and broadcast bindings. The first
expression vocabulary is deliberately small: typed constants, references, and
constant multiplication. More complex formulas and providers are future work.

## Declaration and documentation

`Input_Item::defaults` is the authoritative omission contract for migrated
parameters. `DefaultStage` is independent of the manual's category. Constant
values, conditions, references and factors generate both runtime values and
documentation; handwritten `default_value` strings are removed from these
registrations. Existing member initializers still make raw storage safe, but
the reader assigns omitted migrated values from the declarations each time.
Direct consumers that bypass `read_parameters` are not covered by this change.

For example, the `mixing_restart` registration declares:

```cpp
const InputValue default_value(0.0);
item.defaults.set(DefaultStage::Numerical, default_value);
const DefaultExpression spin_threshold = DefaultExpression::scaled("sc_scf_thr", 1.0);
const DefaultExpression density_threshold = DefaultExpression::scaled("scf_thr", 0.1);
item.defaults.add_case("sc_mag_switch==true and sc_scf_thr!=10", spin_threshold);
item.defaults.add_case("sc_mag_switch==true and sc_scf_thr==10", density_threshold);
```

The engine protects explicit values once, without per-callback `is_read()`
guards. Thus explicit `mixing_restart=0.02` or `0` survives DeltaSpin defaults;
omitted restart uses `1e-10` for PW SCF with `sc_scf_thr=10`, whether `scf_thr`
is omitted or explicitly `1e-9`. This replaces the local threshold-resolution
approach in [fork #39](https://github.com/Stardust0831/abacus-develop/pull/39).

Help receives generated default prose, wrapped to the normal CLI width. YAML
also exports a `default_resolution` mapping containing the INPUT context,
stage, typed fallback, and cases with `when`, `supplied`/`omitted`,
`value`/`reference`/`factor`, and `required_by` where relevant. The manual
generator renders these structured cases with links to their dependencies.
Generated YAML and reference Markdown remain build artifacts, not source files.
An inactive fallback can retain a private storage sentinel without advertising
that sentinel as a legal public input (currently `mixing_beta_mag` at `nspin=1`).

## Migrated scope

| Layer | Registrations |
| --- | --- |
| Calculation | `calculation`, `esolver_type`, `basis_type`, `nspin`, `noncolin`, `lspinorb`, `sc_mag_switch` |
| Method | `md_type`, `md_thermostat` |
| Numerical | `cal_force`, `cal_stress`, `scf_nmax`, `scf_thr`, `scf_thr_type`, `scf_ene_thr`, `scf_os_thr`, `gga_grad`, `mixing_beta`, `mixing_beta_mag`, `mixing_restart`, `sc_scf_thr`, `sc_drop_thr`, `ecutwfc`, `ecutrho`, `md_pfirst`, `md_plast` |

The cutoff pair follows the original request: explicit `ecutrho` can supply an
omitted `ecutwfc`; otherwise the basis default supplies `ecutwfc`, then
`ecutrho=4*ecutwfc`. Both explicit cutoffs survive and still undergo the existing
ratio checks. The remaining `ecutrho` callback sets only internal double-grid
state; it no longer writes cutoff inputs.

One ordering change affects the Wannier compatibility path: with
`basis_type=lcao_in_pw`, `towannier90=true`, and both cutoffs omitted, the
normalized LCAO choice now selects `ecutwfc=100` and `ecutrho=400`. The old
registration order chose `50`/`200` before normalizing the basis to LCAO.
Explicit cutoffs are preserved in either representation.

Manual corrections preserve existing omission behavior: PW NSCF `scf_thr` is
`1e-6`; `md_plast` follows `md_pfirst`; force and stress requirements appear on
their targets; `sc_scf_thr` and `sc_drop_thr` are both `0.001`, matching their
previous runtime initializers. No scientific threshold is retuned here.

## Context and remaining migration

Resolution layers are not interchangeable with context boundaries:

| Boundary | Current implementation and remaining work |
| --- | --- |
| INPUT | The 26 declarations above resolve on rank zero before legacy consumers. Errors return through the existing shared input-error broadcast. |
| Structure | `set_global_dir` and `check_ntype` still run after INPUT preparation. Type counts, vector cardinality/defaults, restart structure and pseudopotential/orbital facts are not inferred by this engine. |
| Runtime | Process/device capability checks, rank-local setup and device initialization retain their existing paths. No new provider reads process count, hardware or globals during scalar resolution. |
| Validation | Domain checks and requirements remain legality contracts. Descriptive availability does not become automatic rejection, and a default formula does not become a required equality. |

Unconverted callbacks and consumers retain their historical behavior. In
particular, this draft does **not** complete:

- Coupled `md_dt`/`td_dt` resolution and explicit conflict detection, temperature
  automatic modes, thermostat/barostat frequencies, or MD presets.
- Full solver/build defaults, symmetry/EXX chains, OFDFT/SCCS presets and the
  other remaining reset callbacks.
- Vector requests, shape checks before root-side resizing, or the DFT+U list
  work in [fork #40](https://github.com/Stardust0831/abacus-develop/pull/40).
- Unit aliases and independent original requests before shared readers write
  common storage (for example `smearing_sigma_temp`/`smearing_sigma`).
- Structure/pseudopotential providers for electron count, bands and functional
  selection; public automatic options such as `diago_proc=0`; later scientific
  module writes and iterative state.
- A complete updated census of every registration, or removal of the legacy
  default mechanism. The old #41 inventory is historical, not current coverage.

Extend by migrating a whole dependency closure, adding it to the table above,
and removing its old default writes. The schema validator rejects references
to unconverted parameters, so later structure/runtime support needs explicit
context contracts rather than silently treating raw initializers as ready.

## Verification entry points

Use the existing CMake/CTest targets `MODULE_IO_input_default` and
`MODULE_IO_input_domain_reader`. Engine tests permute registration order and
exercise selected dependencies, cycles, layer violations, ambiguity, conflicts
and numeric errors. Reader tests use `read_parameters`, covering line-order
invariance, omission versus equivalent explicit defaults, zero/false/negative
values, requirement conflicts, cutoff direction and generated-INPUT round trips.

Build `abacus_input_yaml`, generate `docs/parameters.yaml`, and run
`python3 -m unittest discover -s docs -p test_generate_input_main.py -v` before
the Sphinx manual build. Where a full executable is available, also run
`--version`, `-h mixing_restart` and `--check-input` with valid INPUT/STRU data.
Record build features and untested contexts in the PR; reader success alone
does not establish numerical or GPU/MPI acceptance.
