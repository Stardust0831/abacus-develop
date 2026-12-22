#pragma once
#include "raw_probe.h"
#include "sphere_fit.h"
namespace rirs
{
inline Row inverse_metric(GPU& gpu,Row a,int p,const char* label,int rank,Row* spectrum=nullptr)
{
    cusolverDnHandle_t h;
    cusolverDnCreate(&h);
    Buffer d,w,work,info;
    d.load(a);
    w.reserve(p);
    info.reserve(1);
    int len=0,status=-1;
    cusolverDnDsyevd_bufferSize(h,CUSOLVER_EIG_MODE_VECTOR,CUBLAS_FILL_MODE_UPPER,p,d.data,p,w.data,&len);
    work.reserve(len);
    cusolverDnDsyevd(h,CUSOLVER_EIG_MODE_VECTOR,CUBLAS_FILL_MODE_UPPER,p,d.data,p,w.data,
                      work.data,len,reinterpret_cast<int*>(info.data));
    cudaMemcpy(&status,info.data,sizeof(status),cudaMemcpyDeviceToHost);
    if(status) throw std::runtime_error("metric diagonalization failed");
    Row ev(p);
    cudaMemcpy(ev.data(),w.data,p*sizeof(double),cudaMemcpyDeviceToHost);
    cudaMemcpy(a.data(),d.data,a.size()*sizeof(double),cudaMemcpyDeviceToHost);
    cusolverDnDestroy(h);
    if(spectrum)
    {
        *spectrum=std::move(ev);
        return a;
    }
    if(std::getenv("RIRS_FOURIER"))
    {
        std::printf("SPECTRUM,%s,%.14g,%.14g,%ld,%ld\n",label,ev.front(),ev.back(),
            long(std::count_if(ev.begin(),ev.end(),[](double x){return x<0;})),
            long(std::count_if(ev.begin(),ev.end(),[&](double x){return std::abs(x)>ev.back()*1e-12;})));
        return {};
    }
    Row scaled=a;
    int omitted=0;
    for(int j=0;j<p;++j)
    {
        double s=ev[j]>ev.back()*1e-10?1./ev[j]:0;
        if(!s) ++omitted;
        for(int i=0;i<p;++i) scaled[i+p*j]*=s;
    }
    if(!rank) std::printf("METRIC %s min=%.12g max=%.12g dropped=%d dim=%d\n",
                          label,ev.front(),ev.back(),omitted,p);
    return gpu.multiply(p,p,p,scaled,a,true);
}

// Periodic partition with a compact pair switch. Beyond 2.5 bohr
// from the nearest distance a center loses its comparison to the nearest.
inline double partition(Point q,const Points& centers)
{
    const double own=(q-centers[0]).norm();
    double nearest=own;
    Row dist;
    for(auto c:centers)
    {
        dist.push_back((q-c).norm());
        nearest=std::min(nearest,dist.back());
        if(own>=nearest+2.5) return 0;
    }
    double total=0,weight=0;
    for(size_t i=0;i<dist.size();++i)
    {
        if(dist[i]>=nearest+2.5) continue;
        double w=1;
        for(size_t j=0;j<dist.size();++j) if(i!=j && dist[j]<dist[i]+2.5)
        {
            double u=(dist[i]-dist[j])/2.5;
            for(int k=0;k<3;++k) u*=1.5-.5*u*u;
            w*=.5*(1-u);
        }
        if(!i) weight=w;
        total+=w;
    }
    return weight/total;
}

}
#include "fine.h"
namespace rirs {
template<class CV,class Cell,class Basis>
Row raw_kernel(CV& cv,const Cell& cell,const Basis& basis,const Geometry& g,GPU& gpu,
               const Row& x,int n,int first,int width,int rank,int size,MPI_Comm comm)
{
    const bool screened=std::string(std::getenv("RIRS_RAW"))=="II";
    const int p=g.aux.back(),m=g.ao.back();
    const auto& aux=cv.raw_basis(screened);
    Row v(p*p),overlap(p*p),rhs(n*p);
    const bool fine=std::getenv("RIRS_FINE");
    if(fine)
    {
        v=fourier(cv,cell,rank,size,true);
        fine_rhs(basis,aux,g,x,n,rank,size,rhs);
    }
    const int nr=40,na=302;
    ModuleBase::Lebedev_laikov_grid leb(na);
    leb.generate_grid_points();
    for(int a=rank;a<cell.nat;a+=size)
    {
        Point center=cell.lat0*cell.atoms[g.type[a]].tau[cell.iat2ia[a]];
        if(!fine) {
        auto blocks=cv.cal_Vs(cell,{a},g.images,{{"writable_Vws",false}});
        for(auto& item:blocks[a])
        {
            int b=item.first.first;
            for(int i=0;i<g.naux(a);++i)
                for(int j=0;j<g.naux(b);++j)
                    v[g.aux[a]+i+p*(g.aux[b]+j)]+=item.second(i,j);
        }
        }
        Points neighbors{center};
        std::vector<int> images;
        for(int j=0;j<int(g.images.size());++j)
        {
            Point delta=g.centers[j]-center;
            int b=g.images[j].first;
            if(delta.norm()>1e-8 && delta.norm()<20) neighbors.push_back(g.centers[j]);
            if(delta.norm()<20)
            {
                auto block=cv.raw_metric(g.type[a],g.type[b],delta*(1./cell.lat0));
                for(int i=0;i<g.naux(a);++i)
                    for(int l=0;l<g.naux(b);++l)
                        overlap[g.aux[a]+i+p*(g.aux[b]+l)]+=block(i,l);
            }
            if(delta.norm()<7+aux[g.type[b]][0][0].getRcut()) images.push_back(j);
        }
        if(fine) continue;
        Points points;
        Row weights;
        for(int j=0;j<nr;++j)
        {
            double dr=7./nr,r=dr*(j+.5);
            for(int k=0;k<na;++k)
            {
                Point q=center+r*leb.get_grid_coor()[k];
                double w=partition(q,neighbors)*dr*r*r*leb.get_weight()[k];
                if(w!=0) {points.push_back(q);weights.push_back(w);}
            }
        }
        const int s=points.size();
        Row phi(s*m),psi(s*p);
        #pragma omp parallel for schedule(dynamic)
        for(int b=0;b<cell.nat;++b)
            for(int j:images) if(g.images[j].first==b)
                for(int l=0;l<s;++l)
                {
                    Point d=points[l]-g.centers[j];
                    if(d.norm()<10) evaluate(basis[g.type[b]],d,phi.data()+l+s*g.ao[b],s);
                    if(d.norm()<aux[g.type[b]][0][0].getRcut())
                        evaluate(aux[g.type[b]],d,psi.data()+l+s*g.aux[b],s);
                }
        auto o=gpu.multiply(n,s,m,x,phi,true);
        #pragma omp parallel for
        for(int j=0;j<s;++j)
            for(int i=0;i<n;++i) o[i+n*j]*=o[i+n*j]*weights[j];
        auto part=gpu.multiply(n,p,s,o,psi);
        for(size_t i=0;i<rhs.size();++i) rhs[i]+=part[i];
    }
    for(auto* a:{&v,&overlap,&rhs})
        MPI_Allreduce(MPI_IN_PLACE,a->data(),a->size(),MPI_DOUBLE,MPI_SUM,comm);
    auto vi=inverse_metric(gpu,v,p,"V",rank);
    auto mi=inverse_metric(gpu,overlap,p,"M",rank);
    auto gram=gpu.multiply(n,n,m,x,x,true);
    std::vector<int> idx(n);
    std::iota(idx.begin(),idx.end(),0);
    SphereFit solver;
    auto z=solver.solve(gram,rhs,idx,n,p);
    auto left=gpu.multiply(n,p,p,z,screened?vi:mi);
    if(!screened)
    {
        left=gpu.multiply(n,p,p,left,v);
        left=gpu.multiply(n,p,p,left,mi);
    }
    Row local(width*p);
    for(int j=0;j<p;++j) std::copy_n(z.data()+n*j+first,width,local.data()+width*j);
    return gpu.multiply(n,width,p,left,local,true);
}
}
