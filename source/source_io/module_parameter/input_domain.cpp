#include "input_domain.h"

#include <algorithm>
#include <cctype>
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

std::string join(const std::vector<std::string>& values, const std::string& separator)
{
    std::ostringstream out;
    for (size_t i = 0; i < values.size(); ++i)
    {
        if (i != 0) { out << separator; }
        out << values[i];
    }
    return out.str();
}

InputValue parse_scalar(const Kind kind, const std::string& token)
{
    size_t consumed = 0;
    if (kind == Kind::String) { return InputValue(token); }
    if (kind == Kind::Boolean)
    {
        std::string lower = token;
        std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return std::tolower(c); });
        const std::vector<std::string> yes = {"true", "1", "t", "yes", "y", "on", ".true."};
        const std::vector<std::string> no = {"false", "0", "f", "no", "n", "off", ".false."};
        if (std::find(yes.begin(), yes.end(), lower) != yes.end()) { return InputValue(true); }
        if (std::find(no.begin(), no.end(), lower) != no.end()) { return InputValue(false); }
    }
    else if (kind == Kind::Integer)
    {
        const int parsed = std::stoi(token, &consumed);
        if (consumed == token.size()) { return InputValue(parsed); }
    }
    else if (kind == Kind::Real)
    {
        const double parsed = std::stod(token, &consumed);
        if (consumed == token.size() && std::isfinite(parsed)) { return InputValue(parsed); }
    }
    throw std::invalid_argument("Invalid scalar INPUT value: " + token);
}

Kind element_kind(const Kind kind)
{
    if (kind == Kind::IntegerVector) { return Kind::Integer; }
    if (kind == Kind::RealVector) { return Kind::Real; }
    if (kind == Kind::StringVector) { return Kind::String; }
    return kind;
}

bool compare(const InputValue& actual, const std::string& op, const std::string& literal)
{
    const Kind scalar_kind = element_kind(actual.kind);
    const InputValue rhs = parse_scalar(scalar_kind, literal);
    if (scalar_kind == Kind::String)
    {
        if (op == "contains")
        {
            return std::find(actual.strings.begin(), actual.strings.end(), literal) != actual.strings.end();
        }
        const bool equal = actual.strings.size() == 1 && actual.strings.front() == literal;
        return op == "!=" ? !equal : equal;
    }
    const double wanted = rhs.numbers.front();
    if (op == "contains")
    {
        return std::find(actual.numbers.begin(), actual.numbers.end(), wanted) != actual.numbers.end();
    }
    if (actual.numbers.size() != 1) { throw std::invalid_argument("Scalar INPUT comparison requires one value."); }
    const double number = actual.numbers.front();
    if (op == ">") { return number > wanted; }
    if (op == ">=") { return number >= wanted; }
    if (op == "<") { return number < wanted; }
    if (op == "<=") { return number <= wanted; }
    if (op == "!=") { return number != wanted; }
    return number == wanted;
}

// Infer only fixed equalities in conjunctions. Alternatives need a declared fallback.
bool equality_default(const AvailabilityExpr& expression, const std::string& target,
                      const InputValues& values, InputValue& result)
{
    if (expression.is_leaf())
    {
        const AvailabilityCondition& condition = expression.condition;
        if (condition.param != target || condition.op != "==" || condition.values.size() != 1) { return false; }
        const Kind kind = values.at(target).kind;
        result = parse_scalar(kind, condition.values.front());
        return true;
    }
    if (expression.op != "and") { return false; }
    for (const AvailabilityExpr& child : expression.children)
    {
        if (equality_default(child, target, values, result)) { return true; }
    }
    return false;
}

