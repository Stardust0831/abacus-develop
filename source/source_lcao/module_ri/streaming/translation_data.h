#ifndef RIRS_TRANSLATION_DATA_H
#define RIRS_TRANSLATION_DATA_H

#include <vector>

namespace rirs
{
struct SiteSamples
{
    std::vector<double> center;
    std::vector<double> images;
    std::vector<double> lower;
    std::vector<double> weights;
};

struct Sublattice
{
    std::vector<double> origin;
    std::vector<double> images;
    std::vector<SiteSamples> sites;
    std::vector<int> kept;
};

struct TranslationGrid
{
    int cells=0;
    int self_conjugate=0;
    int channels=0;
    std::vector<double> transform;
    std::vector<double> inverse;
    std::vector<double> index;
    std::vector<double> defects;
    std::vector<double> defect_images;
    std::vector<double> offsets;
    std::vector<Sublattice> sublattices;
    std::vector<int> family;
    std::vector<int> cell;
};
}
#endif
