#ifndef EXX_TENSOR_HANDOFF_H
#define EXX_TENSOR_HANDOFF_H

#include <RI/global/Tensor.h>
#include <RI/physics/Exx.h>
#include <RI/ri/Label.h>

#include <array>
#include <cstddef>
#include <map>
#include <string>
#include <utility>

// Like LibRI's set_dCs with the default save suffix, but consume each source
// component as soon as its distributed pack is installed. The caller must have
// finished using the derivatives (in particular, for stress-weighted tensors).
template<typename Tdata>
void set_exx_dCs_and_release(
    RI::Exx<int, int, 3, Tdata>& engine,
    std::array<std::map<int, std::map<std::pair<int, std::array<int, 3>>, RI::Tensor<Tdata>>>, 3>& dCs,
    const double threshold)
{
    // LibRI's const-input setter retains all three source maps throughout the
    // handoff. Use its public pack interface with the same names and filters.
    for (std::size_t axis = 0; axis < dCs.size(); ++axis)
    {
        const std::string name = "dCs_" + std::to_string(axis) + "_";
        engine.lri.set_tensors_map2(dCs[axis],
                                   {RI::Label::ab::a, RI::Label::ab::b},
                                   {{"threshold_filter", threshold}},
                                   name);
        dCs[axis].clear();
    }
    engine.flag_finish.dCs = true;
}

#endif
