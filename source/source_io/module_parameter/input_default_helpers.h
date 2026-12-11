#ifndef MODULE_IO_INPUT_DEFAULT_HELPERS_H
#define MODULE_IO_INPUT_DEFAULT_HELPERS_H

#include "input_domain.h"

#include <cstddef>
#include <string>
#include <vector>

namespace ModuleIO
{
/// Internal value operations shared by the pure evaluator and schema checker.
namespace DefaultDetail
{
std::size_t value_size(const InputValue& value);
double scalar_number(const InputValue& value);
bool scalar_boolean(const InputValue& value);
InputValue repeat_value(const InputValue& value, double count);
InputValue formula_operation(const std::string& operation, const std::vector<InputValue>& arguments);
void check_value(const InputValue& value, AvailabilityValueKind kind);
} // namespace DefaultDetail
} // namespace ModuleIO

#endif // MODULE_IO_INPUT_DEFAULT_HELPERS_H
