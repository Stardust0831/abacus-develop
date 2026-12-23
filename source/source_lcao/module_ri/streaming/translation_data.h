#ifndef RIRS_TRANSLATION_DATA_H
#define RIRS_TRANSLATION_DATA_H

#include <vector>

namespace rirs
{
struct SiteSamples
{
    int atom=-1;
    std::vector<double> center;
    std::vector<double> weights;
};

struct Sublattice
{
    std::vector<double> origin;
    std::vector<SiteSamples> sites;
    std::vector<int> kept;
};

struct TranslationBasis
{
    int channels=0;
    std::vector<int> first;
    std::vector<int> image_atoms;
    std::vector<double> index;
    std::vector<double> defects;
    std::vector<double> defect_images;
    std::vector<std::vector<double>> images;
};

struct TranslationGrid
{
    int cells=0;
    int self_conjugate=0;
    int nx=0;
    int ny=0;
    int nz=0;
    double lx=0;
    double ly=0;
    double lz=0;
    std::vector<double> transform;
    std::vector<double> inverse;
    TranslationBasis ao;
    TranslationBasis aux;
    std::vector<double> offsets;
    std::vector<Sublattice> sublattices;
    std::vector<int> family;
    std::vector<int> cell;
};
}
#endif
