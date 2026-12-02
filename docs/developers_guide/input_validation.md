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
MD ensemble that requires stress. Boolean switches can attach prerequisites to
`true` in the same way. Both helpers reuse the existing condition parser and
requirement evaluator. Conditions and requirements appear under the owning parameter in built-in
help and the generated manual; do not duplicate the declaration on the required
parameter. An unmet option requirement reports the selected option and the
conflicting values together, and links to that option's owning manual entry.

The common resolver fills omitted targets of fixed equalities in an option
requirement, including conjunctions. It preserves explicit values and the final
validation rejects conflicts. For example, the declaration above supplies
`cal_force=true` for MD without a separate force reset callback.

Use `item.domain.require_when(condition, requirement)` for the same behavior
with an arbitrary condition. Alternatives need a declared default:

```cpp
item.domain.require_when("calculation in [nscf, get_s]",
                         "init_chg in [file, dm, dm_no_renormalize, hr]",
                         {{"init_chg", InputValue("file")}});
```

The resolver preserves an already accepted alternative. It never chooses a
branch of an `or` expression on its own. `domain.add_requirement` remains the
validation-only interface for dependencies without automatic defaults.

Preset values, including arrays, use `domain.require_when(condition,
InputValues)`. The stored values drive assignment, equality checks, and generated
requirements. Conditions retain the original explicit selection when a public
preset is normalized to an internal implementation name.

Array elements use the same requirement syntax: in the `calculation` item,
`item.add_choice_requirement("get_wf", "out_dos[0] in [0, 2]")` constrains the
first DOS output value. An equality such as `out_chg[0]==1` fills that component
when the parameter is omitted, preserving other components such as precision.
The `in` requirement only checks the existing value; `out_dos` already defaults
to `[0, 6]`, so no additional default selection is needed. Array references
in diagnostics and documentation link to the whole parameter's manual entry.

Declare a fixed array length with `domain.set_size(count)`. The common reader
checks the parsed array before defaults or broadcasts can change its size, and
the final validator checks resolved values. Do not write per-parameter length
errors in read or reset callbacks.

Declare ordinary conditional defaults with `item.default_when(condition,
value)`. For a computed default, `item.domain.default_from` takes a condition,
formula description and a function returning `InputValue` from a const
`Parameter`. The common resolver owns assignment and explicit-value protection.
The first matching default is selected; requirements are checked afterwards.
These declarations also supply conditional default text in help and the manual,
alongside the existing default summary so that ordinary defaults remain visible.

Use `item.set_availability(...)` to describe when a parameter applies. Use
`add_requirement(...)` when an incompatible combination should produce an
error. Both use the [same condition syntax](https://github.com/deepmodeling/abacus-develop/blob/develop/docs/developers_guide/input_availability.md).

## Preparation order

Normal runs and `--check-input` use the same validation. The reader checks
supplied values before applying defaults. Every supplied keyword must have at
least one value after comments are removed, including at EOF without a newline.
The INPUT writer omits empty optional values so its output can be read again. It then checks dependencies against
the user's requested values and validates the final values and their dependencies.
Keep checks that need the structure, build capabilities or calculation state
where that information is available.

Return input errors to `read_parameters` so all MPI ranks receive the same
diagnostic. Shared validation reports the offending value, the expected values
or rule, and a link to the parameter manual.

Use a shared requirement template for scalar domains, registered requirements
and explicit conflicts. The existing
`add_choice_requirement("md", "cal_force==true")` declaration produces:

```text
ERROR: INPUT requirement not satisfied for 'calculation'.

When calculation = md, the following is required:
  cal_force = true

Current settings:
  calculation = md (explicitly set in INPUT)
  cal_force = false (explicitly set in INPUT)

Documentation:
  https://abacus.deepmodeling.com/en/latest/advanced/input_files/input-main.html#calculation
  https://abacus.deepmodeling.com/en/latest/advanced/input_files/input-main.html#cal-force
```

The template is `When {condition}, the following is required: {requirement}`.
An unconditional constraint uses `The following is required:`. Keep equality,
comparisons, `and`, `or` and parentheses visible, so the relationship remains
precise. Display formatting walks the existing predicate AST and preserves its
grouping and literal values; canonical registration and metadata syntax stay
unchanged. Typed array, alias and formula constraints use the same template.
Parameter registrations need no additional natural-language sentences.

The rule's references generate the current-settings list and full HTTPS manual
links automatically, with duplicates removed and the owning parameter first.
Explicit values are the original INPUT tokens; omitted parameters show their
resolved values. Empty explicit values are shown as `<empty>`. The requirement
API accepts conditions and constraints, with no per-case reason, note or action
text. Keep physical explanations in the parameter description. A general requirement
without a unique value or declared fallback does not establish an omitted-value
default, so diagnostics do not recommend removing a conflicting parameter.

Ordinary parameter dependencies belong in `InputDomain`, so the existing
predicate is used for validation, diagnostics and documentation. The common resolver applies their defaults; do not add a separate reset
callback for the same dependency.

Keep checks requiring parsed arrays, unit conversion or calculation state at
the point where that data is available. Use `input_conflict` with the condition,
a short mathematical constraint and the related parameter names. The same
`input_diagnostic` function formats these failures and registered requirements.
Fixed-value guards derive the equality from the required value. Preserve the
existing numerical tolerances; do not add another expression language for
these checks. Array indices such as `[0]` denote the first INPUT value.

Resolution follows the existing preparation order; it does not solve arbitrary
constraints or repeatedly reset values until they pass. Conflicting requirements
remain errors after resolution.
Untouched legacy validation remains incremental migration work.

## Documentation and defaults

Declare values that users may supply. Keep internal markers for missing values
out of the list of choices. Apply defaults only to omitted parameters and
preserve explicit values such as `0` or `false`.

Built-in help and the generated INPUT manual use the same declarations.
Update the C++ registration when a constraint changes. Do not append sentences
to each parameter description restating its requirements or explaining that
conflicting explicit values are rejected. The manual states the explicit-value
policy once; its Requirements entries come from the registered constraints.
