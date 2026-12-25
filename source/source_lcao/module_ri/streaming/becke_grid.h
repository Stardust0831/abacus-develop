#ifndef ABACUS_RIRS_BECKE_GRID_H
#define ABACUS_RIRS_BECKE_GRID_H

namespace rirs
{
// Each site has one (offset,count) descriptor followed, after the descriptor
// table, by its ordered (x,y,z,atom) images. Image zero carries the point.
constexpr int becke_image_limit = 512;

using BeckeBatch = void (*)(double, int, int, const double*, const double*, const double*, double*);
}
#endif
