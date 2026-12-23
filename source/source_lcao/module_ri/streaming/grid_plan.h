#pragma once
#include <cstdio>
#include <cstdlib>
#include <stdexcept>

namespace rirs {
struct GridPlan
{
    int nr=256,na=3470,map=0;
    double cut=0.;
    bool profile=false;
    GridPlan()
    {
        if(const char* spec=std::getenv("RIRS_QUAD"))
            if(std::sscanf(spec,"%dx%d:%d:%lf",&nr,&na,&map,&cut)<2 || nr<1 || na<1 || cut<0)
                throw std::invalid_argument("expected radial x angular [:mapping:cut]");
        profile=std::getenv("RIRS_PROFILE")!=nullptr;
    }
};
struct GridTimes
{
    double becke=0,ao=0,y=0,gram=0,fit=0,reverse=0,back=0;
    long long points=0;
    double stamp() const
    {
        if(cudaDeviceSynchronize()!=cudaSuccess) throw std::runtime_error("grid device synchronization");
        return MPI_Wtime();
    }
};
inline GridPlan& grid_plan() { static GridPlan config; return config; }
inline GridTimes& grid_times() { static GridTimes times; return times; }
}
