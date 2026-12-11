#include "input_default.h"

#include <algorithm>
#include <cmath>
#include <cctype>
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

class FormulaParser
{
  public:
    explicit FormulaParser(const std::string& text) : text_(text) {}
    DefaultFormula parse()
    {
        DefaultFormula result = expression(0);
        whitespace();
        if (position_ != text_.size()) { fail(); }
        return result;
    }
  private:
    const std::string& text_;
    std::size_t position_ = 0;
    void whitespace()
    {
        while (position_ < text_.size() && std::isspace(static_cast<unsigned char>(text_[position_]))) { ++position_; }
    }
    void fail() const { throw std::invalid_argument("Invalid default formula at " + std::to_string(position_) + ": " + text_); }
    bool take(const std::string& token)
    {
        whitespace();
        if (text_.compare(position_, token.size(), token) != 0) { return false; }
        if (std::isalpha(static_cast<unsigned char>(token[0])) && position_ + token.size() < text_.size())
        {
            const char next = text_[position_ + token.size()];
            if (std::isalnum(static_cast<unsigned char>(next)) || next == '_') { return false; }
        }
        position_ += token.size();
        return true;
    }
    DefaultFormula primary()
    {
        whitespace();
        DefaultFormula node;
        if (position_ == text_.size()) { fail(); }
        if (take("("))
        {
            node = expression(0);
            if (!take(")")) { fail(); }
            return node;
        }
        if (take("-"))
        {
            node.operation = "negate";
            node.arguments.push_back(primary());
            return node;
        }
        if (take("not"))
        {
            node.operation = "not";
            node.arguments.push_back(primary());
            return node;
        }
        const char start = text_[position_];
        if (start == '\'' || start == '"')
        {
            ++position_;
            const std::size_t begin = position_;
            while (position_ < text_.size() && text_[position_] != start) { ++position_; }
            if (position_ == text_.size()) { fail(); }
            const std::string literal = text_.substr(begin, position_ - begin);
            node.literal = InputValue(literal);
            ++position_;
            return node;
        }
        if (std::isdigit(static_cast<unsigned char>(start)) || start == '.')
        {
            std::size_t used = 0;
            const std::string tail = text_.substr(position_);
            const double number = std::stod(tail, &used);
            const std::string token = tail.substr(0, used);
            position_ += used;
            if (token.find_first_of(".eE") == std::string::npos)
            {
                node.literal = parse_input_scalar(Kind::Integer, token);
            }
            else { node.literal = InputValue(number); }
            return node;
        }
        const std::size_t begin = position_;
        while (position_ < text_.size())
        {
            const char next = text_[position_];
            if (!std::isalnum(static_cast<unsigned char>(next)) && next != '_') { break; }
            ++position_;
        }
        if (begin == position_) { fail(); }
        const std::string name = text_.substr(begin, position_ - begin);
        if (name == "true" || name == "false")
        {
            const bool value = name == "true";
            node.literal = InputValue(value);
        }
        else if (take("("))
        {
            node.operation = name;
            if (!take(")"))
            {
                do { node.arguments.push_back(expression(0)); } while (take(","));
                if (!take(")")) { fail(); }
            }
        }
        else { node.reference = name; }
        return node;
    }
    DefaultFormula expression(const int minimum)
    {
        DefaultFormula left = primary();
        const std::vector<std::vector<std::string>> operators = {{"or"}, {"and"}, {"==", "!=", "<=", ">=", "<", ">"}, {"+", "-"}, {"*", "/"}};
        while (true)
        {
            std::string selected;
            int precedence = -1;
            for (int level = minimum; level < static_cast<int>(operators.size()) && selected.empty(); ++level)
            {
                for (const std::string& candidate : operators[level])
                {
                    if (take(candidate)) { selected = candidate; precedence = level; break; }
                }
            }
            if (selected.empty()) { return left; }
            DefaultFormula node;
            node.operation = selected;
            node.arguments.push_back(left);
            const int next_precedence = precedence + 1;
            node.arguments.push_back(expression(next_precedence));
            left = node;
        }
    }
};

bool vector_kind(const Kind kind)
{
    return kind == Kind::IntegerVector || kind == Kind::RealVector || kind == Kind::StringVector;
}

std::size_t value_size(const InputValue& value)
{
    return value.kind == Kind::String || value.kind == Kind::StringVector ? value.strings.size() : value.numbers.size();
}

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

double scalar_number(const InputValue& value)
{
    if ((value.kind != Kind::Integer && value.kind != Kind::Real) || value.numbers.size() != 1)
    {
        throw std::invalid_argument("Expected a numeric scalar in default formula.");
    }
    return value.numbers[0];
}

bool scalar_boolean(const InputValue& value)
{
    if (value.kind != Kind::Boolean || value.numbers.size() != 1)
    {
        throw std::invalid_argument("Expected a Boolean in default formula.");
    }
    return value.numbers[0] != 0;
}

InputValue repeat_value(const InputValue& value, const double count)
{
    if (!std::isfinite(count) || count < 0 || count != std::floor(count) || count > 10000000)
    {
        throw std::invalid_argument("Default vector length must be a nonnegative integer <= 10000000.");
    }
    if (value_size(value) != 1) { throw std::invalid_argument("repeat requires one element."); }
    const std::size_t length = static_cast<std::size_t>(count);
    InputValue result;
    if (value.kind == Kind::String || value.kind == Kind::StringVector)
    {
        result.kind = Kind::StringVector;
        result.strings.assign(length, value.strings[0]);
    }
    else
    {
        result.kind = value.kind == Kind::Integer || value.kind == Kind::IntegerVector ? Kind::IntegerVector : Kind::RealVector;
        result.numbers.assign(length, value.numbers[0]);
    }
    return result;
}

