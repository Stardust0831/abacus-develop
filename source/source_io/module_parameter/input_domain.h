#ifndef MODULE_IO_INPUT_DOMAIN_H
#define MODULE_IO_INPUT_DOMAIN_H

#include "availability_validator.h"
#include <functional>
#include <map>
#include <string>
#include <vector>

class Parameter;

namespace ModuleIO
{
// Read-only typed snapshots. Integer INPUT fields fit exactly in double storage.
struct InputValue
{
    AvailabilityValueKind kind = AvailabilityValueKind::Unknown;
    std::vector<double> numbers;
    std::vector<std::string> strings;
    InputValue() = default;
    explicit InputValue(int value);
    explicit InputValue(double value);
    explicit InputValue(bool value);
    explicit InputValue(const std::string& value);
    explicit InputValue(const std::vector<int>& value);
    explicit InputValue(const std::vector<double>& value);
    explicit InputValue(const std::vector<std::string>& value);
    std::string format() const;
    void assign_to(int& value) const;
    void assign_to(double& value) const;
    void assign_to(bool& value) const;
    void assign_to(std::string& value) const;
    void assign_to(std::vector<int>& value) const;
    void assign_to(std::vector<double>& value) const;
    void assign_to(std::vector<std::string>& value) const;
};
using InputValues = std::map<std::string, InputValue>;

InputValue parse_input_scalar(AvailabilityValueKind kind, const std::string& token);

bool evaluate_input_condition(const AvailabilityExpr& expression, const InputValues& values);
std::string input_manual_link(const std::string& label);
std::string input_diagnostic(const std::string& label, const std::string& value,
                             const std::string& origin, const std::string& expected);

struct InputRequirement
{
    AvailabilityExpr when;
    AvailabilityExpr require;
    bool resolve_defaults = false;
};

class InputDomain
{
  public:
    InputDomain() = default;
    void bind(AvailabilityValueKind kind, const std::function<InputValue(const Parameter&)>& getter);
    void bind(AvailabilityValueKind kind, const std::function<InputValue(const Parameter&)>& getter,
              const std::function<void(Parameter&, const InputValue&)>& setter);
    void assign(Parameter& input, const InputValue& value) const;
    void scalar();
    void allow_empty_string();
    bool accepts_empty_string() const;
    void tuple(const std::vector<AvailabilityValueKind>& fields,
               const std::vector<int>& counts, bool boolean_integer);
    bool is_tuple() const;
    InputValue parse_tuple(const std::vector<std::string>& tokens) const;
    const std::vector<AvailabilityValueKind>& tuple_fields() const;
    const std::vector<int>& tuple_counts() const;
    bool tuple_boolean_integer() const;
    void set_choices(const std::vector<std::string>& choices);
    // Predicates use "value", e.g. "value>0 and value<=1".
    void set_rule(const std::string& rule);
    // Only effective defaults may be inactive; explicit input is always checked.
    void set_active_when(const std::string& condition);
    void add_requirement(const std::string& when, const std::string& require);
    void add_requirement(const std::string& when, const std::string& require, bool resolve_defaults);
    std::vector<AvailabilityCondition> choice_defaults(const InputValues& values) const;

    bool empty() const;
    bool bound() const;
    bool assignable() const { return static_cast<bool>(setter_); }
    bool can_write(const Parameter& input, const InputValues& values) const;
    AvailabilityValueKind kind() const;
    InputValue value(const Parameter& input) const;
    std::string format_choices() const;
    std::string format_rule() const;
    std::string format_requirements() const;
    const std::vector<std::string>& choices() const;
    const std::vector<InputRequirement>& requirements() const;
    void validate_schema(const std::string& label,
                         const std::map<std::string, AvailabilityValueKind>& types) const;
    std::string validate_explicit(const std::string& label, const std::vector<std::string>& tokens) const;
    std::string validate_resolved(const std::string& label, const InputValues& values) const;
    std::string validate_requirements(const std::string& label, const InputValues& values) const;
    std::string validate_requirements(const std::string& label, const InputValues& values,
                                     bool include_default_rules) const;

  private:
    AvailabilityValueKind kind_ = AvailabilityValueKind::Unknown;
    std::function<InputValue(const Parameter&)> getter_;
    std::function<void(Parameter&, const InputValue&)> setter_;
    bool scalar_ = false;
    bool allow_empty_string_ = false;
    std::vector<AvailabilityValueKind> tuple_fields_;
    std::vector<int> tuple_counts_;
    bool tuple_boolean_integer_ = false;
    std::vector<std::string> choices_;
    AvailabilityExpr rule_;
    AvailabilityExpr active_when_;
    std::vector<InputRequirement> requirements_;
    bool accepts(const InputValue& value) const;
    std::string expected() const;
};
} // namespace ModuleIO
#endif // MODULE_IO_INPUT_DOMAIN_H
