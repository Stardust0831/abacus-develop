#include "input_default.h"
#include "input_default_helpers.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace ModuleIO
{
namespace
{
using Kind = AvailabilityValueKind;

using DefaultDetail::value_size;
using DefaultDetail::scalar_number;
using DefaultDetail::scalar_boolean;
using DefaultDetail::repeat_value;
using DefaultDetail::formula_operation;
using DefaultDetail::check_value;

class Resolver
{
  public:
    Resolver(const std::vector<DefaultNode>& nodes, const InputValues& supplied,
             const DefaultContext& context, const DefaultStage through) : supplied_(supplied), through_(through)
    {
        for (const DefaultNode& node : nodes) { nodes_[node.name] = &node; }
        context_ = context.values();
    }

    InputValues run()
    {
        for (const DefaultStage stage : {DefaultStage::Calculation, DefaultStage::Method, DefaultStage::Numerical,
                                         DefaultStage::Structure, DefaultStage::Atomic})
        {
            for (const std::pair<const std::string, const DefaultNode*>& entry : nodes_)
            {
                if (entry.second->defaults.stage() == stage
                    && (stage <= through_ || entry.second->defaults.deferred())) { resolve(entry.first); }
            }
        }
        for (const std::pair<const std::string, const DefaultNode*>& entry : nodes_)
        {
            if (entry.second->defaults.stage() > through_) { continue; }
            for (const std::pair<DefaultExpression, std::string>& constraint : entry.second->defaults.constraints())
            {
                const InputValue valid = evaluate(constraint.first);
                if (!scalar_boolean(valid)) { throw std::invalid_argument(entry.first + ": " + constraint.second); }
            }
        }
        return resolved_;
    }

  private:
    std::map<std::string, const DefaultNode*> nodes_;
    const InputValues& supplied_;
    InputValues resolved_;
    std::vector<std::string> visiting_;
    InputValues context_;
    DefaultStage through_;

    bool supplied(const std::string& name) const
    {
        return supplied_.count(name) != 0 && !nodes_.at(name)->defaults.is_automatic(supplied_.at(name));
    }

    InputValue formula(const DefaultFormula& node, const InputValue* current)
    {
        if (node.reference == "value" && current != nullptr) { return *current; }
        if (!node.reference.empty()) { return resolve(node.reference); }
        if (node.operation.empty()) { return node.literal; }
        if (node.operation == "supplied" || node.operation == "requested")
        {
            const std::string& name = node.arguments.at(0).reference;
            if (nodes_.count(name) == 0) { throw std::invalid_argument("Presence operation requires a registered name."); }
            if (node.operation == "supplied") { const bool present = supplied(name); return InputValue(present); }
            if (supplied_.count(name) != 0) { return supplied_.at(name); }
            return resolve(name);
        }
        if (node.operation == "select")
        {
            const InputValue test = formula(node.arguments.at(0), current);
            const std::size_t selected = scalar_boolean(test) ? 1 : 2;
            return formula(node.arguments.at(selected), current);
        }
        if (node.operation == "and" || node.operation == "or")
        {
            const InputValue first = formula(node.arguments.at(0), current);
            const bool test = scalar_boolean(first);
            if ((node.operation == "and" && !test) || (node.operation == "or" && test)) { return first; }
            const InputValue second = formula(node.arguments.at(1), current);
            scalar_boolean(second);
            return second;
        }
        std::vector<InputValue> arguments;
        for (const DefaultFormula& child : node.arguments) { arguments.push_back(formula(child, current)); }
        return formula_operation(node.operation, arguments);
    }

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
        if (!rule.supplied.empty() && !supplied(rule.supplied)) { return false; }
        if (!rule.omitted.empty() && supplied(rule.omitted)) { return false; }
        if (!rule.predicate.formula_text.empty())
        {
            const InputValue test = evaluate(rule.predicate);
            if (!scalar_boolean(test)) { return false; }
        }
        return condition(rule.when);
    }

    InputValue evaluate(const DefaultExpression& expression)
    {
        if (!expression.formula_text.empty()) { return formula(expression.formula_tree, nullptr); }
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
        if (context_.count(name) != 0) { return context_.at(name); }
        if (resolved_.count(name) != 0) { return resolved_.at(name); }
        if (std::find(visiting_.begin(), visiting_.end(), name) != visiting_.end())
        {
            std::string path;
            for (const std::string& step : visiting_) { path += step + " -> "; }
            throw std::invalid_argument("INPUT default dependency cycle: " + path + name);
        }
        const DefaultNode& node = *nodes_.at(name);
        if (node.defaults.stage() > through_)
        {
            if (!node.defaults.deferred()) { throw std::invalid_argument("Unavailable default context for " + name); }
            const InputValue pending = supplied(name) ? supplied_.at(name) : node.defaults.pending();
            check_value(pending, node.kind);
            resolved_[name] = pending;
            return pending;
        }
        visiting_.push_back(name);
        if (supplied(name))
        {
            InputValue value = supplied_.at(name);
            check_value(value, node.kind);
            value = node.defaults.canonicalize(value);
            if (!node.defaults.normalizer().formula_text.empty())
            {
                value = formula(node.defaults.normalizer().formula_tree, &value);
                check_value(value, node.kind);
            }
            shape(node, value);
            resolved_[name] = value;
            visiting_.pop_back();
            return value;
        }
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
        if ((result.kind == Kind::Integer && node.kind == Kind::Real)
            || (result.kind == Kind::Real && node.kind == Kind::Integer)) { result.kind = node.kind; }
        check_value(result, node.kind);
        result = node.defaults.canonicalize(result);
        if (!node.defaults.normalizer().formula_text.empty())
        {
            result = formula(node.defaults.normalizer().formula_tree, &result);
            check_value(result, node.kind);
        }
        shape(node, result);
        resolved_[name] = result;
        visiting_.pop_back();
        return result;
    }

    void shape(const DefaultNode& node, InputValue& value)
    {
        const InputValue& partial = node.defaults.partial();
        if (partial.kind != Kind::Unknown)
        {
            if (partial.kind != value.kind) { throw std::invalid_argument("Mistyped tuple default for " + node.name); }
            const std::size_t count = value_size(value);
            if (count < value_size(partial))
            {
                if (value.kind == Kind::StringVector)
                {
                    value.strings.insert(value.strings.end(), partial.strings.begin() + count, partial.strings.end());
                }
                else
                {
                    value.numbers.insert(value.numbers.end(), partial.numbers.begin() + count, partial.numbers.end());
                }
            }
        }
        if (!node.defaults.has_shape()) { return; }
        const InputValue size = evaluate(node.defaults.length());
        const double count = scalar_number(size);
        if (count < 0 || count != std::floor(count)) { throw std::invalid_argument("Invalid vector length for " + node.name); }
        if (value_size(value) == count) { return; }
        if (value_size(value) == 1 && node.defaults.repeat_single())
        {
            value = repeat_value(value, count);
            return;
        }
        throw std::invalid_argument("INPUT vector " + node.name + " has " + std::to_string(value_size(value))
                                    + " values; expected " + size.format());
    }
};
} // namespace

InputValues resolve_input_defaults(const std::vector<DefaultNode>& nodes, const InputValues& supplied)
{
    const DefaultContext context;
    return resolve_input_defaults(nodes, supplied, context, DefaultStage::Numerical);
}

InputValues resolve_input_defaults(const std::vector<DefaultNode>& nodes, const InputValues& supplied,
                                   const DefaultContext& context, const DefaultStage through)
{
    validate_default_schema(nodes);
    Resolver resolver(nodes, supplied, context, through);
    return resolver.run();
}
} // namespace ModuleIO
