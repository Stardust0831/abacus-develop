# Layered INPUT default resolution

The implementation for [issue #7719](https://github.com/deepmodeling/abacus-develop/issues/7719)
uses one typed omission contract for **all 640 public registrations**, plus the
internal `init_wfc_file_format` component. It extends
[design #41](https://github.com/Stardust0831/abacus-develop/pull/41) and the
threshold/vector work in [#39](https://github.com/Stardust0831/abacus-develop/pull/39)
and [#40](https://github.com/Stardust0831/abacus-develop/pull/40).

This is registration and INPUT-write coverage, not numerical acceptance of
every feature or replacement of every scientific module's automatic algorithm.
The source census and runtime-policy inventory below make that distinction
executable and reviewable.

## Contract and phases

`ReadInput::read_parameters` is the normal entry for calculations and
`--check-input`. It records keyword presence independently of the value,
validates original tokens, snapshots each explicit request before an alias can
write shared storage, and resolves a dependency graph. A legal explicit zero,
false, or negative value remains explicit. Only automatic markers declared by
that parameter select automatic resolution (for example `ntype=0` and
`ks_solver=default`). Representation conversions and physical adjustments are
declared separately; `nelec_delta` still adds to an explicit electron count.

| Phase | Public registrations | Available facts |
| --- | ---: | --- |
| Calculation | 523 | Fixed literals and calculation selectors |
| Method | 2 | MD integrator/thermostat selection |
| Numerical | 107 | Resolved INPUT dependencies and typed build/process facts |
| Structure | 5 | STRU species count: `ntype`, `orbital_corr`, `hubbard_u`, `qo_strategy`, `qo_screening_coeff` |
| Atomic | 3 | Valence electrons, initial magnetization, orbital count: `nelec`, `nupdown`, `nbands` |

The internal file-format component belongs to Numerical and is excluded from
public INPUT/help/manual. The phase is an evaluation boundary, not the manual
category: fixed numerical constants can be available in Calculation.

Within a phase, selected dependencies resolve before consumers regardless of
registration or line order. Conditions and `select` short-circuit. Schema and
evaluation checks reject unknown references, later-phase dependencies, cycles,
ambiguous rules, conflicting requirement defaults, wrong types, nonfinite
numbers and nonintegral/out-of-range integer results. `InputDefault` carries
data and parsed expressions, never a callback with mutable `Parameter` access.
The expression vocabulary includes arithmetic, comparisons, selection,
string normalization, repetition, indexing/counting and rounding.

`DefaultContext` supplies explicit build/process/structure facts.
`AtomicDefaultContext` supplies valence, magnetization and local-orbital counts
at the pseudopotential boundary. Before then the three atomic declarations
retain their documented automatic markers, so `--check-input` does not claim
to know the final electron or band counts. The same scientific declarations
are used by the registry and the cell consumers through `input_defaults`.
`ParamUpdater` publishes these three results; the audit checks that no other
direct post-parser INPUT writes have appeared.

Root resolves structure-sized vectors before broadcasting their actual lengths
and contents. `set_globalv` separately derives execution state such as
double-grid use, LCAO pools, two-Fermi mode, and Hubbard-U units/ramping.
Domain, capability and scientific compatibility checks remain validation;
descriptive availability alone does not cause defaults or rejection.

## Declarations and storage

Every registration requires a default declaration and typed getter/setter.
The constructor rejects a missing binding/declaration or any remaining
`reset_value` callback. The callback member exists only to diagnose accidental
legacy additions; no reset is executed. The upstream baseline contains **83**
callbacks, touching **100** distinct INPUT fields through assignments, vector
mutations and known vector helpers. The earlier pilot left 74 callbacks.
The census classifies 73 callbacks as INPUT default/normalization, seven as
derived execution state, six as validation, one as file IO and three as no-op;
these roles overlap when a callback had several responsibilities.

`Input_para` and `MD_para` initializers still make raw objects safe. They are
not the normal parser's default source. A regression poisons every registered
storage field before a normal read and compares all 641 resulting values with
a fresh read, including an assertion that each scalar and vector was changed
before the parser ran. The source audit compares simple fixed defaults with baseline
initializers and exports every remaining expression for review. Unregistered
legacy/debug storage is listed separately and is not counted as public INPUT.

All 45 positional tuples declare legal token counts and their optional tail.
The common tuple parser rejects partially parsed or malformed optional tokens;
the resolver completes only omitted components. Variable-length vectors use
declared cardinality and optional singleton repetition. No root-side default
resize silently discards an explicit list of the wrong length.

Aliases have explicit precedence or consistency constraints. Canonical output
keywords win over old names; the original alias request remains available for
provenance, and capability validation reads the effective canonical output.
Unit aliases such as `force_thr_ev`/`force_thr` and
`smearing_sigma_temp`/`smearing_sigma` must agree if both are explicit.
Coupled `md_dt`/`td_dt` fill the missing partner and reject inconsistent pairs.
OFDFT and SCCS presets fill omitted targets.

Empty strings are part of the syntax contract for `pseudo_dir`, `orbital_dir`,
`dfpt_qfile` and `dfpt_asr`; the generic reader records a bare keyword even at
EOF. An empty `dfpt_asr` is a declared automatic marker selecting `no`.
Empty strings/lists and inactive private storage are omitted from written
INPUT. Numeric output uses enough precision for round trips.
`mixing_beta_mag` in inactive spin contexts and `dftu_alpha` outside mixed DC
have no public default; mixed DC requires an explicit alpha.

## Help, manual and audit

The declaration generates CLI default prose and structured YAML (phase,
fallback, cases, automatic markers, vector shape, tuple tails, aliases,
normalizers, constraints and pending context). `generate_input_main.py` renders
that YAML. Handwritten `default_value` assignments are forbidden by the audit.
Generated YAML and reference Markdown remain build artifacts.

Run from the repository root after building the executable:

```bash
build/abacus --generate-parameters-yaml > docs/parameters.yaml
python3 docs/generate_input_main.py docs/parameters.yaml
python3 tools/03_code_analysis/check_input_defaults.py \
  --base e592db8e9651bd2eb69a571c3cc9728418f03267 \
  --yaml docs/parameters.yaml \
  --manual docs/advanced/input_files/input-main.md \
  --abacus build/abacus --output input-default-census.json
python3 -m unittest discover -s docs -p test_generate_input_main.py -v
```

The census contains one row per registration with its current source location,
storage, baseline initializer, old callback body and classified writes, syntax
and broadcast bindings, explicit reader writes and executable declaration.
Assignments through the old cutoff's local `Input_para` reference and vector
mutations/`reset_vector`/`parse_expression` calls are included. It checks all public names against YAML,
each generated manual section, every `-h` default, missing/duplicate/shadowed
declarations and the three reviewed external writes. It also lists
unregistered storage and the owners in
`tools/03_code_analysis/input_default_runtime.json`. It is a source audit,
not whole-program C++ alias analysis; the storage-poison and real-entry tests
are essential complementary checks.

## Compatibility differences

- Explicit legal values survive former sentinel/preset resets. This includes
  zero mixing restart, false preset switches, negative pressure and explicit
  vector components. Automatic selectors remain automatic only where declared.
- Contradictory coupled time steps or unit aliases reject instead of depending
  on line order. QO with explicit disabled H(k) output, per-atom SCCS widths
  with symmetry 1, incompatible wavefunction initialization, and an explicit
  invalid PW GPU pool layout reject instead of silently changing the request.
- DFT+U with all orbital channels disabled rejects rather than silently
  disabling DFT+U. Nonzero `nupdown` requires `nspin=2`.
- Malformed optional tuple components reject rather than being swallowed or
  replaced with a precision/flag default.
- Wannier `lcao_in_pw` normalization occurs before cutoff resolution, so both
  omitted cutoffs use the normalized LCAO defaults (100/400 Ry).
- Without Wannier normalization, `lcao_in_pw` now supplies its only supported
  solver, `lapack`, when omitted. Previously this path left `default` unresolved
  and required an explicit solver. GPU availability remains runtime validation
  and rejects through the shared error broadcast before device initialization.
- Documentation reflects actual prior fixed values, including `sc_scf_thr`
  and `sc_drop_thr` at 0.001. No convergence threshold is retuned.

## Runtime policies and verification limits

Public automatic modes remain distinct from omitted INPUT. Examples include
pseudopotential XC selection, D3 damping datasets, lattice-dependent FFT grids,
LCAO distribution retries, EXX grid safety limits, DOS energy windows,
response-state orbital windows, WT reference density, MD restart temperatures,
and stochastic seeds/spectral bounds. Their owning modules derive state from
the resolved request; they do not overwrite INPUT. These algorithms and table
lookups are inventoried, not disguised as generic default callbacks.
`search_radius` is a retained keyword with no production consumer in this
baseline; help now states that its explicit value does not override LCAO's
derived neighbor radius.

Focused CTest targets are `MODULE_IO_input_default`,
`MODULE_IO_input_default_atomic`, `MODULE_IO_input_domain_reader`,
`MODULE_IO_read_input_serial`, and `MODULE_IO_read_item_serial`.
Normal-reader cases cover presets, aliases, partial tuples, invalid conflicts,
poisoned storage, written INPUT, STRU vectors and process context. Synthetic
GPU/build facts exercise declarations without claiming GPU execution.
The MPI parser driver checks all-rank broadcasts and shutdown markers; a
standalone driver is required because ordinary Autotest reference comparisons
cannot prove that every rank reaches finalization on rejection.

Use existing Autotest calculations for numerical acceptance. Serial PW runs
and four-rank parser tests do not establish full LCAO/ELPA, GPU/ROCm/DSP, ML,
DFT+U, response, dispersion or stochastic numerical acceptance. Legacy
capability validators still include root-side `WARNING_QUIT` paths outside the
common error accumulator; this draft does not claim exhaustive MPI rejection
coverage for every invalid feature combination. Record exact tested build
features and commands with each PR update.
