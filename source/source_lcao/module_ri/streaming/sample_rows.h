#ifndef RIRS_SAMPLE_ROWS_H
#define RIRS_SAMPLE_ROWS_H

#include <cstddef>

namespace rirs
{
constexpr size_t direct_points = 4096;
inline size_t sample_row_capacity(int m, int p, size_t available)
{
    // Allow for both directions and a packed copy of all AO columns.
    const size_t fixed = direct_points * (size_t(m) + p);
    const size_t per_row = size_t(3) * m + p + 2 * direct_points;
    const size_t margin = size_t(1) << 30;
    const size_t budget = available > margin ? (available - margin) / sizeof(double) : 0;
    return budget > fixed ? (budget - fixed) / per_row : 0;
}

}
#endif
