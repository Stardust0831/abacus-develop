#include "gpu.h"
#include <cassert>
int main()
{
    rirs::GPU gpu;
    rirs::Row a{1,2,3,4,5,6}, b{1,2,3};
    assert(gpu.multiply(2,1,3,a,b)==rirs::Row({22,28}));
    assert(gpu.multiply(2,2,3,a,a,true)==rirs::Row({35,44,44,56}));
}
