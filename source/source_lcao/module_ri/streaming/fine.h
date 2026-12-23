#pragma once
#include <dlfcn.h>
namespace rirs {
template<class CV,class Cell> Row fourier(CV&,const Cell&,int=0,int=1,bool=false,const Row* =nullptr);

template<class Basis,class Aux>
void fine_rhs(const Basis& basis,const Aux& aux,const Geometry& g,const Row& x,int n,
              int rank,int size,Row& rhs,const Points* check=nullptr,
              std::vector<Row>* cache=nullptr,bool reverse=false,Row* forces=nullptr)
{
    using Fn=void(*)(cublasHandle_t,int,int,int,int,int,double*,double*,double*,double*,double*,double*,double*,double*);
    auto lib=dlopen(std::getenv("RIRS_LIB"),RTLD_NOW);
    if(!lib) throw std::runtime_error(dlerror());
    auto batch=reinterpret_cast<Fn>(dlsym(lib,"fine_batch"));
    if(!batch) throw std::runtime_error(dlerror());
    cublasHandle_t h;
    cublasCreate(&h);
    bool overlap=!n && std::getenv("RIRS_FIXED");
    const auto& columns=(n||overlap)?g.ao:g.aux;
    const auto& right=overlap?g.ao:g.aux;
    int m=columns.back(),p=right.back(),nat=g.type.size();
    Row tables;
    std::vector<int> offsets,counts;
    for(int a=0;a<nat;++a)
    {
        int t=g.type[a];
        Row desc;
        auto pack=[&](const auto& shells,int start,bool auxiliary){
            for(int l=0;l<int(shells.size());++l)
                for(const auto& f:shells[l])
                {
                    desc.insert(desc.end(),{f.getRcut(),f.getDruniform(),double(l),
                        double(tables.size()),double(auxiliary?-1-start:start)});
                    for(int i=0;i<f.getNruniform();++i)
                        tables.insert(tables.end(),{f.getPsiuniform()[i],f.getDpsiuniform()[i]});
                    start+=2*l+1;
                }
        };
        pack(basis[t],columns[a],false);
        pack(aux[t],right[a],true);
        offsets.push_back(tables.size());
        counts.push_back(desc.size()/5);
        tables.insert(tables.end(),desc.begin(),desc.end());
    }
    Buffer dt,di,dq,dx,dr,phi,psi,o;
    dt.load(tables); if(n) dx.load(x); dr.load(rhs);
    const int nr=256,na=3470,limit=16384;
    ModuleBase::Lebedev_laikov_grid leb(na);
    leb.generate_grid_points();
    if(check)
    {
        int s=check->size();
        Row images,device(s*m);
        for(size_t j=0;j<g.images.size();++j)
        {
            Point c=g.centers[j];
            int b=g.images[j].first,t=g.type[b];
            images.insert(images.end(),{c.x,c.y,c.z,double(offsets[b]),double(counts[b]),
                double(std::max(basis[t].size(),aux[t].size())-1),10.});
        }
        di.load(images);
        phi.reserve(s*m); psi.reserve(s*p);
        for(int fold:{0,1})
        {
            Row pts;
            int outside=0;
            for(auto q:*check)
            {
                bool wrap=false;
                for(double* v:{&q.x,&q.y,&q.z})
                {
                    if(*v<0 || *v>=15.1) wrap=true;
                    if(fold) *v-=15.1*std::floor(*v/15.1);
                }
                outside+=wrap;
                pts.insert(pts.end(),{q.x,q.y,q.z,1.});
            }
            dq.load(pts);
            batch(h,-1,m,p,s,images.size()/7,dq.data,di.data,dt.data,phi.data,psi.data,nullptr,nullptr,nullptr);
            if(cudaMemcpy(device.data(),phi.data,device.size()*8,cudaMemcpyDeviceToHost)!=cudaSuccess)
                throw std::runtime_error("point comparison");
            double peak=0;
            for(size_t i=0;i<x.size();++i) peak=std::max(peak,std::abs(x[i]-device[i]));
            std::printf("POINT,%d,%d,%d,%.17g\n",s,fold,outside,peak);
        }
        cublasDestroy(h);
        dlclose(lib);
        return;
    }
    for(int a=rank;a<nat;a+=size)
    {
        if((!n || std::getenv("RIRS_FIXED")) && a%8) continue;
        Point center;
        for(size_t j=0;j<g.images.size();++j)
            if(g.images[j]==Image{a,{0,0,0}}) center=g.centers[j];
        Points neighbors{center};
        std::vector<int> owners{a},atoms;
        Row images;
        for(size_t j=0;j<g.images.size();++j)
        {
            Point c=g.centers[j];
            double d=(c-center).norm();
            if(d>1e-8 && d<25) {neighbors.push_back(c);owners.push_back(g.images[j].first);}
            int b=g.images[j].first,t=g.type[b];
            double radius=std::max(10.,aux[t][0][0].getRcut());
            if(d<10+radius) atoms.push_back(b);
            if(d<10+radius)
                images.insert(images.end(),{c.x,c.y,c.z,double(offsets[b]),double(counts[b]),
                    double(std::max(basis[t].size(),aux[t].size())-1),radius});
        }
        di.load(images);
        Row temporary;
        Row& pts=cache?cache->at(a):temporary;
        if(pts.empty())
        {
        std::vector<Row> rings(nr);
        #pragma omp parallel for schedule(dynamic)
        for(int j=0;j<nr;++j)
        {
            double u=M_PI*(j+.5)/nr,r=5*(1-std::cos(u)),dr=5*M_PI*std::sin(u)/nr;
            for(int k=0;k<na;++k)
            {
                Point q=center+r*leb.get_grid_coor()[k];
                double w=partition(q,neighbors)*dr*r*r*leb.get_weight()[k];
                if(w!=0) rings[j].insert(rings[j].end(),{q.x,q.y,q.z,w});
            }
        }
        for(auto& ring:rings) pts.insert(pts.end(),ring.begin(),ring.end());
        }
        for(int start=0;start<int(pts.size()/4);start+=limit)
        {
            int s=std::min(limit,int(pts.size()/4)-start);
            dq.load(Row(pts.begin()+4*start,pts.begin()+4*(start+s)));
            phi.reserve(s*m); psi.reserve(s*p); o.reserve(s*(reverse?2*n:n==160?13040:n));
            batch(h,forces?-100000-n:reverse?-n:n,m,p,s,images.size()/7,dq.data,di.data,dt.data,phi.data,psi.data,dx.data,o.data,dr.data);
            if(forces)
            {
                Row bars(s+3*atoms.size());
                if(cudaMemcpy(bars.data(),dr.data,bars.size()*8,cudaMemcpyDeviceToHost)!=cudaSuccess)
                    throw std::runtime_error("ionic adjoint");
                for(size_t i=0;i<atoms.size();++i) for(int j=0;j<3;++j)
                {
                    (*forces)[3*atoms[i]+j]+=bars[s+3*i+j];
                    (*forces)[3*a+j]-=bars[s+3*i+j];
                }
                #pragma omp parallel
                {
                    Row local(3*nat),dist,grad;
                    std::vector<int> selected;
                    #pragma omp for schedule(dynamic,64)
                    for(int l=0;l<s;++l)
                    {
                        auto t=pts.data()+4*(start+l);
                        Point q(t[0],t[1],t[2]);
                        dist.clear(); selected.clear();
                        double bound=(q-center).norm()+5;
                        for(size_t i=0;i<neighbors.size();++i)
                        {
                            double r=(q-neighbors[i]).norm();
                            if(r<bound) {dist.push_back(r);selected.push_back(i);}
                        }
                        double part=compact_partition(dist,&grad);
                        if(!part) continue;
                        for(size_t i=1;i<dist.size();++i) if(grad[i] && dist[i]>1e-14)
                        {
                            int j=selected[i],b=owners[j];
                            auto v=(q-neighbors[j])*(bars[l]*t[3]*grad[i]/(part*dist[i]));
                            local[3*b]+=v.x; local[3*b+1]+=v.y; local[3*b+2]+=v.z;
                            local[3*a]-=v.x; local[3*a+1]-=v.y; local[3*a+2]-=v.z;
                        }
                    }
                    #pragma omp critical
                    for(int i=0;i<3*nat;++i) (*forces)[i]+=local[i];
                }
                continue;
            }
            if(start==0 || start==limit*10)
            {
                Row cpu(m+p),device(m+p);
                Point q(pts[start*4],pts[start*4+1],pts[start*4+2]);
                for(size_t j=0;j<g.images.size();++j)
                {
                    int b=g.images[j].first,t=g.type[b];
                    Point d=q-g.centers[j];
                    if(d.norm()<10) evaluate(basis[t],d,cpu.data()+columns[b],1);
                    if(d.norm()<aux[t][0][0].getRcut()) evaluate(aux[t],d,cpu.data()+m+right[b],1);
                }
                cudaMemcpy2D(device.data(),8,phi.data,s*8,8,m,cudaMemcpyDeviceToHost);
                if(!n) for(int i=0;i<m;++i) cpu[i]*=pts[4*start+3];
                cudaMemcpy2D(device.data()+m,8,psi.data,s*8,8,p,cudaMemcpyDeviceToHost);
                double err=0;
                for(int i=0;i<m+p;++i) err=std::max(err,std::abs(cpu[i]-device[i]));
                std::printf("FINE atom=%d start=%d points=%zu err=%.9g\n",a,start,pts.size()/4,err);
                std::fflush(stdout);
                if(!(err<1e-8)) throw std::runtime_error("CUDA basis mismatch");
            }
        }
    }
    if(cudaMemcpy(rhs.data(),dr.data,rhs.size()*8,cudaMemcpyDeviceToHost)!=cudaSuccess)
        throw std::runtime_error("fine grid failed");
    cublasDestroy(h);
    dlclose(lib);
}
}
