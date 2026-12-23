#pragma once
#include "raw_kernel.h"
#include "source_base/math_sphbes.h"
#ifdef __CUBLASMP
#include "fourier_blocks.h"
#endif
namespace rirs
{
inline double error(const Row& a,const Row& b)
{
    double d=0;
    for(size_t i=0;i<a.size();++i) d=std::max(d,std::abs(a[i]-b[i]));
    return d;
}

template<class CV,class Cell>
Row fourier(CV& cv,const Cell& cell,int rank,int size,bool production,const Row* adjoint)
{
    GPU gpu;
    Geometry g(cell,cv,60);
    const int p=g.aux.back();
    Row gradient(3*cell.nat);
    const auto& lattice=cell.latvec;
    // Express all three reciprocal axes in units of the common step.
    // For 4 x 5 x 5 BTO, (5i,4j,4k) shares exactly the original cutoff.
    int sx = 1;
    int sy = 1;
    int sz = 1;
    if (lattice.e11 != lattice.e22 || lattice.e11 != lattice.e33)
    {
        if (lattice.e11 != 4 || lattice.e22 != 5 || lattice.e33 != 5)
            throw std::invalid_argument("expected cubic or 4 x 5 x 5 BTO");
        sx = 5;
        sy = 4;
        sz = 4;
    }
    const double side=lattice.e11*cell.lat0*sx;
    const double step=2*M_PI/side,omega=.11;
    const auto& basis=cv.raw_basis(false);
    for(int t=0;t<3;++t)
    {
        const auto& orb=cv.raw_basis(true)[t][0][0];
        std::printf("BOUNDARY,%d,%.12g,%.12g,%.12g\n",t,orb.getRcut(),
                    orb.getPsi(orb.getNr()-1),orb.getRcut()+10.);
    }
    const size_t count=size_t(p)*p;
    const bool blocked = production && std::getenv("RIRS_DISTRIBUTED");
    Row old(production?0:count),ref(old.size()),M(old.size()),V(adjoint || blocked ? 0 : count);
    Points centers;
    for(int a=0;a<cell.nat;++a)
    {
        Point c=cell.lat0*cell.atoms[g.type[a]].tau[cell.iat2ia[a]];
        centers.push_back(c);
        if(production) continue;
        auto blocks=cv.cal_Vs(cell,{a},g.images,{{"writable_Vws",false}});
        for(auto& e:blocks[a])
        {
            int b=e.first.first;
            for(int i=0;i<g.naux(a);++i)
                for(int j=0;j<g.naux(b);++j)
                    old[g.aux[a]+i+p*(g.aux[b]+j)]+=std::real(e.second(i,j));
        }
        for(size_t k=0;k<g.images.size();++k)
        {
            Point r=g.centers[k]-c;
            if(r.norm()>=20) continue;
            int b=g.images[k].first;
            auto block=cv.raw_metric(g.type[a],g.type[b],r*(1./cell.lat0));
            for(int i=0;i<g.naux(a);++i)
                for(int j=0;j<g.naux(b);++j)
                    ref[g.aux[a]+i+p*(g.aux[b]+j)]+=block(i,j);
        }
    }
    double asym=0;
    if(!production)
    {
        for(int i=0;i<p;++i)
            for(int j=0;j<p;++j) asym=std::max(asym,std::abs(old[i+p*j]-old[j+p*i]));
        std::printf("CHECK asym=%.12g volume=%.12g\n",asym,cell.omega);
        inverse_metric(gpu,old,p,"old",0);
    }
    int prev=-1;
    const int production_limit=int(std::ceil(68*side/15.1-1e-10));
    const std::vector<int> limits=production?std::vector<int>{production_limit}:std::getenv("RIRS_HIGH_G")
        ?std::vector<int>{80,100,120}:std::vector<int>{16,24,32,40,52,68,80};
    for(int limit:limits)
    {
        std::vector<Row> radial(limit*limit+1);
        std::vector<unsigned char> present(radial.size());
        int owned = 0;
        std::vector<int> index;
        Points dirs;
        for(int i=0;i<=limit;i+=sx)
            for(int j=-(limit/sy)*sy;j<=limit;j+=sy)
                for(int k=-(limit/sz)*sz;k<=limit;k+=sz)
                {
                    int s=i*i+j*j+k*k;
                    if(s<=prev || s>limit*limit || (!i && (j<0 || (!j && k<0)))) continue;
                    dirs.emplace_back(i,j,k);
                    index.push_back(s);
                    present[s] = 1;
                }
        if (blocked)
        {
            for (unsigned char& in_sphere : present)
            {
                if (in_sphere) in_sphere = 1 + (owned++ % size);
            }
        }
        #pragma omp parallel for schedule(dynamic)
        for(int s=prev+1;s<=limit*limit;++s)
        {
            if (!present[s] || (blocked && present[s] != rank + 1)) continue;
            for(const auto& type:basis)
                for(int l=0;l<int(type.size());++l)
                    for(const auto& f:type[l])
                    {
                        double sum=0;
                        for(int j=0;j<f.getNr();++j)
                        {
                            double r=f.getRadial(j);
                            int weight=(j==0 || j==f.getNr()-1)?1:(j%2?4:2);
                            sum+=weight*f.getRab(j)*r*r*f.getPsi(j)*
                                 ModuleBase::Sphbes::sphbesj(l,step*std::sqrt(s)*r);
                        }
                        radial[s].push_back(4*M_PI*sum/3);
                    }
        }
        if (blocked)
        {
#ifdef __CUBLASMP
            for (unsigned char& owner : present)
            {
                if (owner) owner = 1;
            }
            distributed::share_radial(radial, present);
            return distributed::fourier_blocks(basis, g, centers, dirs, index, radial, step, omega,
                                                cell.omega, rank, size, adjoint, sx, sy, sz);
#else
            throw std::invalid_argument("RIRS_DISTRIBUTED requires cuBLASMp");
#endif
        }
        Row before,mbefore;
        if(!production) {before=V;mbefore=M;}
        bool first=true;
        if(adjoint) gpu.load_left(*adjoint);
        for(int start=2048*rank;start<int(dirs.size());start+=2048*size)
        {
            int n=std::min(2048,int(dirs.size())-start);
            Row chi(p*2*n);
            #pragma omp parallel for
            for(int k=0;k<n;++k)
            {
                Point d=dirs[start+k];
                int s=index[start+k];
                ModuleBase::matrix y(121,1);
                Point unit=s?d:Point(0,0,1);
                ModuleBase::YlmReal::Ylm_Real(121,1,&unit,y);
                int f=0;
                for(int t=0;t<int(basis.size());++t)
                {
                    for(int a=0;a<cell.nat;++a) if(g.type[a]==t)
                    {
                        int r=f,b=g.aux[a];
                        double phase=-step*(d*centers[a]);
                        for(int l=0;l<int(basis[t].size());++l)
                        {
                            double angle=phase-M_PI*l/2;
                            double c=std::cos(angle),sn=std::sin(angle);
                            for(const auto& orbital:basis[t][l])
                            {
                                double u=radial[s][r++]*std::sqrt((s?2.:1.)/cell.omega);
                                for(int m=0;m<=2*l;++m,++b)
                                {
                                    double z=u*y(l*l+m,0);
                                    chi[b+2*p*k]=z*c;
                                    chi[b+2*p*k+p]=z*sn;
                                }
                            }
                        }
                    }
                    for(const auto& shell:basis[t]) f+=shell.size();
                }
            }
            Row part;
            if(!production)
            {
                part=gpu.multiply(p,p,2*n,chi,chi,true);
                for(size_t i=0;i<M.size();++i) M[i]+=part[i];
            }
            for(int k=0;k<n;++k)
            {
                double q=step*step*index[start+k];
                double weight=std::sqrt(q?(-4*M_PI*std::expm1(-q/(4*omega*omega))/q):M_PI/(omega*omega));
                for(int i=0;i<2*p;++i) chi[i+2*p*k]*=weight;
            }
            if(adjoint)
            {
                auto back=gpu.apply_left(p,2*n,chi);
                #pragma omp parallel for
                for(int a=0;a<cell.nat;++a)
                {
                    Point change;
                    for(int k=0;k<n;++k)
                    {
                        double phase=0;
                        for(int i=g.aux[a];i<g.aux[a+1];++i)
                        {
                            int j=i+2*p*k;
                            phase+=back[j]*chi[j+p]-back[j+p]*chi[j];
                        }
                        change+=2*step*phase*dirs[start+k];
                    }
                    gradient[3*a]+=change.x;
                    gradient[3*a+1]+=change.y;
                    gradient[3*a+2]+=change.z;
                }
            }
            else if(production)
            {
                gpu.accumulate_outer(p,2*n,chi,first);
                first=false;
            }
            else
            {
                part=gpu.multiply(p,p,2*n,chi,chi,true);
                for(size_t i=0;i<V.size();++i) V[i]+=part[i];
            }
        }
        if(adjoint) return gradient;
        if(production)
        {
            if(!first) gpu.download(V);
            return V;
        }
        std::printf("FOURIER,%d,%.12g,%.12g,%.12g,%.12g,%.12g\n",limit,step*limit,error(M,ref),error(V,before),error(V,old),error(M,mbefore));
        inverse_metric(gpu,M,p,"M",0);
        inverse_metric(gpu,V,p,"V",0);
        std::fflush(stdout);
        prev=limit*limit;
    }
    return V;
}
}
