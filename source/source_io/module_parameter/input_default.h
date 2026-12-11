#ifndef MODULE_IO_INPUT_DEFAULT_H
#define MODULE_IO_INPUT_DEFAULT_H

#include "input_domain.h"

namespace ModuleIO
{
/// Facts enter at their owning boundary, never from INPUT storage initializers.
enum class DefaultStage
{
    Unmigrated,
    Calculation,
    Method,
    Numerical,
    Structure,
    Atomic
};

/// Facts supplied at the owning boundary, never obtained by a default callback.
struct AtomicDefaultContext
{
    bool ready = false;
    double valence_electrons = 0.0;
    double magnetization = 0.0;
    int local_orbitals = 0;
};

struct DefaultContext
{
    int processes = 1;
    bool mpi = false;
    bool elpa = false;
    bool gpu = false;
    bool lcao = false;
    bool structure_ready = false;
    int species = 0;
    AtomicDefaultContext atomic;
    InputValues values() const;
};

struct DefaultFormula
{
    std::string operation;
    std::string reference;
    InputValue literal;
    std::vector<DefaultFormula> arguments;
};

struct DefaultExpression
{
    InputValue literal;
    std::string reference;
    double factor = 1.0;
    std::string formula_text;
    DefaultFormula formula_tree;

    static DefaultExpression value(const InputValue& literal);
    static DefaultExpression scaled(const std::string& reference, double factor);
    static DefaultExpression formula(const std::string& text);
    std::string format() const;
};

struct DefaultCase
{
    AvailabilityExpr when;
    std::string supplied;
    std::string omitted;
    DefaultExpression result;
    std::string required_by;
    DefaultExpression predicate;
};

/// A typed omission contract. Cases must be disjoint; requirements take
/// precedence over ordinary defaults but never replace an explicit request.
class InputDefault
{
  public:
    void set(DefaultStage stage, const InputValue& fallback);
    void set(DefaultStage stage, const DefaultExpression& fallback);
    void set_inactive(DefaultStage stage, const InputValue& storage);
    void defer(const InputValue& pending);
    bool deferred() const;
    const InputValue& pending() const;
    void add_case(const std::string& when, const DefaultExpression& result);
    void add_case(const std::string& when, const InputValue& result);
    void add_supplied_case(const std::string& supplied, const DefaultExpression& result);
    void add_formula_case(const std::string& predicate, const DefaultExpression& result);
    void automatic(const InputValue& value);
    bool is_automatic(const InputValue& value) const;
    const std::vector<InputValue>& automatic_values() const;
    void add_alias(const InputValue& spelling, const InputValue& canonical);
    const std::vector<std::pair<InputValue, InputValue>>& aliases() const;
    InputValue canonicalize(const InputValue& value) const;
    void normalize(const std::string& formula);
    const DefaultExpression& normalizer() const;
    void shape(const DefaultExpression& length, bool repeat_single);
    const DefaultExpression& length() const;
    bool repeat_single() const;
    bool has_shape() const;
    void partial(const InputValue& components);
    const InputValue& partial() const;
    void require(const std::string& formula, const std::string& diagnostic);
    const std::vector<std::pair<DefaultExpression, std::string>>& constraints() const;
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
    std::vector<InputValue> automatic_;
    std::vector<std::pair<InputValue, InputValue>> aliases_;
    DefaultExpression normalizer_;
    DefaultExpression length_;
    bool has_shape_ = false;
    bool repeat_single_ = false;
    InputValue partial_;
    InputValue pending_;
    std::vector<std::pair<DefaultExpression, std::string>> constraints_;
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
InputValues resolve_input_defaults(const std::vector<DefaultNode>& nodes,
                                   const InputValues& supplied,
                                   const DefaultContext& context,
                                   DefaultStage through);
} // namespace ModuleIO

#endif // MODULE_IO_INPUT_DEFAULT_H
