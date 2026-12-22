#include "sphere_fit.h"
#include <cassert>
int main()
{
    rirs::GPU gpu;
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