void validate_runtime_condition(const std::string& owner, const AvailabilityExpr& expression,
                                const std::map<std::string, Kind>& types)
{
    validate_availability_expr(owner, expression, types);
    if (expression.is_leaf())
    {
        const AvailabilityCondition& condition = expression.condition;
        if (condition.param.empty()) { return; }
        const Kind kind = types.at(condition.param);
        const Kind scalar_kind = element_kind(kind);
        if (kind != scalar_kind && condition.op != "contains")
        {
            throw std::invalid_argument("Runtime INPUT vector conditions require contains: " + owner);
        }
        for (const std::string& literal : condition.values) { parse_scalar(scalar_kind, literal); }
    }
    for (const AvailabilityExpr& child : expression.children) { validate_runtime_condition(owner, child, types); }
}

void collect_references(const AvailabilityExpr& expression, std::set<std::string>& references)
{
    if (expression.is_leaf() && !expression.condition.param.empty())
    {
        references.insert(expression.condition.param);
    }
    for (const AvailabilityExpr& child : expression.children) { collect_references(child, references); }
}

} // namespace

// Display the existing AST with readable spacing. Keep the canonical parser
// syntax and logical grouping intact; no parameter-specific prose is needed.
std::string format_input_condition(const AvailabilityExpr& expression)
{
    if (expression.is_leaf())
    {
        AvailabilityCondition condition = expression.condition;
        if (condition.param.empty()) { return ""; }
        if (condition.op == "==") { condition.op = " = "; }
        else if (condition.op != "in" && condition.op != "contains")
        {
            condition.op = " " + condition.op + " ";
        }
        return condition.to_string();
    }
    std::vector<std::string> clauses;
    for (const AvailabilityExpr& child : expression.children)
    {
        std::string clause = format_input_condition(child);
        if (!child.is_leaf()) { clause = "(" + clause + ")"; }
        clauses.push_back(clause);
    }
    const std::string separator = " " + expression.op + " ";
    return join(clauses, separator);
}

InputValue::InputValue(int value) : kind(Kind::Integer)
{
    numbers.push_back(static_cast<double>(value));
}
InputValue::InputValue(double value) : kind(Kind::Real), numbers{value} {}
InputValue::InputValue(bool value) : kind(Kind::Boolean)
{
    numbers.push_back(value ? 1 : 0);
}
InputValue::InputValue(const std::string& value) : kind(Kind::String), strings{value} {}
InputValue::InputValue(const std::vector<int>& value) : kind(Kind::IntegerVector)
{
    numbers.assign(value.begin(), value.end());
}
InputValue::InputValue(const std::vector<double>& value) : kind(Kind::RealVector), numbers(value) {}
InputValue::InputValue(const std::vector<std::string>& value) : kind(Kind::StringVector), strings(value) {}

InputValue::InputValue(const char* value) : kind(Kind::String) { strings.push_back(value); }
void InputValue::assign_to(int& value) const { value = static_cast<int>(numbers.front()); }
void InputValue::assign_to(double& value) const { value = numbers.front(); }
void InputValue::assign_to(bool& value) const { value = numbers.front() != 0; }
void InputValue::assign_to(std::string& value) const { value = strings.front(); }
void InputValue::assign_to(std::vector<int>& value) const { value.assign(numbers.begin(), numbers.end()); }
void InputValue::assign_to(std::vector<double>& value) const { value = numbers; }
void InputValue::assign_to(std::vector<std::string>& value) const { value = strings; }

bool InputRequirement::satisfied(const InputValues& values) const
{
    if (target.empty()) { return evaluate_input_condition(require, values); }
    const InputValue& actual = values.at(target);
    if (element >= 0)
    {
        const int value = static_cast<int>(actual.numbers.at(element));
        return std::find(choices.begin(), choices.end(), value) != choices.end();
    }
    return actual.kind == required.kind && actual.numbers == required.numbers && actual.strings == required.strings;
}
std::string InputRequirement::format() const
{
    if (target.empty()) { return format_input_condition(require); }
    if (element < 0) { return input_equality(target, required); }
    const std::string name = target + "[" + std::to_string(element) + "]";
    if (choices.size() == 1) { return input_equality(name, required); }
    std::vector<std::string> alternatives;
    for (const int choice : choices)
    {
        const InputValue value(choice);
        alternatives.push_back("(" + input_equality(name, value) + ")");
    }
    return join(alternatives, " or ");
}
std::vector<std::string> InputRequirement::references() const
{
    std::vector<std::string> result = input_references(require);
    if (!target.empty()) { result.push_back(target); }
    return result;
}

