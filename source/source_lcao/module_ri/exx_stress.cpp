#include "exx_stress.h"

#include <RI/physics/Exx.h>

#include <complex>
#include <string>
#include <vector>

namespace
{
template <typename T>
Exx_Stress::TensorMap<T> make_component(
    const Exx_Stress::TensorMap<T> &derivative,
    const Exx_Stress::AtomPositions &positions,
    const Exx_Stress::Lattice &lattice,
    const int axis)
{
    Exx_Stress::TensorMap<T> component;
    for (const typename Exx_Stress::TensorMap<T>::value_type &atom : derivative)
    {
        const std::array<double, 3> &left = positions.at(atom.first);
        for (const typename std::map<Exx_Stress::AtomCell, RI::Tensor<T>>::value_type &entry : atom.second)
        {
            const std::array<double, 3> &right = positions.at(entry.first.first);
            const Exx_Stress::Cell &image = entry.first.second;
            const double translation =
                image[0] * lattice[0][axis] + image[1] * lattice[1][axis] + image[2] * lattice[2][axis];
            const T displacement = -left[axis] + right[axis] + translation;
            component[atom.first][entry.first] = entry.second * displacement;
        }
    }
    return component;
}

template <typename T>
void install_components(
    RI::Exx<int, int, 3, T> &engine,
    const std::array<Exx_Stress::TensorMap<T>, 3> &derivatives,
    const Exx_Stress::AtomPositions &positions,
    const Exx_Stress::Lattice &lattice,
    const double threshold,
    const std::vector<RI::Label::ab> &labels,
    const std::string &prefix)
{
    const std::map<std::string, double> parameters{{"threshold_filter", threshold}};
    for (int first = 0; first < 3; ++first)
    {
        for (int second = 0; second < 3; ++second)
        {
            const std::string name = prefix + std::to_string(first) + "_" + std::to_string(second) + "_";
            const Exx_Stress::TensorMap<T> component = make_component(derivatives[first], positions, lattice, second);
            // Preserve LibRI's period -> communicate -> filter -> index order.
            // Destroy this raw map before building the next component. Retained
            // tensors can still alias its values, so their storage stays alive.
            engine.lri.set_tensors_map2(component, labels, parameters, name);
        }
    }
}
} // namespace

namespace Exx_Stress
{
template <typename T>
void set_dCRs(
    RI::Exx<int, int, 3, T> &engine,
    const std::array<TensorMap<T>, 3> &derivatives,
    const AtomPositions &positions,
    const Lattice &lattice,
    const double threshold)
{
    // A failed replacement must not advertise a complete stress family.
    engine.flag_finish.dCRs = false;
    const std::vector<RI::Label::ab> labels{RI::Label::ab::a, RI::Label::ab::b};
    const std::string prefix = "dCRs_";
    install_components(engine, derivatives, positions, lattice, threshold, labels, prefix);
    engine.flag_finish.dCRs = true;
}

template <typename T>
void set_dVRs(
    RI::Exx<int, int, 3, T> &engine,
    const std::array<TensorMap<T>, 3> &derivatives,
    const AtomPositions &positions,
    const Lattice &lattice,
    const double threshold)
{
    engine.flag_finish.dVRs = false;
    const std::vector<RI::Label::ab> labels{RI::Label::ab::a0b0};
    const std::string prefix = "dVRs_";
    install_components(engine, derivatives, positions, lattice, threshold, labels, prefix);
    engine.flag_finish.dVRs = true;
}

template void set_dCRs(
    RI::Exx<int, int, 3, double> &,
    const std::array<TensorMap<double>, 3> &,
    const AtomPositions &,
    const Lattice &,
    double);
template void set_dVRs(
    RI::Exx<int, int, 3, double> &,
    const std::array<TensorMap<double>, 3> &,
    const AtomPositions &,
    const Lattice &,
    double);
template void set_dCRs(
    RI::Exx<int, int, 3, std::complex<double>> &,
    const std::array<TensorMap<std::complex<double>>, 3> &,
    const AtomPositions &,
    const Lattice &,
    double);
template void set_dVRs(
    RI::Exx<int, int, 3, std::complex<double>> &,
    const std::array<TensorMap<std::complex<double>>, 3> &,
    const AtomPositions &,
    const Lattice &,
    double);
} // namespace Exx_Stress
