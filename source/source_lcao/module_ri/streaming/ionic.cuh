#ifndef ABACUS_RIRS_IONIC_CUH
#define ABACUS_RIRS_IONIC_CUH
#include <cub/block/block_reduce.cuh>
#include "becke_grid.cuh"
#include "orbital_gradient.cuh"

__global__ void ionic_pairs(double* o,double* back,const double* q,int n,double* dw)
{
    int i=blockDim.x*blockIdx.x+threadIdx.x;
    double value=0;
    if(i<n)
    {
        const size_t j=i+size_t(n)*blockIdx.y;
        const double v=o[j];
        const double b=back[j];
        const double w=q[4*blockIdx.y+3];
        value=2*v*v*b;
        o[j]=4*v*b*w;
        back[j]=2*v*v*w;
    }
    using Reduction=cub::BlockReduce<double,256>;
    __shared__ Reduction::TempStorage scratch;
    const double sum=Reduction(scratch).Sum(value);
    if(threadIdx.x==0) atomicAdd(dw+blockIdx.y,sum);
}
#endif