bool InputRequirement::default_for(const std::string& name, const InputValues& values, InputValue& result) const
{
    if (!evaluate_input_condition(when, values)) { return false; }
    if (name == target)
    {
        if (element < 0) { result = required; return true; }
        if (satisfied(values)) { return false; }
        result = values.at(target);
        result.numbers.at(element) = required.numbers.front();
        return true;
    }
    if (equality_default(require, name, values, result)) { return true; }
    const InputValues::const_iterator fallback = fallbacks.find(name);
    if (fallback == fallbacks.end() || satisfied(values)) { return false; }
    result = fallback->second;
    return true;
}

std::string InputValue::format() const
{
    if (kind == Kind::String || kind == Kind::StringVector) { return join(strings, " "); }
    std::ostringstream out;
    out << std::setprecision(std::numeric_limits<double>::max_digits10);
    for (size_t i = 0; i < numbers.size(); ++i)
    {
        if (i != 0) { out << ' '; }
        if (kind == Kind::Boolean) { out << (numbers[i] != 0 ? "true" : "false"); }
        else { out << numbers[i]; }
    }
    return out.str();
}

std::vector<std::string> input_references(const AvailabilityExpr& expression)
{
    std::set<std::string> references;
    collect_references(expression, references);
    return {references.begin(), references.end()};
}

std::string input_equality(const std::string& label, const InputValue& expected)
{
    std::string value = expected.format();
    if (element_kind(expected.kind) != expected.kind) { value = "[" + value + "]"; }
    return label + " = " + value;
}

std::string input_product(const std::string& label, const std::vector<std::string>& factors,
                               const std::vector<std::string>& divisors,
                               const double numerator, const double denominator)
{
    std::ostringstream out;
    out << std::setprecision(12) << label << " = ";
    if (numerator != 1.0 || factors.empty()) { out << numerator; }
    for (size_t i = 0; i < factors.size(); ++i)
    {
        if (i != 0 || numerator != 1.0) { out << " * "; }
        out << factors[i];
    }
    if (denominator != 1.0) { out << " / " << denominator; }
    for (const std::string& divisor : divisors) { out << " / " << divisor; }
    return out.str();
}

bool evaluate_input_condition(const AvailabilityExpr& expression, const InputValues& values)
{
    if (expression.is_leaf())
    {
        const AvailabilityCondition& condition = expression.condition;
        if (condition.param.empty()) { return true; }
        const InputValue& actual = values.at(condition.param);
        for (const std::string& literal : condition.values)
        {
            if (compare(actual, condition.op, literal)) { return true; }
        }
        return false;
    }
    for (const AvailabilityExpr& child : expression.children)
    {
        const bool result = evaluate_input_condition(child, values);
        if (expression.op == "and" && !result) { return false; }
        if (expression.op == "or" && result) { return true; }
    }
    return expression.op == "and";
}

std::string input_manual_link(const std::string& label)
{
    std::string anchor = label;
    std::replace(anchor.begin(), anchor.end(), '_', '-');
    return "https://abacus.deepmodeling.com/en/latest/advanced/input_files/input-main.html#" + anchor;
}

std::string input_diagnostic(const std::string& label, const std::string& value,
                             const std::string& origin, const std::string& expected)
{
    InputValues values;
    InputRequests requests;
    if (origin == "explicit") { requests[label] = value; }
    else { values[label] = InputValue(value); }
    return input_diagnostic(label, "", expected, values, requests);
}

