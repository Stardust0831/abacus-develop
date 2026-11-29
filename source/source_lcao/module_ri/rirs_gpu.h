#ifndef ABACUS_RIRS_GPU_H
#define ABACUS_RIRS_GPU_H

#include <vector>

namespace RI_RS
{
// Return this rank's contribution X_local [W_local .* (X_local^T D X)] X^T.
// The input density includes the existing ABACUS spin-occupation convention.
std::vector<double> exchange_gpu(
    int nao,
    int ngrid,
    int first,
    int count,
    const std::vector<double> &orbitals,
    const std::vector<double> &interaction,
    const std::vector<double> &density);
} // namespace RI_RS
#endif
