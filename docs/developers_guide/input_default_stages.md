# Proposal: staged INPUT defaults and explicit requests

**Status: design draft; no runtime implementation.** This page specifies a
first migration of `scf_thr` and `mixing_restart`. The interfaces, rule notation,
manual examples and acceptance cases below describe proposed behavior.

Defaults should be selected after the calculation task and method are known.
Valid explicit requests must survive that selection, and the manual should
describe the same rules the executable evaluates. This addresses
[issue #7719](https://github.com/deepmodeling/abacus-develop/issues/7719).
The broader [fork proposal #41](https://github.com/Stardust0831/abacus-develop/pull/41)
contains the full migration inventory; this page defines a bounded first step.
It does not require a new INPUT format or a general dependency-graph engine.

## Current behavior and the first migration

Source observations in this section refer to
[`5064965fa8c9fc13b05ef9a2215337672d5ac277`](https://github.com/deepmodeling/abacus-develop/tree/5064965fa8c9fc13b05ef9a2215337672d5ac277).
They are a code inspection, not new runtime reproductions.

- [`prepare_input`](https://github.com/deepmodeling/abacus-develop/blob/5064965fa8c9fc13b05ef9a2215337672d5ac277/source/source_io/module_parameter/read_input.cpp#L530)
  reads supplied values, then executes reset callbacks in registration order.
  Explicit `calculation` is therefore already available before those resets;
  the missing contract is when dependent defaults become final.
- [`is_read()`](https://github.com/deepmodeling/abacus-develop/blob/5064965fa8c9fc13b05ef9a2215337672d5ac277/source/source_io/module_parameter/input_item.h#L72)
  tests whether the token vector is nonempty. It does not independently record
  keyword presence or expose permanent request provenance to later consumers.
- The [`mixing_restart` callback](https://github.com/deepmodeling/abacus-develop/blob/5064965fa8c9fc13b05ef9a2215337672d5ac277/source/source_io/module_parameter/read_inp_estruc.cpp#L662)
  precedes the [`scf_thr` callback](https://github.com/deepmodeling/abacus-develop/blob/5064965fa8c9fc13b05ef9a2215337672d5ac277/source/source_io/module_parameter/read_inp_estruc.cpp#L842).
  With DeltaSpin and `sc_scf_thr=10`, it can consume the private `scf_thr=-1`
  initializer. It also assigns over explicit `mixing_restart` values.
- `scf_thr` metadata describes PW and LCAO defaults but omits the PW NSCF
  branch. `mixing_restart` metadata says only `0`. The existing
  [YAML exporter](https://github.com/deepmodeling/abacus-develop/blob/5064965fa8c9fc13b05ef9a2215337672d5ac277/source/source_io/input_help.cpp#L550)
  exports these strings independently of the callbacks.

The first runtime migration should change only these two parameters' default
ownership and the shared infrastructure needed for their requests and rules.
Other parameter families below are design checks, not additional fixes bundled
into that migration. Legacy writers outside this scope remain a tracked limit.

## Preserve requests independently of effective values

Keep request records separately from the numerical `Input_para` fields:

| Property | Meaning | Ownership |
| --- | --- | --- |
| `was_supplied` | The original input contained this keyword | Set by parsing; unchanged by default resolution |
| Original tokens and location | What was written, including its spelling and source line | Retained for diagnostics |
| Typed request and request kind | Validated literal or a documented automatic selector | Created before committing to shared storage |
| Effective value and source | The value selected for execution and the rule or request that supplied it | Written through the resolution interface |
| Readiness | Pending dependencies/context, resolved, or inactive | Advanced by preparation, not inferred from a numeric sentinel |

Record presence when recognizing a keyword, before interpreting its tokens.
A missing or malformed value must produce the relevant grammar diagnostic,
not become an omission. Preserve explicit zero, false, legal negative values
and values numerically equal to defaults. A documented automatic request is
explicit even while its effective value is pending. An internal initializer
such as `scf_thr=-1` does not create a public automatic option.

Aliases and alternate units retain their original requests separately until
agreement or conflict is checked. Conversion may change the effective
representation, but must not erase the original presence or value. Presence
cannot be reconstructed from a snapshot taken after legacy readers have
already overwritten shared storage.

Illustrative queries are `requests.was_supplied("scf_thr")` and
`effective.is_resolved("scf_thr")`; neither is an implemented API. A default
assignment checks omission centrally. Resolving a public automatic selector
uses a separate operation. Both reject writes to an already finalized target.
Legality checks report errors without repairing requests. A default formula
does not itself impose an equality on explicit input.

The records must outlive the local `ReadInput` object if later preparation or
diagnostics use them. Resolve shared configuration on the reading rank; send
errors consistently before value broadcasts. Broadcast provenance when other
ranks query it, and prohibit rank-local re-defaulting of shared parameters.
Preparing a new input creates fresh request and readiness records.

## Classify rules by phase and ownership

Keep documentation category, applicability, preparation phase and dependencies
separate. The existing [availability metadata](input_availability.md) describes
applicability; it is not an automatic rejection policy. Hard requirements use
the [validation contract](input_validation.md).

| Phase | Values or operations owned here | Required context |
| --- | --- | --- |
| Collect requests | Parse original keywords, types and representations | INPUT contents |
| Select task | `calculation`: SCF, NSCF, relaxation, cell relaxation or MD | Valid task request or its default |
| Select method and features | Energy model, basis, device, spin choices and feature switches | Task, explicit requests and required build/runtime facts |
| Resolve shared settings | Defaults such as `scf_thr` and common numerical settings | Final task and method choices |
| Resolve feature settings | Defaults selected for enabled features, such as the DeltaSpin branch of `mixing_restart` | Final feature switches and declared dependencies |
| Validate and derive state | Remaining combination checks and internal execution state | All context required by those checks |

Validate syntax and explicit scalar domains before default selection. Perform
cross-field checks as soon as their dependencies are ready; the last row is
not a reason to postpone all validation until the end.

Register the phase on a default rule, not solely on a parameter's category.
For example, `mixing_restart` is a general SCF setting with feature-dependent
omission behavior. Select one complete rule for it; do not publish an early
`0` as final and overwrite it later with a DeltaSpin default.

Use named phase functions and explicit local order for the first migration.
Within a phase, consuming a pending value is a preparation error. A rule whose
condition is pending cannot treat that condition as false. Finalized task and
method selectors are read-only to later phases. Unknown dependencies,
ambiguous branches and impossible phase ordering need diagnostics rather than
repeated reset passes. Documentation and registration order must not schedule
these operations.

Feature activation belongs early; feature details can be late. For example,
the current `towannier90` path rewrites `basis_type=lcao_in_pw` to `lcao` in the
basis callback. This must be settled in method selection before a dependent
cutoff default is finalized. Whether to preserve that compatibility mapping or
reject the combination requires an explicit behavior decision, not an
unreviewed reordering of the callback.

Some values require later context. Bootstrap paths must be ready to read STRU;
structure, pseudopotential and orbital facts then enable their dependent
defaults. An inactive feature need not receive artificial valid values.
`--check-input` must identify checks deferred for missing context rather than
certifying them. These later boundaries are part of the design, not implemented
by the two-parameter pilot.

| Parameter family | Classification check | Initial scope |
| --- | --- | --- |
| `scf_thr` | Shared default depending on task and basis | First migration |
| `mixing_restart` | Complete conditional default depending on DeltaSpin and resolved thresholds | First migration |
| `ecutwfc`, `ecutrho` | Joint resolution: neither, one, or both explicitly supplied | Later migration |
| `md_dt`, `td_dt`, `estep_per_md` | Joint resolution and a distinct explicit-consistency check | Later migration |
| `ntype` and per-type vectors | Structure context; validate explicit lengths before resizing | Later migration |
| `two_fermi`, `double_grid` | Derived internal state, not user-default declarations | Separate state preparation |

## One rule definition for execution and the manual

The first implementation needs typed constants, conditions, references and
division by a constant. It does not need arbitrary expression strings, script
evaluation or a general graph scheduler. Keep declarations in the C++ registry
and export them through the existing YAML/help/manual path.

A rule declares its target, phase, conditions, dependencies, result, unit and
stable identifier. The evaluator and documentation renderer consume the same
typed rule object. Explicit targets bypass omission rules. For an omitted
active target, exactly one branch must match; overlapping branches and missing
coverage are definition errors. Result types and numerical conversions are
checked. An initial literal is safe storage, not a separately authoritative
semantic default.

This YAML is a **proposed export illustration**, not a configuration file
accepted by ABACUS. Omission is an evaluator precondition. Conditions referring
to values require them to be resolved; unselected result branches are not
evaluated.

```yaml
name: mixing_restart
default_rule:
  id: mixing_restart_by_spin_mode
  phase: feature_settings
  cases:
    - when: sc_mag_switch==false
      result: {constant: 0.0}
    - when: sc_mag_switch==true and sc_scf_thr!=10
      result: {reference: sc_scf_thr}
    - when: sc_mag_switch==true and sc_scf_thr==10
      result: {divide: {reference: scf_thr, divisor: 10.0}}
```

Retain the current `sc_scf_thr==10` selector for this pilot. This proposal
neither introduces that value nor generalizes private sentinels into public
input modes. Its long-term spelling can be reviewed separately. Branches that
use `sc_scf_thr` or `scf_thr` require their final values; storage initializers
must never satisfy readiness.

One prerequisite needs an explicit compatibility note: `sc_scf_thr` currently
has an [initializer of `1e-3`](https://github.com/deepmodeling/abacus-develop/blob/5064965fa8c9fc13b05ef9a2215337672d5ac277/source/source_io/module_parameter/input_parameter.h#L749)
but [metadata saying `1e-4`](https://github.com/deepmodeling/abacus-develop/blob/5064965fa8c9fc13b05ef9a2215337672d5ac277/source/source_io/module_parameter/read_inp_other.cpp#L119).
The bounded pilot preserves the current runtime prerequisite (`1e-3` when
omitted). Reconciling that separate parameter's default requires review; the
two-target migration must not silently choose a new value from the prose.

Complex scientific providers can later return a value from explicit read-only
dependencies, with an algorithm description for the manual. They must not
accept unrestricted mutable configuration or silently write other targets.
Their descriptions are not claimed to mechanically prove algorithm behavior.

### Proposed manual entries

These entries are review samples. The current executable does not yet provide
the proposed explicit-value protection for `mixing_restart`.

**`scf_thr` — default selection**

An explicitly supplied legal value is retained. When omitted, use the final
calculation and basis settings:

| Condition | Value |
| --- | --- |
| `basis_type=pw` and `calculation=nscf` | `1e-6` |
| `basis_type=pw` and `calculation!=nscf` | `1e-9` |
| `basis_type=lcao` or `basis_type=lcao_in_pw` | `1e-7` |

The unit is Ry for `scf_thr_type=1` and dimensionless for `scf_thr_type=2`.
The existing nonnegative domain remains separate from these default rules;
the internal `-1` initializer is not a valid explicit request.

**`mixing_restart` — default selection**

An explicitly supplied legal value is retained, including `0` and a value
different from the default formula. When omitted:

| Condition | Value |
| --- | --- |
| DeltaSpin disabled (`sc_mag_switch=false`) | `0` |
| DeltaSpin enabled and `sc_scf_thr!=10` | Resolved `sc_scf_thr` |
| DeltaSpin enabled and `sc_scf_thr=10` | Resolved `scf_thr / 10` |

This selects a threshold for the density residual used by the calculation;
it does not establish a new legal range or require an explicit threshold to
equal `sc_scf_thr`. Its unit/normalization follows the applicable residual
convention and should be stated consistently with that convention during
implementation.

For a valid PW SCF DeltaSpin input with `sc_scf_thr=10` and both thresholds
omitted, proposed diagnostic output would explain:

```text
scf_thr = 1e-9
  source: contextual default; basis_type=pw, calculation=scf
mixing_restart = 1e-10
  source: mixing_restart_by_spin_mode; sc_mag_switch=true, sc_scf_thr=10
  dependency: scf_thr=1e-9
```

Keep this explanation separate from reusable INPUT syntax. Re-reading a
generated INPUT must preserve its effective configuration; explicitly writing
resolved values on export naturally changes their provenance on re-read.
Inactive markers must not become explicit requests in that export.

## Implementation sequence and acceptance

1. Add original presence and request records with focused parser tests. Keep
   them independent of default storage, aliases and later setters.
2. Add named preparation phases and typed rule evaluation/rendering for the
   pilot. Establish task, basis and relevant feature switches before shared
   defaults; settle `sc_scf_thr` before the DeltaSpin branch consumes it.
3. Migrate both pilot targets together and remove their old default writers.
   A migration ledger must identify every remaining writer of these targets;
   a legacy callback must not run later and undo their protection. Retain
   existing validation and explicitly record intentional behavior changes.
4. Generate help and manual entries from the same declarations, then verify
   runtime results, provenance and documentation. Build and verify each
   implementation step before committing it. This document-only change does
   not claim those implementation checks have passed.

The pilot's intended changes are correct dependency timing, preservation of
valid explicit `mixing_restart`, and complete default documentation. It keeps
the existing threshold formulas and does not select new physical defaults.

Required future evidence, using otherwise valid inputs:

| Case | Expected result |
| --- | --- |
| PW SCF DeltaSpin, `sc_scf_thr=10`; omit `scf_thr` versus explicitly supply `1e-9`; omit `mixing_restart` | Both resolve `mixing_restart=1e-10`; `scf_thr` provenance differs |
| DeltaSpin, `sc_scf_thr=0.001`, explicit `mixing_restart=0.02` | Preserve `0.02` |
| DeltaSpin, omit both `sc_scf_thr` and `mixing_restart` | Preserve the runtime prerequisite and resolve `mixing_restart=1e-3`; report the prerequisite metadata discrepancy separately |
| Explicit `mixing_restart=0`; explicit feature switch false | Preserve each legal request and its explicit origin |
| Explicit value equals its default; legal negative/automatic values elsewhere | Preserve source and request kind; no sentinel-based presence inference |
| Missing scalar value or explicit `scf_thr=-1` | Diagnose the request before any default can replace it |
| PW NSCF and LCAO branches | Obtain `1e-6` and `1e-7` respectively; help/manual match |
| Permute INPUT lines and registry order | Identical effective values and selected rules |
| Pending dependency, overlapping rules, missing branch or invalid computed result | Deterministic preparation diagnostic |
| Serial/MPI preparation and error paths | Same shared values; consistent exit without collective hangs |
| Generated INPUT re-read and documentation generation | Equivalent effective configuration; no exported private markers; all rule branches rendered |

Use existing INPUT unit-test targets and Autotest integration cases for the
implementation. CLI checks should record executable identity, parameter help
and `--check-input`; numerical and unavailable-context coverage must be stated
explicitly. Passing this pilot is not evidence that every legacy reset or
downstream default writer has been migrated.

## Reference implementations

- QE reads CONTROL and applies task-dependent defaults before later namelists
  in [`read_namelists`](https://github.com/QEF/q-e/blob/61569eb480231b649c47f631df9c5c83537df461/Modules/read_namelists.f90#L2401).
  Enabled FCP defaults are completed after ionic settings are available.
- CP2K separates keyword defaults from stored values and returns an
  [`explicit` flag](https://github.com/cp2k/cp2k/blob/d85084bd0bc8bdbde944fc6323f3a7a3ef5a0074/src/input/input_section_types.F#L1098).
  Its setters can also populate stored values; preserving original user origin
  requires an additional immutable record as proposed here.
- ABINIT returns a presence result (`tread`) and documents local processing
  dependencies, for example
  [`iscf` after its controlling inputs](https://github.com/abinit/abinit/blob/edbeb6602f0856ff3d74d9b7c6cec29eb01fff99/src/57_iovars/m_invars2.F90#L2107).