std::string input_diagnostic(const std::string& label, const std::string& when,
                             const std::string& requirement, const InputValues& values,
                             const InputRequests& requests)
{
    std::ostringstream out;
    out << "ERROR: INPUT requirement not satisfied for '" << label << "'.\n\n";
    if (when.empty()) { out << "The following is required:\n"; }
    else { out << "When " << when << ", the following is required:\n"; }
    out << "  " << requirement << "\n\nCurrent settings:\n";
    std::set<std::string> related;
    for (const InputValues::value_type& value : values) { related.insert(value.first); }
    for (const InputRequests::value_type& request : requests) { related.insert(request.first); }
    related.erase(label);
    std::vector<std::string> names = {label};
    names.insert(names.end(), related.begin(), related.end());
    for (const std::string& name : names)
    {
        const InputRequests::const_iterator request = requests.find(name);
        const InputValues::const_iterator value = values.find(name);
        if (request == requests.end() && value == values.end()) { continue; }
        out << "  " << name << " = ";
        if (request != requests.end())
        {
            if (request->second.empty()) { out << "<empty>"; }
            else { out << request->second; }
            out << " (explicitly set in INPUT)\n";
        }
        else { out << value->second.format() << " (resolved)\n"; }
    }
    out << "\nDocumentation:\n";
    for (const std::string& name : names) { out << "  " << input_manual_link(name) << '\n'; }
    return out.str();
}

void InputDomain::bind(const Kind kind, const std::function<InputValue(const Parameter&)>& getter)
{
    kind_ = kind;
    getter_ = getter;
}
void InputDomain::bind(const Kind kind, const std::function<InputValue(const Parameter&)>& getter,
                       const std::function<void(Parameter&, const InputValue&)>& setter)
{
    bind(kind, getter);
    setter_ = setter;
}
void InputDomain::assign(Parameter& input, const InputValue& value) const { setter_(input, value); }
void InputDomain::default_when(const std::string& when, const InputValue& value)
{
    const std::string description = value.format();
    default_from(when, description, [value](const Parameter&) { return value; });
}
void InputDomain::default_from(const std::string& when, const std::string& expression,
                               const std::function<InputValue(const Parameter&)>& value)
{
    InputDefault rule;
    rule.when = parse_availability(when);
    rule.value = value;
    rule.description = expression;
    defaults_.push_back(rule);
}
bool InputDomain::has_defaults() const { return !defaults_.empty(); }
void InputDomain::apply_default(Parameter& input, const InputValues& values) const
{
    for (const InputDefault& rule : defaults_)
    {
        if (!evaluate_input_condition(rule.when, values)) { continue; }
        const InputValue resolved = rule.value(input);
        assign(input, resolved);
        return;
    }
}
std::string InputDomain::format_defaults(const std::string& summary) const
{
    std::vector<std::string> rendered;
    if (!summary.empty()) { rendered.push_back(summary); }
    for (const InputDefault& rule : defaults_)
    {
        const std::string when = rule.when.to_string();
        const std::string text = when.empty() ? rule.description : "When " + when + ": " + rule.description;
        if (text != summary) { rendered.push_back(text); }
    }
    return join(rendered, "; ");
}
const std::vector<InputRequirement>& InputDomain::requirements() const { return requirements_; }
void InputDomain::require_when(const std::string& when, const std::string& require)
{
    require_when(when, require, {});
}
void InputDomain::require_when(const std::string& when, const std::string& require, const InputValues& fallbacks)
{
    add_requirement(when, require);
    requirements_.back().resolve_defaults = true;
    requirements_.back().fallbacks = fallbacks;
}
void InputDomain::require_when(const std::string& when, const InputValues& required)
{
    for (const InputValues::value_type& value : required)
    {
        InputRequirement rule;
        rule.when = parse_availability(when);
        rule.target = value.first;
        rule.required = value.second;
        rule.resolve_defaults = true;
        requirements_.push_back(rule);
    }
}
void InputDomain::require_element(const std::string& when, const std::string& target, const int index,
                                   const std::vector<int>& choices, const int fallback)
{
    InputRequirement rule;
    rule.when = parse_availability(when);
    rule.target = target;
    rule.required = InputValue(fallback);
    rule.element = index;
    rule.choices = choices;
    rule.resolve_defaults = true;
    requirements_.push_back(rule);
}
void InputDomain::set_size(const int size) { size_ = size; }
std::string InputDomain::validate_size(const std::string& label, const InputValue& value,
                                       const InputRequests& requests) const
{
    if (size_ < 0) { return ""; }
    const size_t count = value.numbers.size() + value.strings.size();
    if (count == static_cast<size_t>(size_)) { return ""; }
    const std::string requirement = "count(" + label + ") = " + std::to_string(size_);
    const InputValues values = {{label, value}};
    return input_diagnostic(label, "", requirement, values, requests);
}
void InputDomain::scalar() { scalar_ = true; }
void InputDomain::set_choices(const std::vector<std::string>& choices)
{
    const std::set<std::string> unique(choices.begin(), choices.end());
    if (choices.empty() || unique.size() != choices.size())
    {
        throw std::invalid_argument("INPUT choices must be nonempty and unique.");
    }
    choices_ = choices;
    scalar_ = true;
}
void InputDomain::set_rule(const std::string& rule)
{
    rule_ = parse_availability(rule);
    scalar_ = true;
}
void InputDomain::set_active_when(const std::string& condition) { active_when_ = parse_availability(condition); }
void InputDomain::add_requirement(const std::string& when, const std::string& require)
{
    InputRequirement rule;
    rule.when = parse_availability(when);
    rule.require = parse_availability(require);
    requirements_.push_back(rule);
}

