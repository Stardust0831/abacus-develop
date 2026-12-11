#include "input_default.h"
#include "input_default_helpers.h"

#include <cmath>
#include <set>
#include <stdexcept>

namespace ModuleIO
{
namespace
{
using Kind = AvailabilityValueKind;

void formula_references(const DefaultFormula& formula, std::set<std::string>& names)
{
    if (!formula.reference.empty()) { names.insert(formula.reference); }
    if (!formula.operation.empty())
    {
        const std::map<std::string, std::size_t> arities = {{"select", 3}, {"and", 2}, {"or", 2},
            {"+", 2}, {"-", 2}, {"*", 2}, {"/", 2}, {"==", 2}, {"!=", 2}, {"<", 2}, {">", 2}, {"<=", 2}, {">=", 2},
            {"size", 1}, {"lower", 1}, {"dir", 1}, {"str", 1}, {"not", 1}, {"negate", 1},
            {"floor", 1}, {"ceil", 1}, {"abs", 1}, {"int", 1}, {"real", 1}, {"repeat", 2}, {"at", 2}, {"count", 2}, {"min", 2}, {"max", 2},
            {"supplied", 1}, {"requested", 1}, {"replace", 3}};
        if (arities.count(formula.operation) == 0 || arities.at(formula.operation) != formula.arguments.size())
        {
            throw std::invalid_argument("Unknown default formula operation or wrong argument count: " + formula.operation);
        }
    }
    for (const DefaultFormula& child : formula.arguments) { formula_references(child, names); }
}

void references(const AvailabilityExpr& expression, std::set<std::string>& names)
{
    if (!expression.condition.param.empty()) { names.insert(expression.condition.param); }
    for (const AvailabilityExpr& child : expression.children) { references(child, names); }
}

} // namespace

void validate_default_schema(const std::vector<DefaultNode>& nodes)
{
    std::map<std::string, const DefaultNode*> registry;
    std::map<std::string, Kind> types;
    for (const DefaultNode& node : nodes)
    {
        if (!node.defaults.enabled() || registry.count(node.name) != 0)
        {
            throw std::invalid_argument("Missing or duplicate default declaration: " + node.name);
        }
        registry[node.name] = &node;
        types[node.name] = node.kind;
    }
    DefaultContext schema_context;
    schema_context.structure_ready = true;
    schema_context.atomic.ready = true;
    const InputValues context_values = schema_context.values();
    for (const InputValues::value_type& value : context_values) { types[value.first] = value.second.kind; }
    for (const DefaultNode& node : nodes)
    {
        std::vector<DefaultCase> cases = node.defaults.cases();
        const std::vector<DefaultCase>& requirements = node.defaults.requirements();
        cases.insert(cases.end(), requirements.begin(), requirements.end());
        DefaultCase fallback;
        fallback.result = node.defaults.fallback();
        cases.push_back(fallback);
        if (node.defaults.has_shape())
        {
            DefaultCase length;
            length.result = node.defaults.length();
            cases.push_back(length);
        }
        for (const std::pair<DefaultExpression, std::string>& constraint : node.defaults.constraints())
        {
            DefaultCase check;
            check.result = constraint.first;
            cases.push_back(check);
        }
        if (!node.defaults.normalizer().formula_text.empty())
        {
            DefaultCase normalize;
            normalize.result = node.defaults.normalizer();
            cases.push_back(normalize);
        }
        for (const DefaultCase& rule : cases)
        {
            validate_availability_expr(node.name, rule.when, types);
            std::set<std::string> dependencies;
            references(rule.when, dependencies);
            formula_references(rule.predicate.formula_tree, dependencies);
            if (!rule.result.formula_text.empty()) { formula_references(rule.result.formula_tree, dependencies); }
            else if (!rule.result.reference.empty())
            {
                dependencies.insert(rule.result.reference);
                if (types.count(rule.result.reference) == 0 || types.at(rule.result.reference) != node.kind)
                {
                    throw std::invalid_argument("Missing or mistyped default reference: " + node.name);
                }
            }
            else
            {
                try { DefaultDetail::check_value(rule.result.literal, node.kind); }
                catch (const std::exception& error)
                {
                    throw std::invalid_argument(node.name + ": " + error.what());
                }
            }
            if (!std::isfinite(rule.result.factor)) { throw std::invalid_argument("Nonfinite default factor."); }
            if (!rule.supplied.empty() && registry.count(rule.supplied) == 0)
            {
                throw std::invalid_argument("Unknown supplied parameter in default: " + rule.supplied);
            }
            if (!rule.omitted.empty() && registry.count(rule.omitted) == 0)
            {
                throw std::invalid_argument("Unknown omitted parameter in default: " + rule.omitted);
            }
            for (const std::string& dependency : dependencies)
            {
                if (dependency == "value" && rule.result.formula_text == node.defaults.normalizer().formula_text) { continue; }
                if (context_values.count(dependency) != 0)
                {
                    if (dependency.find("context_atomic_") == 0 && node.defaults.stage() < DefaultStage::Atomic)
                    {
                        throw std::invalid_argument("Atomic context used before the atomic stage: " + node.name);
                    }
                    if (dependency == "context_species" && node.defaults.stage() < DefaultStage::Structure)
                    {
                        throw std::invalid_argument("Structure context used before the structure stage: " + node.name);
                    }
                    continue;
                }
                if (registry.count(dependency) == 0) { throw std::invalid_argument("Unknown default dependency: " + dependency); }
                if (registry.at(dependency)->defaults.stage() > node.defaults.stage())
                {
                    throw std::invalid_argument("Default for " + node.name + " reads a later layer: " + dependency);
                }
            }
        }
    }
}

} // namespace ModuleIO
