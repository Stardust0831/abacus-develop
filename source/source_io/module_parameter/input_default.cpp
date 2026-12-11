#include "input_default.h"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <limits>
#include <set>
#include <sstream>
#include <stdexcept>

namespace ModuleIO
{
namespace
{
using Kind = AvailabilityValueKind;

std::string display_value(const InputValue& value)
{
    if (value.kind != Kind::Real) { return value.format(); }
    std::ostringstream out;
    out << std::setprecision(12) << value.numbers.at(0);
    return out.str();
}

void references(const AvailabilityExpr& expression, std::set<std::string>& names)
{
    if (!expression.condition.param.empty()) { names.insert(expression.condition.param); }
    for (const AvailabilityExpr& child : expression.children) { references(child, names); }
}

void check_value(const InputValue& value, const Kind kind)
{
    if (value.kind != kind) { throw std::invalid_argument("Default result has the wrong scalar type."); }
    if (kind == Kind::String)
    {
        if (value.strings.size() == 1) { return; }
    }
    else if (value.numbers.size() == 1 && std::isfinite(value.numbers[0]))
    {
        const double number = value.numbers[0];
        if (kind == Kind::Real) { return; }
        if (kind == Kind::Boolean && (number == 0 || number == 1)) { return; }
        if (kind == Kind::Integer && std::floor(number) == number
            && number >= std::numeric_limits<int>::min() && number <= std::numeric_limits<int>::max())
        {
            return;
        }
    }
    throw std::invalid_argument("Default result must be a finite scalar of the declared type.");
}

std::string case_condition(const DefaultCase& rule)
{
    if (!rule.supplied.empty()) { return "supplied(" + rule.supplied + ")"; }
    const std::string condition = rule.when.to_string();
    if (!rule.omitted.empty()) { return "omitted(" + rule.omitted + ") and " + condition; }
    return condition.empty() ? "always" : condition;
}

class Resolver
{
  public:
    Resolver(const std::vector<DefaultNode>& nodes, const InputValues& supplied) : supplied_(supplied)
    {
        for (const DefaultNode& node : nodes) { nodes_[node.name] = &node; }
    }

    InputValues run()
    {
        for (const DefaultStage stage : {DefaultStage::Calculation, DefaultStage::Method, DefaultStage::Numerical})
        {
            for (const std::pair<const std::string, const DefaultNode*>& entry : nodes_)
            {
                if (entry.second->defaults.stage() == stage) { resolve(entry.first); }
            }
        }
        return resolved_;
    }

  private:
    std::map<std::string, const DefaultNode*> nodes_;
    const InputValues& supplied_;
    InputValues resolved_;
    std::vector<std::string> visiting_;

    bool condition(const AvailabilityExpr& expression)
    {
        if (expression.is_leaf())
        {
            if (!expression.condition.param.empty()) { resolve(expression.condition.param); }
            return evaluate_input_condition(expression, resolved_);
        }
        for (const AvailabilityExpr& child : expression.children)
        {
            const bool matches = condition(child);
            if (expression.op == "and" && !matches) { return false; }
            if (expression.op == "or" && matches) { return true; }
        }
        return expression.op == "and";
    }

    bool matches(const DefaultCase& rule)
    {
        if (!rule.supplied.empty() && supplied_.count(rule.supplied) == 0) { return false; }
        if (!rule.omitted.empty() && supplied_.count(rule.omitted) != 0) { return false; }
        return condition(rule.when);
    }

    InputValue evaluate(const DefaultExpression& expression)
    {
        if (expression.reference.empty()) { return expression.literal; }
        InputValue value = resolve(expression.reference);
        if (expression.factor != 1.0)
        {
            if (value.kind != Kind::Real && value.kind != Kind::Integer)
            {
                throw std::invalid_argument("Only numeric defaults can be scaled.");
            }
            value.numbers.at(0) *= expression.factor;
        }
        return value;
    }

