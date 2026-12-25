#ifndef ABACUS_RIRS_LINEAR_MIXING_H
#define ABACUS_RIRS_LINEAR_MIXING_H

#include "linear_fock.h"
#include <numeric>

namespace rirs
{
namespace linear
{
// Every rank sees the same reduced Fock panels. Stripe the upper triangle
// over ranks before storing history, independently of the BLACS distribution.
struct OperatorSlice
{
    std::vector<double> values;
    std::vector<size_t> diagonal;
    std::vector<BlockOffsets> spins;
    std::vector<int> ao;
    size_t rank;
    size_t ranks;

    OperatorSlice(const std::vector<int> &orbitals, int id, int count) : ao(orbitals), rank(id), ranks(count)
    {
        // Keep ranks with no assigned elements in the mixing collectives.
        values.push_back(0.);
    }

    void record(const AtomBlock &ab, size_t k, const double *panel)
    {
        if (k % ranks != rank)
        {
            return;
        }
        const int na = ao[ab.a + 1] - ao[ab.a];
        const int nb = ao[ab.b + 1] - ao[ab.b];
        for (int j = 0; j < nb; ++j)
        {
            const int stop = ab.a == ab.b ? j + 1 : na;
            for (int i = 0; i < stop; ++i)
            {
                if (ab.a == ab.b && i == j)
                {
                    diagonal.push_back(values.size());
                }
                values.push_back(panel[i + size_t(na) * j]);
            }
        }
    }

    double inner_product(const double *a, const double *b, MPI_Comm comm) const
    {
        double dot = 2. * std::inner_product(a, a + values.size(), b, 0.);
        for (size_t i : diagonal)
        {
            dot -= a[i] * b[i];
        }
        Parallel_Common::reduce_data(&dot, 1, comm);
        return dot;
    }

    void distribute(std::vector<SpinBlocks> &out, MPI_Comm comm) const
    {
        size_t pos = 1;
        std::vector<double> panel;
        for (size_t s = 0; s < spins.size(); ++s)
        {
            const BlockOffsets &spin = spins[s];
            spin.panels(
                [&](size_t begin, size_t end, size_t start, size_t length)
                {
                    panel.assign(length, 0.);
                    for (size_t k = begin; k < end; ++k)
                    {
                        if (k % ranks != rank)
                        {
                            continue;
                        }
                        const AtomBlock &ab = spin.blocks[k];
                        const int na = ao[ab.a + 1] - ao[ab.a];
                        const int nb = ao[ab.b + 1] - ao[ab.b];
                        double *dst = panel.data() + (ab.offset - start);
                        for (int j = 0; j < nb; ++j)
                        {
                            const int stop = ab.a == ab.b ? j + 1 : na;
                            for (int i = 0; i < stop; ++i)
                            {
                                dst[i + size_t(na) * j] = values[pos++];
                                if (ab.a == ab.b)
                                {
                                    dst[j + size_t(na) * i] = dst[i + size_t(na) * j];
                                }
                            }
                        }
                    }
                    sum_matrix(panel.data(), length, comm);
                    for (size_t k = begin; k < end; ++k)
                    {
                        const AtomBlock &ab = spin.blocks[k];
                        const int na = ao[ab.a + 1] - ao[ab.a];
                        const int nb = ao[ab.b + 1] - ao[ab.b];
                        const double *src = panel.data() + (ab.offset - start);
                        FockBlocks::assign(ab, src, na, nb, false, out[s]);
                        if (ab.a != ab.b)
                        {
                            FockBlocks::assign(ab, src, na, nb, true, out[s]);
                        }
                    }
                });
        }
    }
};
} // namespace linear
} // namespace rirs
#endif
