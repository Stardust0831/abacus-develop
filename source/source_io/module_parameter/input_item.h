#ifndef INPUT_ITEM_H
#define INPUT_ITEM_H
#include <functional>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include "source_io/module_parameter/parameter.h"
#include "source_io/module_parameter/availability.h"
#include "source_io/module_parameter/input_domain.h"
namespace ModuleIO
{
class Input_Item
{
  public:
    Input_Item(){};

    Input_Item(const std::string& label_in)
    {
        label = label_in;
    }

    Input_Item(const Input_Item& item)
    {
        label = item.label;
        str_values = item.str_values;
        explicit_in_input_ = item.explicit_in_input_;
        final_value.str(item.final_value.str());
        // Documentation fields
        category = item.category;
        type = item.type;
        description = item.description;
        default_value = item.default_value;
        unit = item.unit;
        domain = item.domain;
        availability_expr_ = item.availability_expr_;
        annotation = item.annotation;
        read_value = item.read_value;
        check_value = item.check_value;
        reset_value = item.reset_value;
        get_final_value = item.get_final_value;
    }

    std::string label;                   ///< label of the input item
    std::vector<std::string> str_values; ///< string values of the input item
    std::stringstream final_value;       ///< final value for writing to output INPUT file

    // Documentation fields for built-in help system
    std::string category;      ///< category for grouping (e.g., "System variables")
    std::string type;          ///< data type ("Integer", "Real", "String", "Boolean")
    std::string description;   ///< full description (supports multi-line, lists, notes)
    std::string default_value; ///< default value as string
    std::string unit;          ///< unit of measurement (empty if none)
    InputDomain domain;       ///< shared runtime validation and legal-value metadata

    /// Attach a prerequisite to one option of this parameter.
    void add_choice_requirement(const std::string& choice, const std::string& require)
    {
        domain.add_choice_requirement(label, choice, "", require);
    }

    /// An option may impose an additional prerequisite only in a given context.
    void add_choice_requirement(const std::string& choice, const std::string& when,
                                const std::string& require)
    {
        domain.add_choice_requirement(label, choice, when, require);
    }

    void require_element(const std::string& when, int index, int value)
    {
        domain.require_element(when, label, index, {value}, value);
    }

    void require_element(const std::string& when, int index, const std::vector<int>& choices, int fallback)
    {
        domain.require_element(when, label, index, choices, fallback);
    }

    template <typename T>
    void default_when(const std::string& when, const T& value)
    {
        const InputValue resolved(value);
        domain.default_when(when, resolved);
    }

    /// Set and validate the canonical availability expression. An empty value
    /// means that the item is always available.
    void set_availability(const std::string& value)
    {
        availability_expr_ = parse_availability(value);
    }

    std::string get_availability() const
    {
        return availability_expr_.to_string();
    }

    const AvailabilityExpr& get_availability_expr() const
    {
        return availability_expr_;
    }

    bool is_read() const ///< check if the input item is read
    {
        return !str_values.empty();
    }

    /// Whether the keyword occurred in INPUT, including an explicitly empty value.
    /// Defaults and normalization never change the origin of a request.
    bool is_explicit() const
    {
        return explicit_in_input_;
    }

    size_t get_size() const ///< get size of the input item
    {
        return str_values.size();
    }

    std::string annotation; ///< brief annotation (kept for backward compatibility)

    // ====== !!! These functions are complete.        ======
    // ====== !!! Do not add any more functions here.  ======
    /// read value function
    std::function<void(const Input_Item&, Parameter&)> read_value = [](const Input_Item& item, Parameter& param) {};
    /// check value function
    std::function<void(const Input_Item&, const Parameter&)> check_value = nullptr;
    /// Resolve contextual defaults. Check is_explicit() for every affected
    /// keyword: preserve valid requests and reject conflicts. Public auto/default
    /// choices and equivalent representations may still be resolved.
    std::function<void(const Input_Item&, Parameter&)> reset_value = nullptr;
    /// get final_value function for output INPUT file
    std::function<void(Input_Item&, const Parameter&)> get_final_value = nullptr;
    // ====== !!! Do not add any more functions here.  ======

  private:
    friend class ReadInput;
    bool explicit_in_input_ = false;
    AvailabilityExpr availability_expr_;   ///< parsed condition tree
};

} // namespace ModuleIO
#endif // INPUT_ITEM_H