InputValue formula_operation(const std::string& op, const std::vector<InputValue>& args)
{
    const InputValue& first = args.at(0);
    if (op == "size") { const int size = static_cast<int>(value_size(first)); return InputValue(size); }
    if (op == "lower" || op == "dir" || op == "str")
    {
        std::string text = first.format();
        if (op == "lower")
        {
            std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return std::tolower(c); });
        }
        if (op == "dir" && (text.empty() || text.back() != '/')) { text += '/'; }
        return InputValue(text);
    }
    if (op == "not") { const bool result = !scalar_boolean(first); return InputValue(result); }
    if (op == "negate")
    {
        const double number = -scalar_number(first);
        InputValue result(number);
        result.kind = first.kind;
        return result;
    }
    if (op == "floor" || op == "ceil" || op == "abs" || op == "int" || op == "real")
    {
        double number = scalar_number(first);
        if (op == "floor") { number = std::floor(number); }
        if (op == "ceil") { number = std::ceil(number); }
        if (op == "abs") { number = std::abs(number); }
        if (op == "int") { number = std::trunc(number); }
        InputValue result(number);
        if (op == "int") { result.kind = Kind::Integer; }
        return result;
    }
    const InputValue& second = args.at(1);
    if (op == "replace")
    {
        InputValue result = first;
        const InputValue& replacement = args.at(2);
        if (result.kind == Kind::StringVector)
        {
            std::replace(result.strings.begin(), result.strings.end(), second.strings.at(0), replacement.strings.at(0));
        }
        else if (result.kind == Kind::IntegerVector || result.kind == Kind::RealVector)
        {
            const double marker = scalar_number(second);
            const double value = scalar_number(replacement);
            std::replace(result.numbers.begin(), result.numbers.end(), marker, value);
        }
        else { throw std::invalid_argument("replace requires a vector."); }
        return result;
    }
    if (op == "repeat") { const double count = scalar_number(second); return repeat_value(first, count); }
    if (op == "at")
    {
        const double index = scalar_number(second);
        if (index < 0 || index != std::floor(index) || index >= value_size(first))
        {
            throw std::invalid_argument("Default vector index is out of range.");
        }
        const std::size_t offset = static_cast<std::size_t>(index);
        if (first.kind == Kind::StringVector) { return InputValue(first.strings[offset]); }
        InputValue result(first.numbers[offset]);
        if (first.kind == Kind::IntegerVector) { result.kind = Kind::Integer; }
        return result;
    }
    if (op == "+" && first.kind == Kind::String && second.kind == Kind::String)
    {
        const std::string result = first.strings.at(0) + second.strings.at(0);
        return InputValue(result);
    }
    if (op == "==" || op == "!=")
    {
        const bool numeric = (first.kind == Kind::Real || first.kind == Kind::Integer)
                             && (second.kind == Kind::Real || second.kind == Kind::Integer);
        const bool equal = (first.kind == second.kind || numeric) && first.numbers == second.numbers && first.strings == second.strings;
        const bool result = op == "==" ? equal : !equal;
        return InputValue(result);
    }
    if (op == "count")
    {
        int count = 0;
        if (first.kind == Kind::StringVector) { count = std::count(first.strings.begin(), first.strings.end(), second.strings.at(0)); }
        else { count = std::count(first.numbers.begin(), first.numbers.end(), second.numbers.at(0)); }
        return InputValue(count);
    }
    const double a = scalar_number(first);
    const double b = scalar_number(second);
    if (op == "<") { const bool result = a < b; return InputValue(result); }
    if (op == ">") { const bool result = a > b; return InputValue(result); }
    if (op == "<=") { const bool result = a <= b; return InputValue(result); }
    if (op == ">=") { const bool result = a >= b; return InputValue(result); }
    double number = 0;
    if (op == "+") { number = a + b; }
    else if (op == "-") { number = a - b; }
    else if (op == "*") { number = a * b; }
    else if (op == "/")
    {
        if (b == 0) { throw std::invalid_argument("Division by zero in INPUT default formula."); }
        number = a / b;
    }
    else if (op == "max") { number = std::max(a, b); }
    else if (op == "min") { number = std::min(a, b); }
    else { throw std::invalid_argument("Unknown INPUT default operation: " + op); }
    return InputValue(number);
}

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
    if (value.kind != kind) { throw std::invalid_argument("Default result has the wrong declared type."); }
    if (vector_kind(kind))
    {
        const Kind scalar = kind == Kind::StringVector ? Kind::String : kind == Kind::IntegerVector ? Kind::Integer : Kind::Real;
        for (std::size_t index = 0; index < value_size(value); ++index)
        {
            InputValue element;
            element.kind = scalar;
            if (kind == Kind::StringVector) { element.strings.push_back(value.strings[index]); }
            else { element.numbers.push_back(value.numbers[index]); }
            check_value(element, scalar);
        }
        return;
    }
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
    if (!rule.predicate.formula_text.empty()) { return rule.predicate.formula_text; }
    if (!rule.supplied.empty()) { return "supplied(" + rule.supplied + ")"; }
    const std::string condition = rule.when.to_string();
    if (!rule.omitted.empty()) { return "omitted(" + rule.omitted + ") and " + condition; }
    return condition.empty() ? "always" : condition;
}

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

DefaultExpression DefaultExpression::formula(const std::string& text)
{
    DefaultExpression result;
    result.formula_text = text;
    FormulaParser parser(text);
    result.formula_tree = parser.parse();
    return result;
}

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
    if (!formula_text.empty()) { return formula_text; }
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
                try { check_value(rule.result.literal, node.kind); }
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
