#ifndef RIRS_SAMPLING_MEMORY_H
#define RIRS_SAMPLING_MEMORY_H

#include <cstdio>
#include <algorithm>
#include <initializer_list>
#include <limits>
#include <stdexcept>
#include <cuda_runtime.h>

namespace rirs
{
inline size_t sampling_sum(std::initializer_list<size_t> counts)
{
    size_t total=0;
    for (size_t count:counts)
    {
        if (count>std::numeric_limits<size_t>::max()-total)
            throw std::overflow_error("RI-RS sampling workspace overflow");
        total+=count;
    }
    return total;
}

inline int sampling_capacity(size_t budget,size_t fixed,size_t per_point,int maximum)
{
    if (maximum<=0 || !per_point) throw std::invalid_argument("RI-RS invalid tile extent");
    if (budget<fixed || budget-fixed<per_point) throw std::bad_alloc();
    const int points=std::min<size_t>(maximum,(budget-fixed)/per_point);
    return points>=64 ? (points/64)*64 : points;
}

// Query after the caller's matrices and this pass's inputs are resident.
// A retained reciprocal adjoint is already absent from the free count.
inline int sampling_tile_points(size_t fixed,size_t per_point,int maximum)
{
    size_t free_bytes=0;
    size_t total_bytes=0;
    if(cudaMemGetInfo(&free_bytes,&total_bytes)!=cudaSuccess)
        throw std::runtime_error("sampling memory query");
    const size_t margin=std::min(total_bytes/16,size_t(512)<<20);
    const size_t budget=free_bytes>margin ? (free_bytes-margin)/sizeof(double) : 0;
    const int tile=sampling_capacity(budget,fixed,per_point,maximum);
    std::printf("POINT_MEMORY,%d,%zu,%zu,%zu,%zu,%d\n", maximum, free_bytes, fixed, per_point, margin, tile);
    return tile;
}

}
#endif
