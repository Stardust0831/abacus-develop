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
    explicit InputValue(const char* value);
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
using InputRequests = std::map<std::string, std::string>;

bool evaluate_input_condition(const AvailabilityExpr& expression, const InputValues& values);
std::string format_input_condition(const AvailabilityExpr& expression);
std::vector<std::string> input_references(const AvailabilityExpr& expression);
std::string input_equality(const std::string& label, const InputValue& expected);
std::string input_product(const std::string& label, const std::vector<std::string>& factors,
                          const std::vector<std::string>& divisors, double numerator, double denominator);
std::string input_manual_link(const std::string& label);
std::string input_diagnostic(const std::string& label, const std::string& when,
                             const std::string& requirement, const InputValues& values,
                             const InputRequests& requests);
std::string input_diagnostic(const std::string& label, const std::string& value,
                             const std::string& origin, const std::string& expected);

struct InputRequirement
{
    AvailabilityExpr when;
    AvailabilityExpr require;
    bool resolve_defaults = false;
    InputValues fallbacks;
    std::string target;
    InputValue required;
    int element = -1;
    std::vector<int> choices;
    bool satisfied(const InputValues& values) const;
    std::string format() const;
    std::vector<std::string> references() const;
    bool default_for(const std::string& target, const InputValues& values, InputValue& result) const;
};

struct InputDefault
{
    AvailabilityExpr when;
    std::function<InputValue(const Parameter&)> value;
    std::string description;
};

class InputDomain
{
  public:
    InputDomain() = default;
    void bind(AvailabilityValueKind kind, const std::function<InputValue(const Parameter&)>& getter);
    void bind(AvailabilityValueKind kind, const std::function<InputValue(const Parameter&)>& getter,
              const std::function<void(Parameter&, const InputValue&)>& setter);
    void assign(Parameter& input, const InputValue& value) const;
    void default_when(const std::string& when, const InputValue& value);
    void default_from(const std::string& when, const std::string& expression,
                      const std::function<InputValue(const Parameter&)>& value);
    bool has_defaults() const;
    void apply_default(Parameter& input, const InputValues& values) const;
    std::string format_defaults(const std::string& summary) const;
    const std::vector<InputRequirement>& requirements() const;
    void require_when(const std::string& when, const std::string& require);
    void require_when(const std::string& when, const std::string& require, const InputValues& fallbacks);
    void require_element(const std::string& when, const std::string& target, int index,
                         const std::vector<int>& choices, int fallback);
    void set_size(int size);
    std::string validate_size(const std::string& label, const InputValue& value,
                              const InputRequests& requests) const;
    void require_when(const std::string& when, const InputValues& required);
    void scalar();
    void set_choices(const std::vector<std::string>& choices);
    // Predicates use "value", e.g. "value>0 and value<=1".
    void set_rule(const std::string& rule);
    // Only effective defaults may be inactive; explicit input is always checked.
    void set_active_when(const std::string& condition);
    void add_requirement(const std::string& when, const std::string& require);
    void add_choice_requirement(const std::string& owner, const std::string& choice,
                                const std::string& when, const std::string& require);

    bool empty() const;
    bool bound() const;
    bool can_write(const Parameter& input) const;
    AvailabilityValueKind kind() const;
    InputValue value(const Parameter& input) const;
    std::string format_choices() const;
    std::string format_rule() const;
    std::string format_requirements() const;
    const std::vector<std::string>& choices() const;
    void validate_schema(const std::string& label,
                         const std::map<std::string, AvailabilityValueKind>& types) const;
    std::string validate_explicit(const std::string& label, const std::vector<std::string>& tokens) const;
    std::string validate_resolved(const std::string& label, const InputValues& values) const;
    std::string validate_requirements(const std::string& label, const InputValues& values) const;
    std::string validate_requirements(const std::string& label, const InputValues& values,
                                     const InputRequests& requests) const;

  private:
    AvailabilityValueKind kind_ = AvailabilityValueKind::Unknown;
    std::function<InputValue(const Parameter&)> getter_;
    std::function<void(Parameter&, const InputValue&)> setter_;
    std::vector<InputDefault> defaults_;
    int size_ = -1;
    bool scalar_ = false;
    std::vector<std::string> choices_;
    AvailabilityExpr rule_;
    AvailabilityExpr active_when_;
    std::vector<InputRequirement> requirements_;
    bool accepts(const InputValue& value) const;
    std::string expected() const;
};
} // namespace ModuleIO
#endif // MODULE_IO_INPUT_DOMAIN_H
