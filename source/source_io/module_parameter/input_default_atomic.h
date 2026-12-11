#ifndef MODULE_IO_INPUT_DEFAULT_ATOMIC_H
#define MODULE_IO_INPUT_DEFAULT_ATOMIC_H

#include "input_default.h"

namespace ModuleIO
{
// The same scientific declarations serve the INPUT registry, help/manual, and
// pseudopotential boundary. These return data, never callbacks that mutate INPUT.
InputDefault electron_count_default();
InputDefault band_count_default();
InputDefault spin_imbalance_default();

double resolve_electron_count(double requested, double delta, double valence);
double resolve_spin_imbalance(double requested, int nspin, double magnetization);
int resolve_band_count(int requested, double electrons, double spin_imbalance,
                       const std::string& solver, bool spin_orbit, int nspin,
                       const std::string& basis, int local_orbitals);
}

#endif // MODULE_IO_INPUT_DEFAULT_ATOMIC_H