void InputDomain::add_choice_requirement(const std::string& owner, const std::string& choice,
                                         const std::string& when, const std::string& require)
{
    InputRequirement rule;
    AvailabilityExpr selected;
    selected.condition = {owner, "==", {choice}};
    rule.when = selected;
    rule.resolve_defaults = true;
    if (!when.empty())
    {
        const AvailabilityExpr context = parse_availability(when);
        rule.when = AvailabilityExpr();
        rule.when.op = "and";
        rule.when.children = {selected, context};
    }
    rule.require = parse_availability(require);
    requirements_.push_back(rule);
}
bool InputDomain::empty() const { return !scalar_; }
bool InputDomain::bound() const { return static_cast<bool>(getter_); }
bool InputDomain::can_write(const Parameter& input) const
{
    if (empty() || !bound()) { return true; }
    const InputValue resolved = value(input);
    return accepts(resolved);
}
Kind InputDomain::kind() const { return kind_; }
InputValue InputDomain::value(const Parameter& input) const { return getter_(input); }
std::string InputDomain::format_choices() const { return join(choices_, ", "); }
std::string InputDomain::format_rule() const
{
    if (size_ >= 0) { return "count(value) = " + std::to_string(size_); }
    return rule_.to_string();
}
const std::vector<std::string>& InputDomain::choices() const { return choices_; }

std::string InputDomain::format_requirements() const
{
    std::vector<std::string> rendered;
    for (const InputRequirement& rule : requirements_)
    {
        const std::string when = rule.when.to_string();
        const std::string condition = rule.target.empty() ? rule.require.to_string() : rule.format();
        std::string text = when.empty() ? condition : "When " + when + ": require " + condition;
        for (const InputValues::value_type& fallback : rule.fallbacks)
        {
            text += "; default " + input_equality(fallback.first, fallback.second) + " when omitted";
        }
        rendered.push_back(text);
    }
    return join(rendered, "; ");
}

