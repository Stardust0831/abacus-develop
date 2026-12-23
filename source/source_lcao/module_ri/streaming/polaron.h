#pragma once
#include "benchmark.h"
#include "adaptive.h"
#include "source_base/module_external/lapack_connector.h"
#include "source_base/module_mixing/broyden_mixing.h"

namespace rirs
{
// Mix full spin operators together. The quadrature and adjoint always see
// occupied, positive semidefinite densities from the preceding diagonalization.
struct ExchangeHistory
{
    Base_Mixing::Broyden_Mixing mix{8};
    Base_Mixing::Mixing_Data data;
    Row input;

    explicit ExchangeHistory(const Row& initial):input(initial)
    {
        mix.mixing_beta=1.;
        mix.init_mixing_data(data,input.size(),sizeof(double));
    }

    void advance(Row& output)
    {
        Base_Mixing::Mixing& base=mix;
        base.push_data(data,input.data(),output.data(),nullptr,true);
        base.cal_coef(data,[this](double* a,double* b) {
            return std::inner_product(a,a+input.size(),b,0.);
        });
        base.mix_data(data,output.data());
        input=output;
    }
};

template<class Ex>
void mix_exchange(Kernel& k,Ex& ex,int rank)
{
    if(k.confirm)
    {
        k.exchange_history.reset();
        k.extrapolated=false;
        if(!rank) std::printf("EXCHANGE_OPERATOR physical\n");
        return;
    }
    const int m=k.ao.back();
    Row op(size_t(m)*m*ex.Hexxs.size());
    auto transfer=[&](bool pack) {
        size_t at=0;
        for(auto& spin:ex.Hexxs)
            for(auto& row:spin)
                for(auto& col:row.second)
                {
                    auto& block=col.second;
                    for(size_t i=0;i<block.shape[0];++i)
                        for(size_t j=0;j<block.shape[1];++j,++at)
                            if(pack) op[at]=block(i,j);
                            else block(i,j)=op[at];
                }
        if(at!=op.size()) throw std::runtime_error("incomplete Gamma exchange");
    };
    int extrapolated=0;
    if(!rank)
    {
        transfer(true);
        if(!k.exchange_history)
            k.exchange_history=std::make_shared<ExchangeHistory>(op);
        else
        {
            k.exchange_history->advance(op);
            extrapolated=1;
        }
        std::printf("EXCHANGE_OPERATOR %s\n",extrapolated?"mixed":"physical");
    }
    MPI_Bcast(&extrapolated,1,MPI_INT,0,k.comm);
    k.extrapolated=extrapolated;
    if(extrapolated)
    {
        MPI_Bcast(op.data(),op.size(),MPI_DOUBLE,0,k.comm);
        transfer(false);
    }
}

template<class D, class Ex>
void update(Kernel& k, const D& ds, Ex& ex)
{
    const double start=barrier(k.comm);
    const auto io=writes();
    int rank;
    MPI_Comm_rank(k.comm,&rank);
    const int m=k.ao.back(),n=k.x.size()/m,w=k.local.size()/m;
    GPU gpu;
    ex.Hexxs.clear();
    ex.Hexxs.resize(ds.size());
    ex.Eexx=0;
    k.densities.clear();
    k.differentiated=false;
    for (size_t s=0;s<ds.size();++s)
    {
        Row d(m*m);
        for (const auto& left:ds[s])
            for (const auto& right:left.second)
            {
                int a=left.first,b=right.first.first;
                for (int i=0;i<k.ao[a+1]-k.ao[a];++i)
                    for (int j=0;j<k.ao[b+1]-k.ao[b];++j)
                        d[k.ao[a]+i+m*(k.ao[b]+j)]+=right.second(i,j);
            }
        MPI_Allreduce(MPI_IN_PLACE,d.data(),d.size(),MPI_DOUBLE,MPI_SUM,k.comm);
        Row h;
        double value=0;
        if(k.integrate) value=adaptive(k,gpu,d,&h);
        else h=exchange(gpu,k.x,k.local,k.kernel,d,m,n,w);
        if(k.integrate && std::getenv("RIRS_COMPARE_SUPPORT"))
        {
            unsetenv("RIRS_COMPARE_SUPPORT");
            unsetenv("RIRS_COMPACT");
            Row full;
            const double reference=adaptive(k,gpu,d,&full);
            setenv("RIRS_COMPACT","1",1);
            double difference=error(h,full);
            if(!rank) std::printf("SUPPORT_CHECK,%.16g,%.16g,%.9g,%.9g\n",
                                  -2*reference,-2*value,-2*(value-reference),difference);
            if(std::abs(reference-value)>1e-7 || difference>1e-6)
                throw std::runtime_error("AO support comparison failed");
        }
        if(k.dunlap)
        {
            auto y=gpu.multiply(n,m,m,k.x,d);
            Row grad(y.size()),xt(y.size());
            for(size_t a=0;a<k.tiles.size();++a)
            {
                const auto& t=k.tiles[a];
                if(!t.folded.empty())
                    cross_gradient(gpu,grad,y,t.folded,t.vz,n,m,k.ao[a],k.ao[a+1]-k.ao[a],t.vz.size()/n);
            }
            for(int j=0;j<m;++j)
                for(int i=0;i<n;++i) xt[j+i*m]=k.x[i+j*n];
            auto cross=gpu.multiply(m,m,n,xt,grad);
            for(size_t i=0;i<h.size();++i) h[i]=cross[i]-h[i];
        }
        if(!k.integrate) MPI_Allreduce(MPI_IN_PLACE,h.data(),h.size(),MPI_DOUBLE,MPI_SUM,k.comm);
        if(!rank && std::getenv("RIRS_RAW"))
        {
            Row a(h.size()),eig(m),work(8*m);
            for(int i=0;i<m;++i)
                for(int j=0;j<m;++j) a[i+m*j]=h[i+m*j]+h[j+m*i];
            int len=8*m,info=0;
            dsyev_("N","U",&m,a.data(),&m,eig.data(),work.data(),&len,&info);
            if(info) throw std::runtime_error("exchange spectrum");
            std::printf("RAWH min=%.12g neg=%ld\n",eig[0],
                        long(std::count_if(eig.begin(),eig.end(),[](double e){return e<-1e-8;})));
        }
        double trace=std::inner_product(h.begin(),h.end(),d.begin(),0.);
        if(k.integrate && !rank) std::printf("EULER %.15g\n",trace-value);
        ex.Eexx-=(ds.size()==1?2.:1.)*(k.integrate?value:trace);
        for (int a=0;a+1<int(k.ao.size());++a)
            for (int b=0;b+1<int(k.ao.size());++b)
            {
                size_t na=k.ao[a+1]-k.ao[a],nb=k.ao[b+1]-k.ao[b];
                RI::Tensor<double> block({na,nb});
                for (size_t i=0;i<na;++i)
                    for (size_t j=0;j<nb;++j)
                        block(i,j)=-h[k.ao[a]+i+m*(k.ao[b]+j)]-h[k.ao[b]+j+m*(k.ao[a]+i)];
                ex.Hexxs[s][a][{b,{0,0,0}}]=std::move(block);
            }
        k.densities.push_back(std::move(d));
    }
    if(std::getenv("RIRS_MIX_OPERATOR")) mix_exchange(k,ex,rank);
    double elapsed=barrier(k.comm)-start;
    long long bytes=writes()-io;
    if(k.integrate) std::printf("RIRS_IO,exchange,%d,%.9g,%lld\n",rank,elapsed,bytes);
    MPI_Allreduce(MPI_IN_PLACE,&bytes,1,MPI_LONG_LONG,MPI_SUM,k.comm);
    if (!rank) std::printf("POLARON spins=%zu seconds=%.6f raw_Ry=%.15g bytes=%lld\n",ds.size(),elapsed,ex.Eexx,bytes);
}
} // namespace rirs
