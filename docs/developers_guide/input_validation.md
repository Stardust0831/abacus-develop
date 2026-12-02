# Shared INPUT validation

Declare scalar parameter constraints on `Input_Item::domain` when registering
an INPUT parameter. Standard scalar readers already check the type. Parameters
with custom input syntax keep their own parsing rules.

| Constraint | Example |
| --- | --- |
| A fixed set of choices | `item.domain.set_choices({"cpu", "gpu"});` |
| A numerical range | `item.domain.set_rule("value>0");` |
| A dependency on another parameter | `item.domain.add_requirement("device_xc==gpu", "device==gpu");` |

A requirement belongs to the parameter option that introduces it. Register the
MD force requirement in the `calculation` item, alongside its allowed choices:

```cpp
item.add_choice_requirement("md", "cal_force==true");
```

This constructs the condition `calculation==md` from the owning item and the
selected option. An overload accepts an additional condition, for example the
MD ensemble that requires stress. The option is checked against the owner's
scalar domain. Boolean switches can attach prerequisites to `true` in the same
way. Conditions and optional explanatory notes appear under the owning parameter in built-in help
and the generated manual; do not duplicate the declaration on the required
parameter. An unmet option requirement reports the selected option and the
conflicting values together, and links to that option's owning manual entry.

Requirements validate configuration; they do not assign defaults. For example,
the force default selects true for MD only when `cal_force` is omitted. An
explicit false remains unchanged and fails the requirement above.

Use `item.set_availability(...)` to describe when a parameter applies. Use
`add_requirement(...)` when an incompatible combination should produce an
error. Both use the [same condition syntax](https://github.com/deepmodeling/abacus-develop/blob/develop/docs/developers_guide/input_availability.md).

## Preparation order

Normal runs and `--check-input` use the same validation. The reader checks
supplied values before applying defaults. It then checks dependencies against
the user's requested values and validates the final values and their dependencies.
Keep checks that need the structure, build capabilities or calculation state
where that information is available.

Return input errors to `read_parameters` so all MPI ranks receive the same
diagnostic. Shared validation reports the offending value, the expected values
or rule, and a link to the parameter manual.

Use one rule-based diagnostic for scalar domains, registered requirements and
explicit conflicts. For example, `calculation md` with `cal_force false` produces:

```text
INPUT rule violation for 'calculation'.
Rule: calculation==md -> cal_force==true
Values:
  calculation = md (explicit)
  cal_force = false (explicit)
See https://abacus.deepmodeling.com/en/latest/advanced/input_files/input-main.html#calculation
```

The condition and requirement generate the `Rule` line. Their parameter
references generate the `Values` list automatically, with duplicates removed.
Explicit values are the original INPUT tokens; omitted parameters show their
resolved values. Empty explicit values are shown as `<empty>`. The link points
to the owning parameter. A physics explanation may be added as a `Note`, shared
with help and the manual, but is not needed to understand the violated rule.
Do not write a second description of the constraint or per-case `Reason` and
`Action` messages.

Inside the reader, pass the condition and an `InputCheck` to `input_conflict`.
Fixed-value resets derive the equality from their required value; provide a
separate check when the accepted set is wider than the default. For example,
MD allows `symmetry in [0, -1]` although its default is `0`.

`InputCheck` provides diagnostic builders for predicates, equality, vector
elements (zero-based `[0]` denotes the first INPUT value), list counts, alias
equivalence, products/unit conversions and combinations. Examples of generated
constraints are `count(orbital_corr)==ntype`, `equivalent(out_hsk, out_mat_hs)`
and `md_dt==td_dt * estep_per_md`. Use these builders rather than writing
sentences or manually maintaining a list of related keywords. Count checks
refer to the expanded list where the parameter reader supports repetition.
The scalar syntax builder uses the existing type/choice/range metadata.

Registered predicate requirements use the existing common evaluator. Formula,
array and alias checks retain their existing comparisons and tolerances; their
`InputCheck` describes the constraint for the shared diagnostic, not a new
expression evaluator. Keep that description beside the check. This does not
change reset scheduling or turn requirements into automatic default setters.
Untouched legacy validation remains incremental migration work.

## Documentation and defaults

Declare values that users may supply. Keep internal markers for missing values
out of the list of choices. Apply defaults only to omitted parameters and
preserve explicit values such as `0` or `false`.

Built-in help and the generated INPUT manual use the same declarations.
Update the C++ registration when a constraint changes.
