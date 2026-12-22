#pragma once
#include "derivative.h"
#include "source_base/module_external/lapack_connector.h"

namespace rirs
{
template<class Ex,class Ds>
void replay(Ex& ex,const Ds& ds,Kernel& k)
{
    auto old=std::move(ex.Hexxs);
    const double native=ex.Eexx;
    update(k,ds,ex);
    int rank;
    MPI_Comm_rank(k.comm,&rank);
    const int m=k.ao.back(),n=k.x.size()/m,w=k.local.size()/m;
    Row d=k.densities[0],h(m*m),v(m*m);
    for(const auto& left:ex.Hexxs[0])
        for(const auto& right:left.second)
        {
            int a=left.first,b=right.first.first;
            for(int i=0;i<k.ao[a+1]-k.ao[a];++i)
                for(int j=0;j<k.ao[b+1]-k.ao[b];++j)
                    h[k.ao[a]+i+m*(k.ao[b]+j)]=right.second(i,j);
        }
    double asym=0;
    for(int i=0;i<m;++i)
        for(int j=0;j<m;++j)
        {
            v[i+j*m]=std::sin((i+1.)*(j+1.))/m;
            asym=std::max(asym,std::abs(h[i+m*j]-h[j+m*i]));
        }
    GPU gpu;
    auto energy=[&](double step)
    {
        Row trial=d;
        for(size_t i=0;i<trial.size();++i) trial[i]+=step*v[i];
        auto y=gpu.multiply(n,m,m,k.x,trial);
        auto rho=gpu.multiply(n,w,m,y,k.local);
        double e[2]={};
        for(size_t i=0;i<rho.size();++i) e[0]-=2*k.kernel[i]*rho[i]*rho[i];
        for(size_t a=0;a<k.tiles.size();++a)
        {
            auto& t=k.tiles[a];
            if(t.folded.empty()) continue;
            const int p=t.vz.size()/n;
            auto c=project(gpu,y,t.folded,n,m,k.ao[a],k.ao[a+1]-k.ao[a],p);
            for(int q=0;q<p;++q)
                for(int l=0;l<n;++l) e[1]-=2*c[l+n*q]*t.vz[q+p*l];
        }
        MPI_Allreduce(MPI_IN_PLACE,e,2,MPI_DOUBLE,MPI_SUM,k.comm);
        if(!rank && step==0)
            std::printf("REPLAY native=%.15g both=%.15g cross=%.15g dunlap=%.15g trace=%.15g\n",
                        native,e[0],e[1],2*e[1]-e[0],ex.Eexx);
        return 2*e[1]-e[0];
    };
    energy(0);
    const double plus=energy(.001),minus=energy(-.001);
    if(!rank)
    {
        const double analytic=2*std::inner_product(h.begin(),h.end(),v.begin(),0.);
        std::printf("DIRECTION fd=%.15g analytic=%.15g asym=%.15g\n",(plus-minus)/.002,analytic,asym);
        for(auto& x:h) x=-x;
        Row eig(m),work(8*m);
        int info=0;
        int len=8*m;
        dsyev_("N","U",&m,h.data(),&m,eig.data(),work.data(),&len,&info);
        std::printf("SPECTRUM info=%d min=%.12g max=%.12g negative=%ld\n",info,eig.front(),eig.back(),
                    long(std::count_if(eig.begin(),eig.end(),[](double x){return x<-1e-8;})));
    }
    ex.Hexxs=std::move(old);
    ex.Eexx=native;
}
}
