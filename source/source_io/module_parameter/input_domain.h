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
};
using InputValues = std::map<std::string, InputValue>;
using InputRequests = std::map<std::string, std::string>;

struct InputDiagnosticValue
{
    std::string label;
    std::string value;
    std::string origin;
};

/// A diagnostic constraint built from predicates or a small set of typed checks.
/// Factories own its rendering and collect the parameters needed for diagnostics.
class InputCheck
{
  public:
    static InputCheck predicate(const AvailabilityExpr& expression);
    static InputCheck predicate(const std::string& expression);
    static InputCheck equal(const std::string& label, const InputValue& expected);
    static InputCheck element_equal(const std::string& label, int index, const InputValue& expected);
    static InputCheck count(const std::string& label, const std::string& size_parameter);
    static InputCheck count(const std::string& label, int size);
    static InputCheck min_count(const std::string& label, int size);
    static InputCheck equivalent(const std::string& label, const std::string& alias);
    static InputCheck product(const std::string& label, const std::vector<std::string>& factors,
                              const std::vector<std::string>& divisors, double numerator, double denominator);
    static InputCheck any_different(const std::string& label, const InputValue& value);
    static InputCheck all_of(const std::vector<InputCheck>& checks);
    static InputCheck any_of(const std::vector<InputCheck>& checks);
    static InputCheck syntax(const std::string& label, const std::string& syntax);
    /// Display text; predicate registration still uses canonical condition syntax.
    const std::string& format() const { return expression_; }
    const std::vector<std::string>& references() const { return references_; }

  private:
    std::string expression_;
    std::vector<std::string> references_;
    static InputCheck combine(const std::vector<InputCheck>& checks, const std::string& operation);
};

/// Shared presentation for value errors, requirements and explicit conflicts.
struct InputDiagnostic
{
    InputDiagnosticValue input;
    std::vector<InputDiagnosticValue> context;
    InputCheck when;
    InputCheck requirement;
    std::string note;
};

bool evaluate_input_condition(const AvailabilityExpr& expression, const InputValues& values);
std::vector<std::string> input_rule_references(const InputCheck& when, const InputCheck& requirement);
std::string input_manual_link(const std::string& label);
std::string input_diagnostic(const InputDiagnostic& diagnostic);
std::string input_diagnostic(const std::string& label, const std::string& value,
                             const std::string& origin, const InputCheck& requirement);
std::string input_diagnostic(const std::string& label, const std::string& value,
                             const std::string& origin, const std::string& expected);

struct InputRequirement
{
    std::string owner;
    std::string choice;
    AvailabilityExpr when;
    AvailabilityExpr require;
    std::string reason;
};

class InputDomain
{
  public:
    InputDomain() = default;
    void bind(AvailabilityValueKind kind, const std::function<InputValue(const Parameter&)>& getter);
    void scalar();
    void set_choices(const std::vector<std::string>& choices);
    // Predicates use "value", e.g. "value>0 and value<=1".
    void set_rule(const std::string& rule);
    // Only effective defaults may be inactive; explicit input is always checked.
    void set_active_when(const std::string& condition);
    void add_requirement(const std::string& when, const std::string& require);
    void add_requirement(const std::string& when, const std::string& require, const std::string& reason);
    void add_choice_requirement(const std::string& owner, const std::string& choice,
                                const std::string& when, const std::string& require,
                                const std::string& reason);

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
