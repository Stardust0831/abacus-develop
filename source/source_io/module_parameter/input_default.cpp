#include "input_default.h"

#include <stdexcept>

namespace ModuleIO
{
namespace
{
using Kind = AvailabilityValueKind;

std::string case_condition(const DefaultCase& rule)
{
    if (!rule.predicate.formula_text.empty()) { return rule.predicate.formula_text; }
    if (!rule.supplied.empty()) { return "supplied(" + rule.supplied + ")"; }
    const std::string condition = rule.when.to_string();
    if (!rule.omitted.empty()) { return "omitted(" + rule.omitted + ") and " + condition; }
    return condition.empty() ? "always" : condition;
}

} // namespace

InputValues DefaultContext::values() const
{
    InputValues result;
    result["context_processes"] = InputValue(processes);
    result["context_mpi"] = InputValue(mpi);
    result["context_elpa"] = InputValue(elpa);
    result["context_gpu"] = InputValue(gpu);
    result["context_lcao"] = InputValue(lcao);
    if (structure_ready) { result["context_species"] = InputValue(species); }
    if (atomic.ready)
    {
        result["context_atomic_valence"] = InputValue(atomic.valence_electrons);
        result["context_atomic_magnetization"] = InputValue(atomic.magnetization);
        result["context_atomic_nlocal"] = InputValue(atomic.local_orbitals);
    }
    return result;
}

void InputDefault::set(const DefaultStage stage, const InputValue& fallback)
{
    const DefaultExpression expression = DefaultExpression::value(fallback);
    set(stage, expression);
}

void InputDefault::set(const DefaultStage stage, const DefaultExpression& fallback)
{
    stage_ = stage;
    fallback_ = fallback;
    inactive_fallback_ = false;
}

void InputDefault::set_inactive(const DefaultStage stage, const InputValue& storage)
{
    set(stage, storage);
    inactive_fallback_ = true;
}

void InputDefault::add_case(const std::string& when, const DefaultExpression& result)
{
    DefaultCase rule;
    rule.when = parse_availability(when);
    rule.result = result;
    cases_.push_back(rule);
}

void InputDefault::add_case(const std::string& when, const InputValue& result)
{
    const DefaultExpression expression = DefaultExpression::value(result);
    add_case(when, expression);
}

void InputDefault::add_supplied_case(const std::string& supplied, const DefaultExpression& result)
{
    DefaultCase rule;
    rule.supplied = supplied;
    rule.result = result;
    cases_.push_back(rule);
}

void InputDefault::add_formula_case(const std::string& predicate, const DefaultExpression& result)
{
    DefaultCase rule;
    rule.predicate = DefaultExpression::formula(predicate);
    rule.result = result;
    cases_.push_back(rule);
}

void InputDefault::automatic(const InputValue& value) { automatic_.push_back(value); }
bool InputDefault::is_automatic(const InputValue& value) const
{
    for (const InputValue& marker : automatic_)
    {
        if (marker.kind == value.kind && marker.numbers == value.numbers && marker.strings == value.strings) { return true; }
    }
    return false;
}
const std::vector<InputValue>& InputDefault::automatic_values() const { return automatic_; }
void InputDefault::add_alias(const InputValue& spelling, const InputValue& canonical)
{
    if (spelling.kind != canonical.kind) { throw std::invalid_argument("Alias type mismatch."); }
    aliases_.push_back(std::make_pair(spelling, canonical));
}
InputValue InputDefault::canonicalize(const InputValue& value) const
{
    for (const std::pair<InputValue, InputValue>& alias : aliases_)
    {
        if (value.kind == alias.first.kind && value.numbers == alias.first.numbers && value.strings == alias.first.strings)
        {
            return alias.second;
        }
    }
    return value;
}
void InputDefault::normalize(const std::string& formula) { normalizer_ = DefaultExpression::formula(formula); }
const DefaultExpression& InputDefault::normalizer() const { return normalizer_; }
void InputDefault::shape(const DefaultExpression& length, const bool repeat_single)
{
    length_ = length;
    has_shape_ = true;
    repeat_single_ = repeat_single;
}
const DefaultExpression& InputDefault::length() const { return length_; }
bool InputDefault::repeat_single() const { return repeat_single_; }
bool InputDefault::has_shape() const { return has_shape_; }
void InputDefault::require(const std::string& formula, const std::string& diagnostic)
{
    const DefaultExpression expression = DefaultExpression::formula(formula);
    constraints_.push_back(std::make_pair(expression, diagnostic));
}
const std::vector<std::pair<DefaultExpression, std::string>>& InputDefault::constraints() const { return constraints_; }

void InputDefault::add_omitted_case(const std::string& omitted, const std::string& when,
                                   const DefaultExpression& result)
{
    DefaultCase rule;
    rule.omitted = omitted;
    rule.when = parse_availability(when);
    rule.result = result;
    cases_.push_back(rule);
}

void InputDefault::add_omitted_case(const std::string& omitted, const std::string& when,
                                   const InputValue& result)
{
    const DefaultExpression expression = DefaultExpression::value(result);
    add_omitted_case(omitted, when, expression);
}

void InputDefault::add_requirement(const std::string& owner, const InputRequirement& rule,
                                  const std::string& target, const Kind kind)
{
    if (!rule.resolve_defaults) { return; }
    if (rule.require.is_leaf() && rule.require.condition.param == target && rule.require.condition.op == "==")
    {
        DefaultCase required;
        required.when = rule.when;
        required.required_by = owner;
        const std::string& token = rule.require.condition.values.at(0);
        const InputValue value = parse_input_scalar(kind, token);
        required.result = DefaultExpression::value(value);
        requirements_.push_back(required);
    }
    if (rule.require.op == "and")
    {
        for (const AvailabilityExpr& child : rule.require.children)
        {
            InputRequirement nested = rule;
            nested.require = child;
            add_requirement(owner, nested, target, kind);
        }
    }
}

bool InputDefault::enabled() const { return stage_ != DefaultStage::Unmigrated; }
void InputDefault::defer(const InputValue& pending) { pending_ = pending; }
bool InputDefault::deferred() const { return pending_.kind != Kind::Unknown; }
const InputValue& InputDefault::pending() const { return pending_; }
void InputDefault::partial(const InputValue& components) { partial_ = components; }
const InputValue& InputDefault::partial() const { return partial_; }
const std::vector<std::pair<InputValue, InputValue>>& InputDefault::aliases() const { return aliases_; }
DefaultStage InputDefault::stage() const { return stage_; }
bool InputDefault::inactive_fallback() const { return inactive_fallback_; }
const DefaultExpression& InputDefault::fallback() const { return fallback_; }
const std::vector<DefaultCase>& InputDefault::cases() const { return cases_; }
const std::vector<DefaultCase>& InputDefault::requirements() const { return requirements_; }

std::string InputDefault::format() const
{
    std::string text;
    for (const DefaultCase& rule : requirements_)
    {
        text += rule.result.format() + " when " + case_condition(rule) + " (required by " + rule.required_by + "); ";
    }
    for (const DefaultCase& rule : cases_)
    {
        text += rule.result.format() + " when " + case_condition(rule) + "; ";
    }
    if (!text.empty()) { text += "otherwise "; }
    const std::string fallback = inactive_fallback_ ? "inactive (no public default)" : fallback_.format();
    text += fallback;
    if (deferred()) { text += "; pending " + default_stage_name(stage_) + " context: " + pending_.format(); }
    if (has_shape_) { text += "; length " + length_.format(); }
    if (repeat_single_) { text += "; one value repeats to this length"; }
    if (partial_.kind != Kind::Unknown) { text += "; omitted tuple fields use corresponding components of [" + partial_.format() + "]"; }
    for (const InputValue& value : automatic_) { text += "; explicit " + value.format() + " selects automatic resolution"; }
    for (const std::pair<InputValue, InputValue>& alias : aliases_)
    {
        text += "; alias " + alias.first.format() + " -> " + alias.second.format();
    }
    if (!normalizer_.formula_text.empty()) { text += "; representation: " + normalizer_.formula_text; }
    for (const std::pair<DefaultExpression, std::string>& constraint : constraints_)
    {
        text += "; requires " + constraint.first.format() + " (" + constraint.second + ")";
    }
    return text;
}

std::string default_stage_name(const DefaultStage stage)
{
    switch (stage)
    {
        case DefaultStage::Calculation: return "calculation";
        case DefaultStage::Method: return "method";
        case DefaultStage::Numerical: return "numerical";
        case DefaultStage::Structure: return "structure";
        case DefaultStage::Atomic: return "atomic";
        default: return "legacy";
    }
}

} // namespace ModuleIO
