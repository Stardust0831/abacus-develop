#include "input_default_atomic.h"

namespace ModuleIO
{
namespace
{
DefaultNode node(const std::string& name, const AvailabilityValueKind kind,
                 const InputDefault& declaration)
{
    DefaultNode result;
    result.name = name;
    result.kind = kind;
    result.defaults = declaration;
    return result;
}

DefaultNode fixed(const std::string& name, const InputValue& value)
{
    InputDefault declaration;
    declaration.set(DefaultStage::Calculation, value);
    return node(name, value.kind, declaration);
}
}

InputDefault electron_count_default()
{
    InputDefault declaration;
    const DefaultExpression neutral = DefaultExpression::formula("context_atomic_valence");
    declaration.set(DefaultStage::Atomic, neutral);
    const InputValue automatic(0.0);
    declaration.automatic(automatic);
    declaration.defer(automatic);
    // nelec_delta is an explicit additive physical adjustment, including when
    // the base electron count was explicitly supplied.
    declaration.normalize("value + nelec_delta");
    declaration.require("nelec >= 0", "nelec + nelec_delta must be nonnegative");
    return declaration;
}

InputDefault spin_imbalance_default()
{
    InputDefault declaration;
    const DefaultExpression magnetization
        = DefaultExpression::formula("select(nspin == 2, context_atomic_magnetization, 0.0)");
    declaration.set(DefaultStage::Atomic, magnetization);
    const InputValue unconstrained(0.0);
    declaration.automatic(unconstrained);
    declaration.defer(unconstrained);
    return declaration;
}

InputDefault band_count_default()
{
    InputDefault declaration;
    // Keep the existing integer-electron band heuristic: truncation of nelec
    // is intentional here, while the spin-channel populations remain real.
    const std::string occupied = "ceil(int(nelec) / select(lspinorb, 1.0, 2.0))";
    const std::string majority = "(nelec + abs(nupdown)) / 2.0";
    const std::string unpolarized = "max(int(" + occupied + ") + 10, int(1.2 * " + occupied + ") + 1)";
    const std::string spinor = "max(int(nelec) + 20, int(1.2 * int(nelec)) + 1)";
    const std::string polarized = "max(int(" + majority + ") + 11, int(1.2 * (" + majority + ")) + 1)";
    const std::string candidate = "select(nspin == 1, " + unpolarized
        + ", select(nspin == 4, " + spinor + ", " + polarized + "))";
    const std::string formula = "select(esolver_type == 'sdft', 0, select(basis_type == 'pw', "
        + candidate + ", min(" + candidate + ", context_atomic_nlocal)))";
    const DefaultExpression bands = DefaultExpression::formula(formula);
    declaration.set(DefaultStage::Atomic, bands);
    const InputValue automatic(0);
    declaration.automatic(automatic);
    declaration.defer(automatic);
    return declaration;
}

double resolve_electron_count(const double requested, const double delta, const double valence)
{
    const InputDefault declaration = electron_count_default();
    const DefaultNode electrons = node("nelec", AvailabilityValueKind::Real, declaration);
    const InputValue delta_value(delta);
    const DefaultNode adjustment = fixed("nelec_delta", delta_value);
    const std::vector<DefaultNode> nodes = {electrons, adjustment};
    InputValues supplied;
    supplied["nelec"] = InputValue(requested);
    DefaultContext context;
    context.atomic.ready = true;
    context.atomic.valence_electrons = valence;
    const InputValues resolved = resolve_input_defaults(nodes, supplied, context, DefaultStage::Atomic);
    return resolved.at("nelec").numbers.at(0);
}

double resolve_spin_imbalance(const double requested, const int nspin, const double magnetization)
{
    const InputDefault declaration = spin_imbalance_default();
    const DefaultNode imbalance = node("nupdown", AvailabilityValueKind::Real, declaration);
    const InputValue spin_value(nspin);
    const DefaultNode spin = fixed("nspin", spin_value);
    const std::vector<DefaultNode> nodes = {imbalance, spin};
    InputValues supplied;
    supplied["nupdown"] = InputValue(requested);
    DefaultContext context;
    context.atomic.ready = true;
    context.atomic.magnetization = magnetization;
    const InputValues resolved = resolve_input_defaults(nodes, supplied, context, DefaultStage::Atomic);
    return resolved.at("nupdown").numbers.at(0);
}

int resolve_band_count(const int requested, const double electrons, const double spin_imbalance,
                        const std::string& solver, const bool spin_orbit, const int nspin,
                        const std::string& basis, const int local_orbitals)
{
    const InputDefault declaration = band_count_default();
    std::vector<DefaultNode> nodes;
    nodes.push_back(node("nbands", AvailabilityValueKind::Integer, declaration));
    const InputValues dependencies = {{"nelec", InputValue(electrons)}, {"nupdown", InputValue(spin_imbalance)},
        {"esolver_type", InputValue(solver)}, {"lspinorb", InputValue(spin_orbit)},
        {"nspin", InputValue(nspin)}, {"basis_type", InputValue(basis)}};
    for (const InputValues::value_type& dependency : dependencies)
    {
        nodes.push_back(fixed(dependency.first, dependency.second));
    }
    InputValues supplied;
    supplied["nbands"] = InputValue(requested);
    DefaultContext context;
    context.atomic.ready = true;
    context.atomic.local_orbitals = local_orbitals;
    const InputValues resolved = resolve_input_defaults(nodes, supplied, context, DefaultStage::Atomic);
    return static_cast<int>(resolved.at("nbands").numbers.at(0));
}
}
