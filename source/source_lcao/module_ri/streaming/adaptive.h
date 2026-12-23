#pragma once
#include "benchmark.h"
#ifdef __CUBLASMP
#include "distributed_fit.h"
#endif
namespace rirs {
// Return F=tr(Z^T G Z V^-1) and half its derivative before spin and sign.
struct IonicBars
{
    Row x,v,xd;
    Buffer metric;
};
#ifdef __CUBLASMP
inline double adaptive_blocks(Kernel& k, GPU& gpu, const Row& d, Row* gradient, IonicBars* bars)
{
    int rank;
    int size;
    BlacsConnector::pinfo(rank, size);
    const int local = k.rows.size();
    const int m = k.ao.back();
    const int n = k.points.size();
    const int p = k.metric_width;
    GridTimes& timing = grid_times();
    const double start = MPI_Wtime();
    Row xd = gpu.multiply(local, m, m, k.x, d);
    gpu.clear();
    timing.gram = MPI_Wtime() - start;
    Row y(size_t(local) * p);
    k.integrate(xd, y, false, nullptr);
    Row u;
    double energy;
    {
        distributed::Grid grid(rank, size);
        Row* output = gradient || bars ? &u : nullptr;
        Buffer* dv = bars ? &bars->metric : nullptr;
        energy = distributed::fit(grid, n, m, p, k.kernel, k.x, xd, y, output, dv);
    }
    if (!gradient && !bars) return energy;
    Row back(k.x.size());
    k.integrate(xd, back, true, nullptr);
    const double reverse = MPI_Wtime();
    if (bars)
    {
        Row copy;
        if (gradient) copy = u;
        Row& dx = gradient ? copy : u;
        for (size_t i = 0; i < dx.size(); ++i) dx[i] = 4 * (dx[i] + back[i]);
        if (!gradient) Row().swap(back);
        bars->x = gpu.multiply(local, m, m, dx, d);
        bars->xd = std::move(xd);
    }
    if (gradient)
    {
        for (size_t i = 0; i < u.size(); ++i) u[i] += 2 * back[i];
        *gradient = gpu.multiply(m, m, local, k.x, u, false, true);
        Parallel_Reduce::reduce_all(gradient->data(), m * m);
    }
    timing.back += MPI_Wtime() - reverse;
    std::printf("BLOCK_FIT,%d,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g\n",
                rank, timing.gram, timing.fit, timing.back, timing.becke, timing.ao, timing.y, timing.reverse);
    return energy;
}
#endif
inline double adaptive(Kernel& k,GPU& gpu,const Row& d,Row* gradient,IonicBars* bars=nullptr)
{
    int rank;
    MPI_Comm_rank(k.comm,&rank);
    auto& timing=grid_times();
    timing=GridTimes{};
#ifdef __CUBLASMP
    if (!k.rows.empty()) return adaptive_blocks(k, gpu, d, gradient, bars);
#endif
    double start=MPI_Wtime();
    const int m=k.ao.back(),n=k.x.size()/m,p=k.metric_width;
    const bool owner=!k.shared_fit || !rank;
    auto xd=gpu.multiply(n,m,m,k.x,d);
    Row a;
    if(owner) a=gpu.multiply(n,n,m,xd,k.x,true);
    if(k.shared_fit) gpu.clear();
    timing.gram=MPI_Wtime()-start;
    Row rhs(size_t(n)*p);
    k.integrate(xd,rhs,false,nullptr);
    if(k.shared_fit)
        MPI_Reduce(rank?rhs.data():MPI_IN_PLACE,rhs.data(),rhs.size(),MPI_DOUBLE,MPI_SUM,0,k.comm);
    else MPI_Allreduce(MPI_IN_PLACE,rhs.data(),rhs.size(),MPI_DOUBLE,MPI_SUM,k.comm);
    Row u;
    double energy=0;
    if(owner)
    {
    double begin_fit=MPI_Wtime();
    constexpr double lambda=1e-8;
    SphereFit solve;
    auto projected=gpu.multiply(n,p,p,rhs,k.kernel);
    Row().swap(rhs);
    auto z=solve.solve_full(a,std::move(projected),n,p,lambda);
    auto w=gpu.multiply(n,n,p,z,z,true);
    long double value=0;
    for(size_t i=0;i<w.size();++i) value+=w[i]*a[i]*a[i];
    energy=value;
    if(gradient)
    {
    timing.fit=MPI_Wtime()-begin_fit;
    double begin_back=MPI_Wtime();
    Row squared=a;
    for(double& t:squared) t*=t;
    auto b=solve.solve_full(a,gpu.multiply(n,p,n,squared,z),n,p,lambda);
    if(bars)
    {
        auto zv=gpu.multiply(n,p,p,z,k.kernel,true);
        auto tmp=gpu.multiply(n,p,n,squared,zv);
        bars->v=gpu.multiply(p,p,n,zv,tmp,false,true);
        for(auto& t:bars->v) t=-t;
    }
    Row().swap(squared);
    auto bz=gpu.multiply(n,n,p,b,z,true);
    for(int j=0;j<n;++j) for(int i=0;i<n;++i)
    {
        int l=i+j*n;
        w[l]=a[l]*(w[l]-(bz[l]+bz[j+i*n])*(i==j?1+lambda:1));
    }
    Row().swap(bz);
    Row().swap(z);
    Row().swap(a);
    b=gpu.multiply(n,p,p,b,k.kernel,true);
    xd.insert(xd.end(),b.begin(),b.end());
    u=gpu.multiply(n,m,n,w,k.x);
    timing.back=MPI_Wtime()-begin_back;
    }
    }
    else Row().swap(rhs);
    if(k.shared_fit)
    {
        gpu.clear();
        MPI_Bcast(&energy,1,MPI_DOUBLE,0,k.comm);
        if(gradient)
        {
            xd.resize(size_t(n)*(m+p));
            MPI_Bcast(xd.data()+size_t(n)*m,size_t(n)*p,MPI_DOUBLE,0,k.comm);
            u.resize(size_t(n)*m);
            MPI_Bcast(u.data(),u.size(),MPI_DOUBLE,0,k.comm);
        }
    }
    if(!gradient) return energy;
    Row back(size_t(n)*m);
    k.integrate(xd,back,true,nullptr);
    MPI_Allreduce(MPI_IN_PLACE,back.data(),back.size(),MPI_DOUBLE,MPI_SUM,k.comm);
    double begin_back=MPI_Wtime();
    if(bars)
    {
        auto dx=u;
        for(size_t i=0;i<u.size();++i) dx[i]=4*(u[i]+back[i]);
        bars->x=gpu.multiply(n,m,m,dx,d);
        bars->xd=std::move(xd);
    }
    for(size_t i=0;i<u.size();++i) u[i]+=2*back[i];
    Row xt(size_t(m)*n);
    for(int j=0;j<m;++j) for(int i=0;i<n;++i) xt[j+m*i]=k.x[i+n*j];
    *gradient=gpu.multiply(m,m,n,xt,u);
    timing.back+=MPI_Wtime()-begin_back;
    return energy;
}

inline void grid_scan(Kernel& k,GPU& gpu,const Row& d)
{
    int rank;
    MPI_Comm_rank(k.comm,&rank);
    auto& plan=grid_plan();
    auto& t=grid_times();
    Row h;
    for(auto grid:std::vector<std::pair<int,int>>{{256,3470},{40,302},{60,302},{60,434},{80,590},{100,770}})
    for(int option=0;option<(grid.first==256?1:3);++option)
    {
        plan.nr=grid.first; plan.na=grid.second;
        plan.map=option==1;
        plan.cut=option==2?1e-12:0.;
        for(int step=0;step<2;++step)
        {
            double tic=barrier(k.comm);
            double value=adaptive(k,gpu,d,&h);
            double elapsed=barrier(k.comm)-tic;
            double other=elapsed-t.becke-t.ao-t.y-t.gram-t.fit-t.reverse-t.back;
            std::printf("GRID,%d,%d,%d,%d,%.2g,%d,%lld,%.15g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g\n",
                       rank,plan.nr,plan.na,plan.map,plan.cut,step,t.points,-2*value,elapsed,t.becke,t.ao,
                       t.y,t.gram,t.fit,t.reverse,t.back,other);
            std::fflush(stdout);
        }
    }
}
}
