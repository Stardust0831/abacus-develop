#ifndef ABACUS_RIRS_SAMPLING_H
#define ABACUS_RIRS_SAMPLING_H

#include "rirs_fitting.h"
#include "source_basis/module_ao/orb_atomic_lm.h"
#include "source_cell/unitcell.h"

#include <vector>

namespace RI_RS
{
ProductGrid sample_periodic_orbitals(
    const UnitCell &cell, const std::vector<std::vector<std::vector<Numerical_Orbital_Lm>>> &orbitals,
    int points_per_orbital);
}
#endif
