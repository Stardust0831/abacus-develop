#ifndef RIRS_SAMPLE_ROWS_H
#define RIRS_SAMPLE_ROWS_H

#include "grid.h"
#include <algorithm>
#include <cstddef>
#include <stdexcept>
#include <vector>

namespace rirs
{
// One capacity bound for both the caller and the periodic kernel dispatch.
constexpr size_t translation_capacity = 120000000;

inline int sample_batch_count(size_t rows, int p)
{
    if (p <= 0 || size_t(p) > translation_capacity)
        throw std::invalid_argument("invalid auxiliary width");
    const size_t limit = translation_capacity / p;
    return int((rows + limit - 1) / limit);
}

// Column-major XD has m columns on entry to the forward integral, and
// m+p columns on return to the quadrature. Each slice keeps its row IDs.
template<class Integrate>
void sample_in_batches(const Row& xd, const std::vector<int>& rows, Row& result,
                       int batches, Integrate integrate)
{
    const size_t local = rows.size();
    if (!local) return;
    if (batches < 1 || size_t(batches) > local || xd.size() % local || result.size() % local)
        throw std::invalid_argument("invalid sample row slices");
    if (batches == 1)
    {
        integrate(xd, rows, result);
        return;
    }
    const size_t inputs = xd.size() / local;
    const size_t outputs = result.size() / local;
    Row sample;
    Row integral;
    for (int batch = 0; batch < batches; ++batch)
    {
        const size_t start = local * batch / batches;
        const size_t end = local * (batch + 1) / batches;
        const size_t length = end - start;
        std::vector<int> ids(rows.begin() + start, rows.begin() + end);
        sample.resize(length * inputs);
        integral.assign(length * outputs, 0.);
        #pragma omp parallel for
        for (size_t j = 0; j < inputs; ++j)
        {
            std::copy_n(xd.data() + local * j + start, length, sample.data() + length * j);
        }
        integrate(sample, ids, integral);
        #pragma omp parallel for
        for (size_t j = 0; j < outputs; ++j)
        {
            std::copy_n(integral.data() + length * j, length, result.data() + local * j + start);
        }
    }
}
}
#endif
