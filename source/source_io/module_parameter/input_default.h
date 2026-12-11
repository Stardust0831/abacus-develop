#ifndef MODULE_IO_INPUT_DEFAULT_H
#define MODULE_IO_INPUT_DEFAULT_H

#include "input_domain.h"

namespace ModuleIO
{
/// INPUT-only layers. Structure facts and rank-local runtime state are supplied
/// at their existing later boundaries, never guessed from INPUT initializers.
enum class DefaultStage
{
    Unmigrated,
    Calculation,
    Method,
    Numerical
};

struct DefaultExpression
{
    InputValue literal;
    std::string reference;
    double factor = 1.0;

    static DefaultExpression value(const InputValue& literal);
    static DefaultExpression scaled(const std::string& reference, double factor);
    std::string format() const;
};

struct DefaultCase
{
    AvailabilityExpr when;
    std::string supplied;
    std::string omitted;
    DefaultExpression result;
    std::string required_by;
};

/// A scalar omission contract. Cases must be disjoint; requirements take
/// precedence over ordinary defaults but never replace an explicit request.
class InputDefault
{
  public:
    void set(DefaultStage stage, const InputValue& fallback);
    void set(DefaultStage stage, const DefaultExpression& fallback);
    void set_inactive(DefaultStage stage, const InputValue& storage);
    void add_case(const std::string& when, const DefaultExpression& result);
    void add_case(const std::string& when, const InputValue& result);
    void add_supplied_case(const std::string& supplied, const DefaultExpression& result);
    void add_omitted_case(const std::string& omitted, const std::string& when,
                          const DefaultExpression& result);
    void add_omitted_case(const std::string& omitted, const std::string& when,
                          const InputValue& result);
    void add_requirement(const std::string& owner, const InputRequirement& rule,
                         const std::string& target, AvailabilityValueKind kind);
    bool enabled() const;
    DefaultStage stage() const;
    bool inactive_fallback() const;
    const DefaultExpression& fallback() const;
    const std::vector<DefaultCase>& cases() const;
    const std::vector<DefaultCase>& requirements() const;
    std::string format() const;

  private:
    DefaultStage stage_ = DefaultStage::Unmigrated;
    bool inactive_fallback_ = false;
    DefaultExpression fallback_;
    std::vector<DefaultCase> cases_;
    std::vector<DefaultCase> requirements_;
};

struct DefaultNode
{
    std::string name;
    AvailabilityValueKind kind;
    InputDefault defaults;
};

std::string default_stage_name(DefaultStage stage);

/// Validate the closed migrated dependency set, including layer boundaries.
void validate_default_schema(const std::vector<DefaultNode>& nodes);

/// Pure resolution: no mutable Parameter, global state, or arbitrary callbacks.
/// Only selected expression edges are followed. Explicit values are fixed roots.
/// Throws a diagnostic on cycles, ambiguous cases, or conflicting requirements.
InputValues resolve_input_defaults(const std::vector<DefaultNode>& nodes,
                                   const InputValues& supplied);
} // namespace ModuleIO

#endif // MODULE_IO_INPUT_DEFAULT_H
