#pragma once
#include "benchmark.h"
namespace rirs {
// Return F=tr(Z^T G Z V^-1) and half its derivative before spin and sign.
inline double adaptive(Kernel& k,GPU& gpu,const Row& d,Row* gradient)
{
    int rank;
    MPI_Comm_rank(k.comm,&rank);
    const int m=k.ao.back(),n=k.x.size()/m,p=std::sqrt(k.kernel.size());
    auto xd=gpu.multiply(n,m,m,k.x,d);
    auto a=gpu.multiply(n,n,m,xd,k.x,true);
    Row rhs(n*p);
    k.integrate(xd,rhs,false);
    MPI_Allreduce(MPI_IN_PLACE,rhs.data(),rhs.size(),MPI_DOUBLE,MPI_SUM,k.comm);
    std::vector<int> idx(n);
    std::iota(idx.begin(),idx.end(),0);
    constexpr double lambda=1e-8;
    SphereFit solve;
    auto z=solve.solve(a,gpu.multiply(n,p,p,rhs,k.kernel),idx,n,p,lambda);
    Row().swap(rhs);
    auto w=gpu.multiply(n,n,p,z,z,true);
    long double value=0;
    for(size_t i=0;i<w.size();++i) value+=w[i]*a[i]*a[i];
    if(!gradient) return value;
    Row squared=a;
    for(double& t:squared) t*=t;
    auto b=solve.solve(a,gpu.multiply(n,p,n,squared,z),idx,n,p,lambda);
    Row().swap(squared);
    auto bz=gpu.multiply(n,n,p,b,z,true);
    for(int j=0;j<n;++j) for(int i=0;i<n;++i)
    {
        int l=i+j*n;
        w[l]=a[l]*(w[l]-(bz[l]+bz[j+i*n])*(i==j?1+lambda:1));
    }
    Row().swap(bz);
    b=gpu.multiply(n,p,p,b,k.kernel,true);
    xd.insert(xd.end(),b.begin(),b.end());
    Row back(n*m);
    k.integrate(xd,back,true);
    MPI_Allreduce(MPI_IN_PLACE,back.data(),back.size(),MPI_DOUBLE,MPI_SUM,k.comm);
    auto u=gpu.multiply(n,m,n,w,k.x);
    for(size_t i=0;i<u.size();++i) u[i]+=2*back[i];
    Row xt(m*n);
    for(int j=0;j<m;++j) for(int i=0;i<n;++i) xt[j+m*i]=k.x[i+n*j];
    *gradient=gpu.multiply(m,m,n,xt,u);
    return value;
}
}
