#include "input_default.h"

#include <cctype>
#include <iomanip>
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

std::string display_value(const InputValue& value)
{
    if (value.kind != Kind::Real) { return value.format(); }
    std::ostringstream out;
    out << std::setprecision(12) << value.numbers.at(0);
    return out.str();
}

} // namespace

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

} // namespace ModuleIO