void InputDomain::validate_schema(const std::string& label, const std::map<std::string, Kind>& types) const
{
    if (scalar_)
    {
        if (!bound() || (kind_ != Kind::Integer && kind_ != Kind::Real && kind_ != Kind::String && kind_ != Kind::Boolean))
        {
            throw std::invalid_argument("Missing scalar INPUT binding for " + label);
        }
        for (const std::string& choice : choices_) { parse_scalar(kind_, choice); }
        const std::map<std::string, Kind> domain_types = {{"value", kind_}};
        validate_runtime_condition(label, rule_, domain_types);
    }
    validate_runtime_condition(label, active_when_, types);
    for (const InputDefault& rule : defaults_) { validate_runtime_condition(label, rule.when, types); }
    for (const InputRequirement& rule : requirements_)
    {
        validate_runtime_condition(label, rule.when, types);
        validate_runtime_condition(label, rule.require, types);
    }
}

bool InputDomain::accepts(const InputValue& value) const
{
    if (kind_ == Kind::Real && !std::isfinite(value.numbers.front())) { return false; }
    if (!choices_.empty())
    {
        bool found = false;
        for (const std::string& choice : choices_) { found = found || compare(value, "==", choice); }
        if (!found) { return false; }
    }
    const InputValues values = {{"value", value}};
    return evaluate_input_condition(rule_, values);
}

std::string InputDomain::expected() const
{
    std::string type;
    if (kind_ == Kind::Integer) { type = "Integer"; }
    else if (kind_ == Kind::Real) { type = "finite Real"; }
    else if (kind_ == Kind::Boolean) { type = "Boolean (true/false, 1/0, t/f, yes/no, y/n, on/off, .true./.false.)"; }
    else { type = "String"; }
    std::string result = "Expected one " + type;
    if (!choices_.empty()) { result += " from {" + format_choices() + "}"; }
    if (!format_rule().empty()) { result += " satisfying " + format_rule(); }
    return result + ".";
}

std::string InputDomain::validate_explicit(const std::string& label, const std::vector<std::string>& tokens) const
{
    if (empty()) { return ""; }
    if (tokens.size() == 1)
    {
        try
        {
            const InputValue parsed = parse_scalar(kind_, tokens.front());
            if (accepts(parsed)) { return ""; }
        }
        catch (const std::invalid_argument&) {}
        catch (const std::out_of_range&) {}
    }
    const std::string supplied = join(tokens, " ");
    const std::string requirement = expected();
    return input_diagnostic(label, supplied, "explicit", requirement);
}

std::string InputDomain::validate_resolved(const std::string& label, const InputValues& values) const
{
    if (!evaluate_input_condition(active_when_, values)) { return ""; }
    if (empty() && size_ < 0) { return ""; }
    const InputValue& actual = values.at(label);
    const std::string size_error = validate_size(label, actual, {});
    if (!size_error.empty() || empty()) { return size_error; }
    if (accepts(actual)) { return ""; }
    const std::string rendered = actual.format();
    const std::string requirement = expected();
    return input_diagnostic(label, rendered, "resolved", requirement);
}

std::string InputDomain::validate_requirements(const std::string& label, const InputValues& values) const
{
    const InputRequests requests;
    return this->validate_requirements(label, values, requests);
}

std::string InputDomain::validate_requirements(const std::string& label, const InputValues& values,
                                             const InputRequests& requests) const
{
    std::string errors;
    for (const InputRequirement& rule : requirements_)
    {
        if (evaluate_input_condition(rule.when, values) && !rule.satisfied(values))
        {
            std::set<std::string> references = {label};
            collect_references(rule.when, references);
            const std::vector<std::string> targets = rule.references();
            references.insert(targets.begin(), targets.end());
            InputValues context;
            InputRequests supplied;
            for (const std::string& name : references)
            {
                const InputValues::const_iterator value = values.find(name);
                if (value != values.end()) { context.insert(*value); }
                const InputRequests::const_iterator request = requests.find(name);
                if (request != requests.end()) { supplied.insert(*request); }
            }
            const std::string when = format_input_condition(rule.when);
            const std::string requirement = rule.format();
            errors += input_diagnostic(label, when, requirement, context, supplied);
        }
    }
    return errors;
}
} // namespace ModuleIO
