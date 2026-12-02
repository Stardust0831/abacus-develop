#ifndef EXX_STRESS_H
#define EXX_STRESS_H

#include <RI/global/Tensor.h>
#include <array>
#include <cstddef>
#include <map>
#include <utility>

namespace RI
{
template <typename TA, typename Tcell, std::size_t Ndim, typename Tdata>
class Exx;
}

namespace Exx_Stress
{
using Cell = std::array<int, 3>;
using AtomCell = std::pair<int, Cell>;
using AtomPositions = std::map<int, std::array<double, 3>>;
using Lattice = std::array<std::array<double, 3>, 3>;

template <typename T>
using TensorMap = std::map<int, std::map<AtomCell, RI::Tensor<T>>>;

// Pass the same geometry and units used for Exx::set_parallel. Derivatives still
// carry their original image keys: multiplication by R must precede folding.
// All ranks participate, including those with empty local derivative maps.
template <typename T>
void set_dCRs(
    RI::Exx<int, int, 3, T> &engine,
    const std::array<TensorMap<T>, 3> &derivatives,
    const AtomPositions &positions,
    const Lattice &lattice,
    double threshold);

template <typename T>
void set_dVRs(
    RI::Exx<int, int, 3, T> &engine,
    const std::array<TensorMap<T>, 3> &derivatives,
    const AtomPositions &positions,
    const Lattice &lattice,
    double threshold);
} // namespace Exx_Stress

#endif
