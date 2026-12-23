#pragma once
#include "sweep.h"
#include "exchange.h"
#include "cluster.h"
#include "raw_kernel.h"
#include "fourier.h"
#include <functional>
#ifdef __CUBLASMP
#include "distributed_linalg.h"
#endif

namespace rirs
{
struct Tile
{
    std::vector<int> index;
    Row z, vz, folded;
};

inline double barrier(MPI_Comm comm)
{
    MPI_Barrier(comm);
    return MPI_Wtime();
}

struct Kernel
{
    std::function<void(const Row&,Row&,bool,Row*)> integrate;
    const UnitCell* cell=nullptr;
    Row x,local,kernel;
    Points offsets,points;
    std::vector<Tile> tiles;
    std::vector<Row> densities;
    std::vector<int> ao;
    std::vector<int> rows;
    MPI_Comm comm;
    bool differentiated=false;
    bool dunlap=false;
    bool shared_fit=false;
    int metric_width=0;
};

template<class CV, class Cell, class Orbitals, class Density>
void benchmark(CV& cv, const Cell& cell, const Orbitals& basis, int lp, double cutoff,
               const Density& density, MPI_Comm comm, Kernel* cache=nullptr)
{
    int rank,size,device;
    MPI_Comm_rank(comm,&rank);
    MPI_Comm_size(comm,&size);
    if (cudaGetDevice(&device)!=cudaSuccess) throw std::runtime_error("GPU unavailable");
    char pci[32]={};
    cudaDeviceGetPCIBusId(pci,sizeof(pci),device);
    const auto io=writes();
    const double start=barrier(comm);
    GPU gpu;
    Geometry g(cell,cv,std::getenv("RIRS_FINE")?60.:6*cutoff);
    int la=0;
    for (const auto& t:basis) la=std::max(la,int(t.size())-1);
    const bool optimized=std::getenv("RIRS_LBFGS");
    if(optimized && (!std::getenv("RIRS_ALPHA") || !std::getenv("RIRS_LAMBDA")))
        throw std::invalid_argument("missing RIRS_ALPHA or RIRS_LAMBDA");
    const bool raw=std::getenv("RIRS_RAW");
    const bool initial=std::getenv("RIRS_IDEAL");
    const bool blocked = std::getenv("RIRS_DISTRIBUTED");
    if (blocked && (!raw || !std::getenv("RIRS_ADAPT") || !cache))
        throw std::invalid_argument("distributed fit requires adaptive RI-RS");
    if(raw && (!cache || (cell.nat!=40 && !blocked && !(cell.nat==135 && std::getenv("RIRS_ADAPT")))
               || optimized || !std::getenv("RIRS_ALPHA")))
        throw std::invalid_argument("raw BTO configuration");
    const int alpha=optimized||raw?std::stoi(std::getenv("RIRS_ALPHA")):10;
    const double lambda=optimized?std::stod(std::getenv("RIRS_LAMBDA")):1e-8;
    const int nat=cell.nat,m=g.ao.back(),n=alpha*m;
    if(optimized && (nat!=40 || alpha<10 || alpha>16 || lambda<=0))
        throw std::invalid_argument("invalid optimization parameters");
    if (size!=4 && !std::getenv("RIRS_ADAPT"))
        throw std::invalid_argument("nonadaptive BTO benchmark requires four ranks");
    if (nat!=135 && nat!=40 && nat!=5 && !(blocked && (nat==320 || nat==500)))
        throw std::invalid_argument("expected Gamma BTO");
    Point periods=cell.lat0*Point(cell.latvec.e11,cell.latvec.e22,cell.latvec.e33);
    Geometry ideal=g;
    if(!raw) for (Point& pt:ideal.centers)
        for (double* coord:{&pt.x,&pt.y,&pt.z})
            *coord=std::round(*coord/3.775)*3.775;
    std::vector<Tile> tile(nat);
    Points pts(n);
    Points offsets(n);
    const bool reuse=cache && !cache->offsets.empty();
    if (reuse)
    {
        if (cache->ao!=g.ao) throw std::invalid_argument("changed orbital layout");
        offsets=std::move(cache->offsets);
        cache->tiles.clear();
        Row().swap(cache->x);
        Row().swap(cache->kernel);
        Row().swap(cache->local);
        cache->densities.clear();
    }
    Row x(blocked ? 0 : size_t(n)*m);
    if(optimized && !reuse)
    {
        if(!rank)
        {
            std::map<int,Points> shared;
            SphereFit fit;
            for(int a=0;a<nat;++a)
            {
                auto& p=shared[g.type[a]];
                if(p.empty())
                    p=optimize_cluster(cv,cell,g,basis,a,g.grid(a,alpha,la,lp,cutoff,basis),
                                       lambda,gpu,fit);
                std::copy(p.begin(),p.end(),offsets.begin()+alpha*g.ao[a]);
            }
        }
        MPI_Bcast(offsets.data(),3*n,MPI_DOUBLE,0,comm);
    }
    int owned=0;
    if(raw && !initial)
    {
        if(!rank) transfer(offsets,false);
        MPI_Bcast(offsets.data(),3*n,MPI_DOUBLE,0,comm);
    }
    for (int a=rank;a<nat;a+=size)
    {
        const int first=alpha*g.ao[a],count=alpha*g.width(a);
        ++owned;
        auto atom=std::find(g.images.begin(),g.images.end(),Image{a,{0,0,0}})-g.images.begin();
        if (!reuse && !optimized && (!raw || initial))
        {
            auto ref=ideal.grid(a,alpha,la,lp,cutoff,basis);
            for (int i=0;i<count;++i) offsets[first+i]=ref[i]-ideal.centers[atom];
        }
        Points p(count);
        for (int i=0;i<count;++i) p[i]=g.centers[atom]+offsets[first+i];
        std::copy(p.begin(),p.end(),pts.begin()+first);
        if (blocked) continue;
        Row values=g.samples(p,cutoff,basis);
        for (int j=0;j<m;++j)
            std::copy_n(values.data()+count*j,count,x.data()+n*j+first);
    }
    for (int a=0;a<nat;++a)
        MPI_Bcast(pts.data()+alpha*g.ao[a],3*alpha*g.width(a),MPI_DOUBLE,a%size,comm);
    if (!blocked) MPI_Allreduce(MPI_IN_PLACE,x.data(),x.size(),MPI_DOUBLE,MPI_SUM,comm);
    const double gridded=barrier(comm);
    if(raw)
    {
        if(initial)
        {
            for(int a=0;a<nat;++a)
                MPI_Bcast(offsets.data()+alpha*g.ao[a],3*alpha*g.width(a),MPI_DOUBLE,a%size,comm);
            if(!rank && !std::getenv("RIRS_DIRECTION")) transfer(offsets,true);
            if(std::getenv("RIRS_TEST_CASE"))
            {
                MPI_Finalize();
                std::exit(0);
            }
        }
        int first=n*rank/size,cols=n*(rank+1)/size-first;
        if(std::getenv("RIRS_ADAPT"))
        {
            cache->points=pts;
            cache->metric_width = g.aux.back();
            if (blocked)
            {
#ifdef __CUBLASMP
                cache->rows = distributed::sampling_rows(n, rank, size);
                const int local = cache->rows.size();
                x.resize(size_t(local) * m);
                #pragma omp parallel for schedule(dynamic)
                for (int start = 0; start < local; start += distributed::sample_block)
                {
                    const int width = std::min(distributed::sample_block, local - start);
                    const int offset = cache->rows[start];
                    Points batch(pts.begin() + offset, pts.begin() + offset + width);
                    Row values = g.samples(batch, cutoff, basis);
                    for (int j = 0; j < m; ++j)
                    {
                        std::copy_n(values.data() + size_t(j) * width, width, x.data() + size_t(j) * local + start);
                    }
                }
                const double sampled = barrier(comm);
                Row v = fourier(cv, cell, rank, size, true);
                const double built = barrier(comm);
                distributed::Grid grid(rank, size);
                distributed::Matrix metric(grid, cache->metric_width, cache->metric_width);
                metric.load(v);
                Row().swap(v);
                distributed::whiten(metric, cache->kernel);
                const double ready = barrier(comm);
                std::printf("BLOCK_GRID,%d,%d,%d,%d,%d,%zu\n", rank, n, m, cache->metric_width, local, metric.elements);
                if (!rank) std::printf("GRID_BUILD,%.9g,%.9g,%.9g\n", sampled-start, built-sampled, ready-built);
#else
                throw std::invalid_argument("RIRS_DISTRIBUTED requires cuBLASMp");
#endif
            }
            else
            {
            cache->shared_fit=std::getenv("RIRS_SHARED_FIT");
            std::printf("FIT_OWNER,%d,%d,%d\n",rank,int(cache->shared_fit),int(!cache->shared_fit || !rank));
            Row v=fourier(cv,cell,rank,size,true);
            if(cache->shared_fit)
                MPI_Reduce(rank?v.data():MPI_IN_PLACE,v.data(),v.size(),MPI_DOUBLE,MPI_SUM,0,comm);
            else MPI_Allreduce(MPI_IN_PLACE,v.data(),v.size(),MPI_DOUBLE,MPI_SUM,comm);
            double v_done=barrier(comm);
            Row ev;
            int p=g.aux.back();
            if(!cache->shared_fit || !rank)
            {
                cache->kernel=inverse_metric(gpu,std::move(v),p,"V",rank,&ev);
                if(ev.front()<=0) throw std::runtime_error("nonpositive V");
                if(!rank) std::printf("V_FULL,%d,%.15g,%.15g\n",p,ev.front(),ev.back());
                for(int j=0;j<p;++j) for(int i=0;i<p;++i)
                    cache->kernel[i+p*j]/=std::sqrt(ev[j]);
            }
            double inv_done=barrier(comm);
            if(!rank) std::printf("GRID_BUILD,%.9g,%.9g,%.9g\n",gridded-start,v_done-gridded,inv_done-v_done);
            }
            cache->integrate=[&cv,&basis,g,n,rank,size,cache,points=std::vector<Row>(nat),prev=grid_plan()](const Row& a,Row& b,bool back,Row* force) mutable {
                auto& next=grid_plan();
                if(prev.nr!=next.nr || prev.na!=next.na || prev.map!=next.map || prev.cut!=next.cut)
                {
                    points.assign(g.type.size(),Row{});
                    prev=next;
                }
                if (cache->rows.empty())
                    fine_rhs(basis,cv.raw_basis(true),g,a,n,rank,size,b,nullptr,&points,back,force);
                else
                {
                    const double begin = MPI_Wtime();
                    const long long written = writes();
                    size_t available = 0;
                    size_t total = 0;
                    if (cudaMemGetInfo(&available, &total) != cudaSuccess)
                        throw std::runtime_error("RI-RS sampling memory");
                    const int batches = sample_batch_count(cache->rows.size(), g.ao.back(), g.aux.back(), available);
                    const int phase = force ? 2 : int(back);
                    std::printf("ROW_PLAN,%d,%d,%zu,%d,%zu\n", rank, phase, cache->rows.size(), batches, available);
                    double seconds = 0.;
                    sample_in_batches(a, cache->rows, b, batches,
                        [&](const Row& input, const std::vector<int>& rows, Row& output) {
                            const double tick = MPI_Wtime();
                            fine_rhs_rows(basis, cv.raw_basis(true), g, input, rows.size(), n, rows,
                                          rank, output, &points, back, force);
                            seconds += MPI_Wtime() - tick;
                        });
                    const double elapsed = MPI_Wtime() - begin;
                    std::printf("ROW_BATCH,%d,%d,%d,%zu,%.9g,%.9g,%lld\n", rank, phase, batches,
                                cache->rows.size(), seconds, elapsed - seconds, writes() - written);
                }
            };
        }
        else cache->kernel=raw_kernel(cv,cell,basis,g,gpu,x,n,first,cols,rank,size,comm);
        cache->comm=comm;
        cache->ao=g.ao;
        if(!cache->integrate)
        {
            cache->local.resize(cols*m);
            for(int j=0;j<m;++j)
                for(int i=0;i<cols;++i) cache->local[j+i*m]=x[first+i+n*j];
        }
        cache->x=std::move(x);
        double elapsed=barrier(comm)-start;
        std::printf("RAWBUILD rank=%d seconds=%.6f bytes=%lld\n",rank,elapsed,writes()-io);
        return;
    }
    int minpts=n,maxpts=0;
    {
    SphereFit solver;
    for (int a=0;a<nat;++a)
    {
        Point center=cell.lat0*cell.atoms[g.type[a]].tau[cell.iat2ia[a]];
        auto& t=tile[a];
        for (int i=0;i<n;++i)
        {
            if (in_sphere(pts[i]-center,periods,13.))
                t.index.push_back(i);
        }
        if (a%size!=rank) continue;
        std::vector<Image> sphere;
        for (size_t j=0;j<g.images.size();++j)
            if ((g.centers[j]-center).norm()<=2*cutoff) sphere.push_back(g.images[j]);
        const int p=g.naux(a),w=g.width(a),r=t.index.size();
        minpts=std::min(minpts,r);
        maxpts=std::max(maxpts,r);
        Row folded(size_t(w)*m*p);
        stream(cv,cell,a,sphere,[&](Image b){return g.ao[b.first];},
               [&](int,int ni,int j,int nj,const double* c,int nq) {
            if (nq!=p || ni!=w) throw std::runtime_error("RI dimension mismatch");
            for (int q=0;q<p;++q)
                for (int i=0;i<ni;++i)
                    for (int k=0;k<nj;++k) folded[j+k+m*(i+w*q)]+=2* *c++;
        });
        Row phi(size_t(r)*m);
        for (int j=0;j<m;++j)
            for (int i=0;i<r;++i) phi[i+j*r]=x[t.index[i]+j*n];
        Row rhs=project(gpu,phi,folded,r,m,g.ao[a],w,p);
        if(cache && cache->dunlap) t.folded=std::move(folded);
        Row gram=gpu.multiply(r,r,m,phi,phi,true);
        std::vector<int> local_index(r);
        std::iota(local_index.begin(),local_index.end(),0);
        t.z=solver.solve(gram,rhs,local_index,r,p,lambda);
    }
    }
    for (int a=0;a<nat;++a)
    {
        auto& t=tile[a];
        t.z.resize(t.index.size()*g.naux(a));
        MPI_Bcast(t.z.data(),t.z.size(),MPI_DOUBLE,a%size,comm);
    }
    const double fitted=barrier(comm);
    for (int a=rank;a<nat;a+=size)
    {
        const int p=g.naux(a);
        auto& vz=tile[a].vz;
        vz.resize(size_t(p)*n);
        std::vector<Row> v(nat);
        for (int b=0;b<nat;++b) v[b].resize(p*g.naux(b));
        auto vs=cv.cal_Vs(cell,{a},g.images,{{"writable_Vws",false}});
        for (const auto& entry:vs[a])
        {
            int b=entry.first.first;
            for (int q=0;q<g.naux(b);++q)
                for (int i=0;i<p;++i) v[b][i+p*q]+=entry.second(i,q);
        }
        for (int b=0;b<nat;++b)
        {
            const auto& t=tile[b];
            Row part=gpu.multiply(p,t.index.size(),g.naux(b),v[b],t.z,true);
            for (size_t j=0;j<t.index.size();++j)
                for (int i=0;i<p;++i) vz[i+p*t.index[j]]+=part[i+p*j];
        }
    }
    const double projected=barrier(comm);
    const int begin=n*rank/size,width=n*(rank+1)/size-begin;
    Row kernel(size_t(n)*width);
    for (int owner=0;owner<size;++owner)
    {
        const int first=n*owner/size,end=n*(owner+1)/size;
        for (int j=first;j<end;j+=1024)
        {
            int cols=std::min(1024,end-j);
            Row slab(size_t(n)*cols);
            for (int a=rank;a<nat;a+=size)
            {
                const auto& t=tile[a];
                const int r=t.index.size(),p=g.naux(a);
                Row slice(t.vz.begin()+j*p,t.vz.begin()+(j+cols)*p);
                Row block=gpu.multiply(r,cols,p,t.z,slice);
                for (int l=0;l<cols;++l)
                    for (int i=0;i<r;++i) slab[t.index[i]+n*l]+=block[i+r*l];
            }
            MPI_Reduce(slab.data(),owner==rank?kernel.data()+n*(j-first):nullptr,
                       slab.size(),MPI_DOUBLE,MPI_SUM,owner,comm);
        }
    }
    if (!cache) tile.clear();
    Row local(size_t(width)*m);
    for (int i=0;i<width;++i)
        for (int j=0;j<m;++j) local[j+i*m]=x[begin+i+j*n];
    const double built=barrier(comm);
    const auto construction_io=writes();
    if (cache)
    {
        cache->comm=comm;
        cache->ao=g.ao;
        cache->offsets=std::move(offsets);
        cache->points=std::move(pts);
        cache->tiles=std::move(tile);
        cache->kernel=std::move(kernel);
        cache->local=std::move(local);
        cache->x=std::move(x);
        cache->differentiated=false;
        cache->densities.clear();
        std::printf("POLARON build rank=%d atoms=%d grid=%d support=%d,%d seconds=%.6f bytes=%lld reuse=%d pci=%s\n",
                    rank,owned,n,minpts,maxpts,built-start,construction_io-io,int(reuse),pci);
        return;
    }
    double seconds[3],energy[3],asymmetry=0;
    for (int step=0;step<3;++step)
    {
        const double before=barrier(comm);
        Row d(size_t(m)*m);
        for (const auto& left:density)
            for (const auto& right:left.second)
            {
                int a=left.first,b=right.first.first;
                for (int i=0;i<g.width(a);++i)
                    for (int j=0;j<g.width(b);++j)
                        d[g.ao[a]+i+m*(g.ao[b]+j)]+=right.second(i,j);
            }
        MPI_Allreduce(MPI_IN_PLACE,d.data(),d.size(),MPI_DOUBLE,MPI_SUM,comm);
        Row h=exchange(gpu,x,local,kernel,d,m,n,width);
        MPI_Allreduce(MPI_IN_PLACE,h.data(),h.size(),MPI_DOUBLE,MPI_SUM,comm);
        for (double& e:h) e*=-2;
        energy[step]=std::inner_product(h.begin(),h.end(),d.begin(),0.);
        seconds[step]=barrier(comm)-before;
        for (int i=0;i<m;++i)
            for (int j=0;j<i;++j) asymmetry=std::max(asymmetry,std::abs(h[i+j*m]-h[j+i*m]));
    }
    const auto finish_io=writes();
    std::printf("RIRS135 rank=%d pci=%s atoms=%d columns=%d:%d min=%d max=%d build_bytes=%lld steps_bytes=%lld\n",
                rank,pci,owned,begin,begin+width,minpts,maxpts,construction_io-io,finish_io-construction_io);
    if (!rank)
    {
        std::printf("RIRS135 ao=%d points=%d grid=%.6f fit=%.6f vz=%.6f assemble=%.6f total=%.6f asym=%.9g\n",
                    m,n,gridded-start,fitted-gridded,projected-fitted,built-projected,built-start,asymmetry);
        for (int i=0;i<3;++i)
            std::printf("RIRS135 step=%d seconds=%.6f raw_Ry=%.15g\n",i+1,seconds[i],energy[i]);
    }
    std::fflush(stdout);
}
} // namespace rirs
