#pragma once
#include <dlfcn.h>
#include "contract.h"
#include "grid_plan.h"
#include "translations.h"
#include "sample_rows.h"
namespace rirs {
template<class CV,class Cell> Row fourier(CV&,const Cell&,int=0,int=1,bool=false,const Row* =nullptr);

inline void partition_neighbors(const Geometry& g,int a,Point center,Points& neighbors,std::vector<int>& owners)
{
    neighbors.push_back(center);
    owners.push_back(a);
    for(size_t j=0;j<g.images.size();++j)
    {
        const double d=(g.centers[j]-center).norm();
        if(d>1e-8 && d<25)
        {
            neighbors.push_back(g.centers[j]);
            owners.push_back(g.images[j].first);
        }
    }
}

// The last coordinate contains the original weight, or the weight times
// its adjoint when the periodic projection has already applied it.
inline void partition_force(int a,const Points& neighbors,const std::vector<int>& owners,
                            int s,const double* points,const double* bars,Row& forces)
{
    const Point center=neighbors.front();
    #pragma omp parallel
    {
        Row local(forces.size());
        Row dist;
        Row grad;
        std::vector<int> selected;
        #pragma omp for schedule(dynamic,64)
        for(int l=0;l<s;++l)
        {
            const double* t=points+4*l;
            const Point q(t[0],t[1],t[2]);
            dist.clear();
            selected.clear();
            const double bound=(q-center).norm()+5;
            for(size_t i=0;i<neighbors.size();++i)
            {
                const double r=(q-neighbors[i]).norm();
                if(r<bound) {dist.push_back(r);selected.push_back(i);}
            }
            const double part=compact_partition(dist,&grad);
            if(!part) continue;
            const double scale=bars ? bars[l]*t[3] : t[3];
            for(size_t i=1;i<dist.size();++i) if(grad[i] && dist[i]>1e-14)
            {
                const int j=selected[i];
                const int b=owners[j];
                const Point v=(q-neighbors[j])*(scale*grad[i]/(part*dist[i]));
                local[3*b]+=v.x; local[3*b+1]+=v.y; local[3*b+2]+=v.z;
                local[3*a]-=v.x; local[3*a+1]-=v.y; local[3*a+2]-=v.z;
            }
        }
        #pragma omp critical
        for(size_t i=0;i<forces.size();++i) forces[i]+=local[i];
    }
}

template<class Basis,class Aux>
void integrate_grid(const Basis& basis,const Aux& aux,const Geometry& g,const Row& x,int n,
                    int rank,int size,Row& rhs,const Points* check,
                    std::vector<Row>* cache,bool reverse,Row* forces,bool row_shard)
{
    const auto io_before=writes();
    const double tic=MPI_Wtime();
    using Fn=void(*)(cublasHandle_t,int,int,int,int,int,double*,double*,double*,double*,double*,double*,double*,double*,
                     double*,int,double*,bool);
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
    std::map<int,std::vector<size_t>> samples;
    for(int a=0;a<nat;++a)
    {
        int t=g.type[a];
        auto& radial=samples[t];
        size_t shell=0;
        Row desc;
        auto pack=[&](const auto& shells,int start,bool auxiliary){
            for(int l=0;l<int(shells.size());++l)
                for(const auto& f:shells[l])
                {
                    if(shell==radial.size())
                    {
                        radial.push_back(tables.size());
                        for(int i=0;i<f.getNruniform();++i)
                            tables.insert(tables.end(),{f.getPsiuniform()[i],f.getDpsiuniform()[i]});
                    }
                    desc.insert(desc.end(),{f.getRcut(),f.getDruniform(),double(l),
                        double(radial[shell++]),double(auxiliary?-1-start:start)});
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
    Buffer map,packed;
    const bool local=n && !check && std::getenv("RIRS_COMPACT");
    const bool fixed_density=!row_shard && std::getenv("RIRS_FIXED");
    const bool occupied=n==160 && fixed_density;
    long long selected_columns=0,total_columns=0;
    long long selected_aux=0,total_aux=0,selected_images=0,total_images=0;
    if(n) dx.load(x);
    if(!forces) dr.load(rhs);
    const auto& plan=grid_plan();
    auto& stats=grid_times();
    const int nr=plan.nr,na=plan.na;
    ModuleBase::Lebedev_laikov_grid leb(na);
    leb.generate_grid_points();
    TranslationGrid folded;
    const bool translate=row_shard && local && translation_sites(g,folded);
    if (row_shard)
    {
        Dl_info loaded{};
        if (!dladdr(reinterpret_cast<void*>(batch), &loaded))
            throw std::runtime_error("RI-RS quadrature library not resolved");
        const char* mode = "translation";
        if (forces) mode = translate ? "ionic-translation" : "ionic-direct";
        else if (!local) mode = "control-direct";
        else if (!translate) mode = "geometry-direct";
        std::printf("RIRS_QUADRATURE,%d,%d,%zu,%s,%s\n", rank, int(reverse), size_t(n) * p,
                    mode, loaded.dli_fname);
    }
    if(translate)
    {
        std::printf("TRANSLATION_SHAPE,%d,%d,%d,%d,%d\n", rank, folded.nx, folded.ny, folded.nz, n);
        std::printf("PERIODIC_GRID,%d,%d,%zu,%zu,%d\n",rank,folded.cells,folded.sublattices.size(),folded.aux.defects.size(),int(reverse));
        std::fflush(stdout);
        Row radii(nat);
        Row order(nat);
        for(int a=0;a<nat;++a)
        {
            const int t=g.type[a];
            radii[a]=std::max(10.,aux[t][0][0].getRcut());
            order[a]=std::max(basis[t].size(),aux[t].size())-1;
        }
        translation_images(g,folded,offsets,counts,radii,order,tables,true);
        for(int a=0;a<nat;++a)
        {
            radii[a]=10;
            order[a]=basis[g.type[a]].size()-1;
        }
        translation_images(g,folded,offsets,counts,radii,order,tables,false);
        for(int j=0;j<nr;++j)
        {
            const double v=(j+.5)/nr;
            const double u=M_PI*(j+.5)/nr;
            const double r=plan.map==1 ? 10*v*v : 5*(1-std::cos(u));
            for(int k=0;k<na;++k)
            {
                const Point q=r*leb.get_grid_coor()[k];
                folded.offsets.insert(folded.offsets.end(),{q.x,q.y,q.z});
            }
        }
    }
    dt.load(tables);
    int limit=n>10000 || p>10000 ? direct_points : 16384;
    if(forces && row_shard && (!translate || !folded.aux.defects.empty()))
    {
        const size_t pack_size=local ? size_t(n)*m : 0;
        limit=sampling_tile_points(pack_size,m+p+2*n+5,2048);
        std::printf("IONIC_DIRECT,%d,%d,%d\n", rank, n, limit);
    }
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
            batch(h,-1,m,p,s,images.size()/7,dq.data,di.data,dt.data,phi.data,psi.data,nullptr,nullptr,nullptr,nullptr,m,nullptr,false);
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
    // A row shard owns its interpolation rows for the entire quadrature.
    const int first_atom=row_shard ? 0 : rank;
    const int stride=row_shard ? 1 : size;
    for(int a=first_atom;a<nat;a+=stride)
    {
        if((!n || fixed_density) && a%8) continue;
        Point center;
        for(size_t j=0;j<g.images.size();++j)
            if(g.images[j]==Image{a,{0,0,0}}) center=g.centers[j];
        Points neighbors;
        std::vector<int> owners;
        std::vector<int> atoms;
        partition_neighbors(g,a,center,neighbors,owners);
        Row images;
        if(!translate || folded.family[a]<0) for(size_t j=0;j<g.images.size();++j)
        {
            Point c=g.centers[j];
            double d=(c-center).norm();
            int b=g.images[j].first,t=g.type[b];
            double radius=std::max(10.,aux[t][0][0].getRcut());
            if(d<10+radius) atoms.push_back(b);
            if(d<10+radius)
                images.insert(images.end(),{c.x,c.y,c.z,double(offsets[b]),double(counts[b]),
                    double(std::max(basis[t].size(),aux[t].size())-1),radius});
        }
        if(!local) di.load(images);
        Row temporary;
        Row& pts=cache?cache->at(a):temporary;
        if(pts.empty())
        {
        const double partition_start=MPI_Wtime();
        std::vector<Row> rings(nr);
        #pragma omp parallel for schedule(dynamic)
        for(int j=0;j<nr;++j)
        {
            double u=M_PI*(j+.5)/nr,r=5*(1-std::cos(u)),dr=5*M_PI*std::sin(u)/nr;
            if(plan.map==1)
            {
                double v=(j+.5)/nr;
                r=10*v*v;
                dr=20*v/nr;
            }
            for(int k=0;k<na;++k)
            {
                Point q=center+r*leb.get_grid_coor()[k];
                double w=partition(q,neighbors)*dr*r*r*leb.get_weight()[k];
                if(std::abs(w)>plan.cut) rings[j].insert(rings[j].end(),{q.x,q.y,q.z,w});
            }
        }
        for(auto& ring:rings) pts.insert(pts.end(),ring.begin(),ring.end());
        stats.becke+=MPI_Wtime()-partition_start;
        }
        if(!reverse) stats.points+=pts.size()/4;
        if(translate && folded.family[a]>=0)
        {
            translation_site(folded,a,pts);
            continue;
        }
        for(int start=0;start<int(pts.size()/4);start+=limit)
        {
            int s=std::min(limit,int(pts.size()/4)-start);
            dq.load(Row(pts.begin()+4*start,pts.begin()+4*(start+s)));
            Row mapping,batch_images;
            std::vector<int> batch_atoms;
            int active=m;
            if(local)
            {
                double radius=0;
                for(int j=start;j<start+s;++j)
                    radius=std::max(radius,(center-Point(pts[4*j],pts[4*j+1],pts[4*j+2])).norm());
                std::vector<bool> used(nat),used_aux(nat);
                for(size_t j=0;j<atoms.size();++j)
                {
                    Point c(images[7*j],images[7*j+1],images[7*j+2]);
                    const int b=atoms[j];
                    double lower=(center-c).norm()-radius-1e-10;
                    if(lower>images[7*j+6]) continue;
                    if(lower<=10.) used[b]=true;
                    if(lower<=aux[g.type[b]][0][0].getRcut()) used_aux[b]=true;
                    batch_images.insert(batch_images.end(),images.data()+7*j,images.data()+7*j+7);
                    batch_atoms.push_back(b);
                }
                di.load(batch_images);
                selected_images+=size_t(s)*batch_atoms.size();
                total_images+=size_t(s)*atoms.size();
                for(int b=0;b<nat;++b)
                    if(used_aux[b]) selected_aux+=size_t(s)*(right[b+1]-right[b]);
                total_aux+=size_t(s)*p;
                mapping.assign(m,-1.);
                for(int b=0;b<nat;++b) if(used[b])
                    for(int j=columns[b];j<columns[b+1];++j)
                    {
                        mapping[j]=mapping.size()-m;
                        mapping.push_back(j);
                    }
                active=mapping.size()-m;
                if(!active) throw std::runtime_error("empty AO support");
                map.load(mapping);
                packed.reserve(size_t(n)*active);
                selected_columns+=size_t(s)*active;
                total_columns+=size_t(s)*m;
            }
            phi.reserve(s*m); psi.reserve(s*p); o.reserve(s*(reverse?2*n:occupied?13040:n));
            const auto& image_atoms=local?batch_atoms:atoms;
            int image_count=image_atoms.size();
            if(forces) dr.reserve(s+3*image_atoms.size());
            double mark=0;
            if(plan.profile)
            {
                double start_sample=stats.stamp();
                batch(h,-1,m,p,s,image_count,dq.data,di.data,dt.data,phi.data,psi.data,nullptr,nullptr,nullptr,map.data,active,nullptr,false);
                mark=stats.stamp();
                stats.ao+=mark-start_sample;
                image_count=-image_count;
            }
            batch(h,forces?-100000-n:reverse?-n:n,m,p,s,image_count,dq.data,di.data,dt.data,phi.data,psi.data,dx.data,o.data,dr.data,map.data,active,packed.data,occupied);
            if(plan.profile) (reverse?stats.reverse:stats.y)+=stats.stamp()-mark;
            if(forces)
            {
                Row bars(s+3*image_atoms.size());
                if(cudaMemcpy(bars.data(),dr.data,bars.size()*8,cudaMemcpyDeviceToHost)!=cudaSuccess)
                    throw std::runtime_error("ionic adjoint");
                for(size_t i=0;i<image_atoms.size();++i) for(int j=0;j<3;++j)
                {
                    (*forces)[3*image_atoms[i]+j]+=bars[s+3*i+j];
                    (*forces)[3*a+j]-=bars[s+3*i+j];
                }
                partition_force(a,neighbors,owners,s,pts.data()+4*start,bars.data(),*forces);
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
                if(local)
                {
                    Row tmp(device.begin(),device.begin()+active);
                    std::fill_n(device.begin(),m,0.);
                    for(int j=0;j<active;++j) device[int(mapping[m+j])]=tmp[j];
                }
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
    if(translate)
    {
        di.clear();
        phi.clear();
        psi.clear();
        packed.clear();
        o.clear();
        for(Sublattice& group:folded.sublattices)
            for(int i=0;i<nr*na;++i)
                for(const SiteSamples& site:group.sites)
                    if(!site.weights.empty() && site.weights[i])
                    {
                        group.kept.push_back(i);
                        break;
                    }
        if(forces)
        {
            using Grad=void(*)(cublasHandle_t,int,int,int,double*,double*,TranslationGrid&,double*);
            Grad gradient=reinterpret_cast<Grad>(dlsym(lib,"periodic_forces"));
            if(!gradient) throw std::runtime_error(dlerror());
            const double start=plan.profile ? stats.stamp() : 0.;
            gradient(h,n,m,p,dx.data,dt.data,folded,forces->data());
            const double end=plan.profile ? stats.stamp() : 0.;
            for(const Sublattice& group:folded.sublattices)
                for(const SiteSamples& site:group.sites) if(site.atom>=0)
                {
                    const Point center(site.center[0],site.center[1],site.center[2]);
                    Points neighbors;
                    std::vector<int> owners;
                    partition_neighbors(g,site.atom,center,neighbors,owners);
                    Row pts;
                    pts.reserve(4*group.kept.size());
                    for(int i:group.kept) if(site.weights[i])
                    {
                        const double* q=folded.offsets.data()+3*i;
                        pts.insert(pts.end(),{center.x+q[0],center.y+q[1],center.z+q[2],site.weights[i]});
                    }
                    partition_force(site.atom,neighbors,owners,pts.size()/4,pts.data(),nullptr,*forces);
                }
            if(plan.profile) std::printf("IONIC_FOLD,%d,%.9g,%.9g\n",rank,end-start,stats.stamp()-end);
        }
        else
        {
            using Fold=void(*)(cublasHandle_t,int,int,int,double*,double*,double*,const TranslationGrid&,bool);
            Fold integrate=reinterpret_cast<Fold>(dlsym(lib,"periodic_integrate"));
            if(!integrate) throw std::runtime_error(dlerror());
            integrate(h,n,m,p,dx.data,dr.data,dt.data,folded,reverse);
        }
    }
    if(!forces && cudaMemcpy(rhs.data(),dr.data,rhs.size()*8,cudaMemcpyDeviceToHost)!=cudaSuccess)
        throw std::runtime_error("fine grid failed");
    cublasDestroy(h);
    dlclose(lib);
    if(local) std::printf("SUPPORT,%d,%lld,%lld\n",rank,selected_columns,total_columns);
    if(local) std::printf("AUX_COVERAGE,%s,%d,%lld,%lld,%lld,%lld\n",
                          forces?"ionic_grid":reverse?"reverse_grid":"grid",rank,
                          selected_aux,total_aux,selected_images,total_images);
    std::printf("RIRS_IO,%s,%d,%.9g,%lld\n",forces?"ionic_grid":reverse?"reverse_grid":"grid",rank,
                MPI_Wtime()-tic,(long long)(writes()-io_before));
}

template<class Basis,class Aux>
void fine_rhs(const Basis& basis,const Aux& aux,const Geometry& g,const Row& x,int n,
              int rank,int size,Row& rhs,const Points* check=nullptr,
              std::vector<Row>* cache=nullptr,bool reverse=false,Row* forces=nullptr)
{
    integrate_grid(basis,aux,g,x,n,rank,size,rhs,check,cache,reverse,forces,false);
}

// Columns of XD, the auxiliary adjoint and rhs share the same packed row order.
// The caller owns global coverage and the single reduction of local ionic forces.
template<class Basis,class Aux>
void fine_rhs_rows(const Basis& basis,const Aux& aux,const Geometry& g,const Row& xd,
                   int local_n,int global_n,const std::vector<int>& rows,int rank,
                   Row& rhs,std::vector<Row>* cache,bool reverse,Row* forces)
{
    const int m=g.ao.back();
    const int p=g.aux.back();
    const size_t inputs=reverse ? m+p : m;
    const size_t outputs=reverse ? m : p;
    if(local_n<0 || global_n<local_n || rows.size()!=size_t(local_n) ||
       xd.size()!=inputs*rows.size() || (!forces && rhs.size()!=outputs*rows.size()) ||
       (forces && (!reverse || forces->size()!=3*g.type.size())))
        throw std::invalid_argument("RI-RS row shard dimensions");
    if(!local_n) return;
    std::vector<bool> assigned(global_n);
    for(int i:rows)
    {
        if(i<0 || i>=global_n || assigned[i])
            throw std::invalid_argument("RI-RS row shard index");
        assigned[i]=true;
    }
    integrate_grid(basis,aux,g,xd,local_n,rank,1,rhs,nullptr,cache,reverse,forces,true);
}
}
