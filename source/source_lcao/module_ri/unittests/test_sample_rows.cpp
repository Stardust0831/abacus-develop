#include "source_lcao/module_ri/streaming/sample_rows.h"
#include <cassert>

int main()
{
    using namespace rirs;
    const size_t gib = size_t(1) << 30;
    assert(sample_row_capacity(5952, 36032, 12 * gib) >= 4480);
    assert(sample_row_capacity(9300, 56300, 12 * gib) >= 7040);
    const size_t small = sample_row_capacity(9300, 56300, 6 * gib);
    assert(small >= 3520 && small < 7040);
    assert(sample_row_capacity(9300, 56300, gib) == 0);
}