    InputValue resolve(const std::string& name)
    {
        if (resolved_.count(name) != 0) { return resolved_.at(name); }
        if (std::find(visiting_.begin(), visiting_.end(), name) != visiting_.end())
        {
            std::string path;
            for (const std::string& step : visiting_) { path += step + " -> "; }
            throw std::invalid_argument("INPUT default dependency cycle: " + path + name);
        }
        const DefaultNode& node = *nodes_.at(name);
        if (supplied_.count(name) != 0)
        {
            const InputValue& value = supplied_.at(name);
            check_value(value, node.kind);
            resolved_[name] = value;
            return value;
        }
        visiting_.push_back(name);
        InputValue result;
        bool required = false;
        for (const DefaultCase& rule : node.defaults.requirements())
        {
            if (!matches(rule)) { continue; }
            const InputValue proposed = evaluate(rule.result);
            if (required && (result.kind != proposed.kind || result.format() != proposed.format()))
            {
                throw std::invalid_argument("Conflicting required defaults for " + name + ": "
                                            + result.format() + " and " + proposed.format());
            }
            result = proposed;
            required = true;
        }
        if (!required)
        {
            const DefaultExpression* selected = &node.defaults.fallback();
            bool matched = false;
            for (const DefaultCase& rule : node.defaults.cases())
            {
                if (!matches(rule)) { continue; }
                if (matched) { throw std::invalid_argument("Ambiguous default cases for " + name); }
                selected = &rule.result;
                matched = true;
            }
            result = evaluate(*selected);
        }
        check_value(result, node.kind);
        resolved_[name] = result;
        visiting_.pop_back();
        return result;
    }
};
} // namespace

DefaultExpression DefaultExpression::value(const InputValue& literal)
{
    DefaultExpression result;
    result.literal = literal;
    return result;
}

DefaultExpression DefaultExpression::scaled(const std::string& reference, const double factor)
{
    DefaultExpression result;
    result.reference = reference;
    result.factor = factor;
    return result;
}

std::string DefaultExpression::format() const
{
    if (reference.empty()) { return display_value(literal); }
    if (factor == 1.0) { return reference; }
    std::ostringstream out;
    out << std::setprecision(12) << factor << '*' << reference;
    return out.str();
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
    return text + fallback;
}

std::string default_stage_name(const DefaultStage stage)
{
    switch (stage)
    {
        case DefaultStage::Calculation: return "calculation";
        case DefaultStage::Method: return "method";
        case DefaultStage::Numerical: return "numerical";
        default: return "legacy";
    }
}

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
    for (const DefaultNode& node : nodes)
    {
        std::vector<DefaultCase> cases = node.defaults.cases();
        const std::vector<DefaultCase>& requirements = node.defaults.requirements();
        cases.insert(cases.end(), requirements.begin(), requirements.end());
        DefaultCase fallback;
        fallback.result = node.defaults.fallback();
        cases.push_back(fallback);
        for (const DefaultCase& rule : cases)
        {
            validate_availability_expr(node.name, rule.when, types);
            std::set<std::string> dependencies;
            references(rule.when, dependencies);
            if (!rule.result.reference.empty())
            {
                dependencies.insert(rule.result.reference);
                if (types.count(rule.result.reference) == 0 || types.at(rule.result.reference) != node.kind)
                {
                    throw std::invalid_argument("Missing or mistyped default reference: " + node.name);
                }
            }
            else { check_value(rule.result.literal, node.kind); }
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
                if (registry.at(dependency)->defaults.stage() > node.defaults.stage())
                {
                    throw std::invalid_argument("Default for " + node.name + " reads a later layer: " + dependency);
                }
            }
        }
    }
}

InputValues resolve_input_defaults(const std::vector<DefaultNode>& nodes, const InputValues& supplied)
{
    validate_default_schema(nodes);
    Resolver resolver(nodes, supplied);
    return resolver.run();
}
} // namespace ModuleIO
