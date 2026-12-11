#include "input_default_helpers.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace ModuleIO
{
namespace DefaultDetail
{
using Kind = AvailabilityValueKind;

bool vector_kind(const Kind kind)
{
    return kind == Kind::IntegerVector || kind == Kind::RealVector || kind == Kind::StringVector;
}

std::size_t value_size(const InputValue& value)
{
    return value.kind == Kind::String || value.kind == Kind::StringVector ? value.strings.size() : value.numbers.size();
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

namespace
{
InputValue unary_operation(const std::string& op, const InputValue& value)
{
    if (op == "size")
    {
        const int size = static_cast<int>(value_size(value));
        return InputValue(size);
    }
    if (op == "lower" || op == "dir" || op == "str")
    {
        std::string text = value.format();
        if (op == "lower")
        {
            std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return std::tolower(c); });
        }
        if (op == "dir" && !text.empty() && text.back() != '/') { text += '/'; }
        return InputValue(text);
    }
    if (op == "not")
    {
        const bool result = !scalar_boolean(value);
        return InputValue(result);
    }
    double number = scalar_number(value);
    if (op == "negate") { number = -number; }
    if (op == "floor") { number = std::floor(number); }
    if (op == "ceil") { number = std::ceil(number); }
    if (op == "abs") { number = std::abs(number); }
    if (op == "int") { number = std::trunc(number); }
    InputValue result(number);
    if (op == "negate") { result.kind = value.kind; }
    if (op == "int") { result.kind = Kind::Integer; }
    return result;
}

InputValue replace_value(const InputValue& vector, const InputValue& marker, const InputValue& replacement)
{
    InputValue result = vector;
    if (result.kind == Kind::StringVector)
    {
        std::replace(result.strings.begin(), result.strings.end(), marker.strings.at(0), replacement.strings.at(0));
    }
    else if (result.kind == Kind::IntegerVector || result.kind == Kind::RealVector)
    {
        const double old_value = scalar_number(marker);
        const double new_value = scalar_number(replacement);
        std::replace(result.numbers.begin(), result.numbers.end(), old_value, new_value);
    }
    else { throw std::invalid_argument("replace requires a vector."); }
    return result;
}

InputValue element_at(const InputValue& value, const double index)
{
    if (index < 0 || index != std::floor(index) || index >= value_size(value))
    {
        throw std::invalid_argument("Default vector index is out of range.");
    }
    const std::size_t offset = static_cast<std::size_t>(index);
    if (value.kind == Kind::StringVector) { return InputValue(value.strings[offset]); }
    InputValue result(value.numbers[offset]);
    if (value.kind == Kind::IntegerVector) { result.kind = Kind::Integer; }
    return result;
}

bool equal_values(const InputValue& first, const InputValue& second)
{
    const bool numeric = (first.kind == Kind::Real || first.kind == Kind::Integer)
                         && (second.kind == Kind::Real || second.kind == Kind::Integer);
    return (first.kind == second.kind || numeric) && first.numbers == second.numbers && first.strings == second.strings;
}

InputValue numeric_operation(const std::string& op, const double a, const double b)
{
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
} // namespace

InputValue formula_operation(const std::string& op, const std::vector<InputValue>& args)
{
    const InputValue& first = args.at(0);
    if (args.size() == 1) { return unary_operation(op, first); }
    const InputValue& second = args.at(1);
    if (op == "replace") { return replace_value(first, second, args.at(2)); }
    if (op == "repeat")
    {
        const double count = scalar_number(second);
        return repeat_value(first, count);
    }
    if (op == "at")
    {
        const double index = scalar_number(second);
        return element_at(first, index);
    }
    if (op == "+" && first.kind == Kind::String && second.kind == Kind::String)
    {
        const std::string result = first.strings.at(0) + second.strings.at(0);
        return InputValue(result);
    }
    if (op == "==" || op == "!=")
    {
        const bool equal = equal_values(first, second);
        const bool result = op == "==" ? equal : !equal;
        return InputValue(result);
    }
    if (op == "count")
    {
        int count = 0;
        if (first.kind == Kind::StringVector)
        {
            count = std::count(first.strings.begin(), first.strings.end(), second.strings.at(0));
        }
        else { count = std::count(first.numbers.begin(), first.numbers.end(), second.numbers.at(0)); }
        return InputValue(count);
    }
    const double a = scalar_number(first);
    const double b = scalar_number(second);
    return numeric_operation(op, a, b);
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

} // namespace DefaultDetail
} // namespace ModuleIO
