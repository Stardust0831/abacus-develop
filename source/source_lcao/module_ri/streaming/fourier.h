#pragma once
#include "raw_kernel.h"
#include "source_base/math_sphbes.h"
#include "source_base/ylm.h"
namespace rirs
{
inline double error(const Row& a,const Row& b)
{
    double d=0;
    for(size_t i=0;i<a.size();++i) d=std::max(d,std::abs(a[i]-b[i]));
    return d;
}

template<class CV,class Cell>
Row fourier(CV& cv,const Cell& cell,int rank,int size,bool production,const Row* adjoint,Row* strain)
{
    GPU gpu;
    Geometry g(cell,cv,60);
    const int p=g.aux.back();
    Row gradient(3*cell.nat);
    const auto dual=cell.latvec.Inverse().Transpose();
    const double step=2*M_PI/std::cbrt(cell.omega),omega=.11;
    const double range=1/(4*omega*omega);
    ModuleBase::Ylm::set_coefficients();
    const auto& basis=cv.raw_basis(false);
    for(int t=0;t<3;++t)
    {
        const auto& orb=cv.raw_basis(true)[t][0][0];
        std::printf("BOUNDARY,%d,%.12g,%.12g,%.12g\n",t,orb.getRcut(),
                    orb.getPsi(orb.getNr()-1),orb.getRcut()+10.);
    }
    const size_t count=size_t(p)*p;
    Row old(production?0:count),ref(old.size()),M(old.size()),V(adjoint?0:count);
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
    // Fixed integer sphere, calibrated at the undeformed BTO lattice.
    const int production_limit=int(std::lround(34*std::cbrt(cell.nat/5.)));
    const std::vector<int> limits=production?std::vector<int>{production_limit}:std::getenv("RIRS_HIGH_G")
        ?std::vector<int>{80,100,120}:std::vector<int>{16,24,32,40,52,68,80};
    for(int limit:limits)
    {
        constexpr double spacing=.003;
        double qmax=0;
        std::vector<int> index;
        Points dirs;
        for(int i=0;i<=limit;++i)
            for(int j=-limit;j<=limit;++j)
                for(int k=-limit;k<=limit;++k)
                {
                    int s=i*i+j*j+k*k;
                    if(s<=prev || s>limit*limit || (!i && (j<0 || (!j && k<0)))) continue;
                    dirs.push_back((Point(i,j,k)*dual)*(2*M_PI/cell.lat0));
                    qmax=std::max(qmax,dirs.back().norm());
                    index.push_back(s);
                }
        std::vector<Row> radial(int(qmax/spacing)+3);
        if(!rank) std::printf("RECIPROCAL,%d,%zu,%.12g,%.12g\n",limit,dirs.size(),qmax,cell.omega);
        #pragma omp parallel for schedule(dynamic)
        for(int s=0;s<int(radial.size());++s)
        {
            for(const auto& type:basis)
                for(int l=0;l<int(type.size());++l)
                    for(const auto& f:type[l])
                    {
                        double sum=0,slope=0;
                        for(int j=0;j<f.getNr();++j)
                        {
                            double r=f.getRadial(j);
                            int weight=(j==0 || j==f.getNr()-1)?1:(j%2?4:2);
                            double w=weight*f.getRab(j)*r*r*f.getPsi(j);
                            sum+=w*ModuleBase::Sphbes::sphbesj(l,spacing*s*r);
                            slope+=w*r*ModuleBase::Sphbes::dsphbesj(l,spacing*s*r);
                        }
                        radial[s].push_back(4*M_PI*sum/3);
                        radial[s].push_back(4*M_PI*slope/3);
                    }
        }
        Row before,mbefore;
        if(!production) {before=V;mbefore=M;}
        bool first=true;
        if(adjoint) gpu.load_left(*adjoint);
        for(int start=2048*rank;start<int(dirs.size());start+=2048*size)
        {
            int n=std::min(2048,int(dirs.size())-start);
            Row chi(p*2*n);
            std::vector<Point> dq(strain?chi.size():0);
            int lmax=0;
            for(const auto& type:basis) lmax=std::max(lmax,int(type.size())-1);
            #pragma omp parallel for
            for(int k=0;k<n;++k)
            {
                Point d=dirs[start+k];
                int s=index[start+k];
                double norm=d.norm();
                Point unit=s?d*(1./norm):Point(0,0,1);
                double y[121],gy[363];
                ModuleBase::Ylm::grad_rl_sph_harm(lmax,unit.x,unit.y,unit.z,y,gy);
                const double scale=std::sqrt((s?2.:1.)/cell.omega);
                const int bin=int(norm/spacing);
                const double v=norm/spacing-bin;
                const Row& lo=radial[bin];
                const Row& hi=radial[bin+1];
                Row values(lo.size());
                for(size_t j=0;j<lo.size();j+=2)
                {
                    values[j]=scale*((1-v)*(1-v)*((1+2*v)*lo[j]+spacing*v*lo[j+1])
                                     +v*v*((3-2*v)*hi[j]+spacing*(v-1)*hi[j+1]));
                    values[j+1]=scale*(6*v*(1-v)*(hi[j]-lo[j])/spacing+
                                           (1-v)*(1-3*v)*lo[j+1]+v*(3*v-2)*hi[j+1]);
                }
                int f=0;
                for(int t=0;t<int(basis.size());++t)
                {
                    for(int a=0;a<cell.nat;++a) if(g.type[a]==t)
                    {
                        int r=f,b=g.aux[a];
                        double phase=-(d*centers[a]);
                        for(int l=0;l<int(basis[t].size());++l)
                        {
                            double angle=phase-M_PI*l/2;
                            double c=std::cos(angle),sn=std::sin(angle);
                            for(const auto& orbital:basis[t][l])
                            {
                                double u=values[2*r],du=values[2*r+1];
                                ++r;
                                for(int m=0;m<=2*l;++m,++b)
                                {
                                    int lm=l*l+m,pos=b+2*p*k;
                                    double z=u*y[lm];
                                    chi[pos]=z*c;
                                    chi[pos+p]=z*sn;
                                    if(strain && s)
                                    {
                                        Point dy(gy[3*lm],gy[3*lm+1],gy[3*lm+2]);
                                        auto dz=du*y[lm]*unit+(u/norm)*(dy-l*y[lm]*unit);
                                        dq[pos]=dz*c;
                                        dq[pos+p]=dz*sn;
                                    }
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
                double q=dirs[start+k].norm2();
                double weight=std::sqrt(q?(-4*M_PI*std::expm1(-q/(4*omega*omega))/q):M_PI/(omega*omega));
                for(int i=0;i<2*p;++i) chi[i+2*p*k]*=weight;
                if(strain)
                {
                    const double logk=q?(range*std::exp(-range*q)/(-std::expm1(-range*q))-1/q):0.;
                    for(int j=2*p*k;j<2*p*(k+1);++j)
                        dq[j]=weight*dq[j]+(chi[j]*logk)*dirs[start+k];
                }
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
                        change+=2*phase*dirs[start+k];
                    }
                    gradient[3*a]+=change.x;
                    gradient[3*a+1]+=change.y;
                    gradient[3*a+2]+=change.z;
                }
                if(strain)
                {
                    // At fixed fractional positions d(q.R)=0. The remaining
                    // response comes from q -> F^-T q and Omega -> det(F) Omega.
                    #pragma omp parallel
                    {
                        double response[9]={};
                        #pragma omp for
                        for(int k=0;k<n;++k)
                        {
                            Point change;
                            double volume=0;
                            for(int j=2*p*k;j<2*p*(k+1);++j)
                            {
                                change+=back[j]*dq[j];
                                volume+=back[j]*chi[j];
                            }
                            for(int i=0;i<3;++i) for(int j=0;j<3;++j)
                                response[3*i+j]-=2*dirs[start+k][i]*change[j]+(i==j?volume:0.);
                        }
                        #pragma omp critical
                        for(int i=0;i<9;++i) (*strain)[i]+=response[i];
                    }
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
