#ifndef ABACUS_RIRS_FITTING_H
#define ABACUS_RIRS_FITTING_H

#include <vector>

namespace RI_RS
{
// All matrices use column-major storage. Columns contain sampled AO values.
struct ProductGrid
{
    int nao = 0;
    std::vector<int> selected;
    std::vector<double> orbitals;
};

ProductGrid select_product_grid(
    int nao,
    const std::vector<double> &candidates,
    int max_points,
    double tolerance);

// Solve Z (B^T B) = C B, where B_(mu,nu),l = X_mu,l X_nu,l.
// projection is C B, stored as naux by ngrid; no global C is required.
std::vector<double> fit_coefficients(
    const ProductGrid &grid,
    int naux,
    const std::vector<double> &projection,
    double relative_cutoff,
    int &retained_rank);

std::vector<double> product_gram(const ProductGrid &grid);

// Local rows of Z^T V Z, used by one rank's exchange contraction.
std::vector<double> interaction_rows(
    int naux,
    int ngrid,
    int first,
    int count,
    const std::vector<double> &coefficients,
    const std::vector<double> &metric);
} // namespace RI_RS
#endif
