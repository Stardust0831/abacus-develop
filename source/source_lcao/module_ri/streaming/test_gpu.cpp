#include "sphere_fit.h"
#include "exchange.h"
#include <cassert>
int main()
{
    rirs::GPU gpu;
    // X = identity. Summing the two slabs gives K elementwise times D.
    rirs::Row x{1,0,0,1}, d{2,3,3,5};
    auto left=rirs::exchange(gpu,x,{1,0},{4,6},d,2,2,1);
    auto right=rirs::exchange(gpu,x,{0,1},{6,8},d,2,2,1);
    assert(left==rirs::Row({8,18,0,0}));
    assert(right==rirs::Row({0,0,18,40}));
    // Two columns of a three-point grid with non-symmetric D * local.
    auto slab=rirs::exchange(gpu,{1,0,1,0,1,1},{1,0,1,1},rirs::Row(6,1),d,2,3,2);
    assert(slab==rirs::Row({25,29,18,21}));
    auto energy=[&](double t) {
        rirs::Row density{2+t,3,3,5};
        auto h=rirs::exchange(gpu,x,x,{4,6,6,8},density,2,2,2);
        return -std::inner_product(h.begin(),h.end(),density.begin(),0.);
    };
    assert(std::abs((energy(1e-4)-energy(-1e-4))/2e-4+16)<1e-7);
    rirs::Point period(15.1,15.1,15.1);
    assert(rirs::in_sphere({-14,15,0},period,1.2));
    assert(!rirs::in_sphere({7.55,7.55,7.55},period,13));
    assert(rirs::in_sphere({7.55,7.55,7.55},period,14));
    rirs::SphereFit fit;
    auto z=fit.solve({4,0,0,0.01},{16,0.1},{1,0},2,1);
    assert(std::abs(z[0]*(1+1e-8)-1)<1e-10);
    assert(std::abs(z[1]*(1+1e-8)-1000)<1e-10);
    rirs::Row a{1,2,3,4,5,6}, b{1,2,3};
    assert(gpu.multiply(2,1,3,a,b)==rirs::Row({22,28}));
    assert(gpu.multiply(2,2,3,a,a,true)==rirs::Row({35,44,44,56}));
}
