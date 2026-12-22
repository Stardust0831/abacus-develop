#pragma once
#include "raw_kernel.h"
namespace rirs
{
// Ideal BTO40 has eight translational copies of each of five sites.
template<class CV,class Cell,class Basis,class Index>
void periodic_probe(CV& cv,const Cell& cell,const Basis& ao,const Index& ia,const Index& ip,
                    Matrix_Orbs21& plain,Matrix_Orbs21& screened)
{
    Geometry g(cell,cv,60.);
    const auto& ab=cv.raw_basis(false);
    const auto& cc=cv.raw_basis(true);
    Points sites;
    for(int a:{0,8,16,24,32})
        sites.push_back(cell.lat0*cell.atoms[g.type[a]].tau[cell.iat2ia[a]]);
    for(auto& c:sites)
        for(double* x:{&c.x,&c.y,&c.z}) *x=std::remainder(*x,cell.lat0);
    for(int level=std::getenv("RIRS_FINE")?5:0;level<6;++level)
    {
        const int nr[]={40,40,80,128,192,256},na[]={302,302,590,1202,2030,3470};
        const double radius=level?10:7;
        ModuleBase::Lebedev_laikov_grid leb(na[level]);
        leb.generate_grid_points();
        Row sum(154+3*512);
        GPU gpu;
        const int dim=g.aux.back();
        const bool check_v=std::getenv("RIRS_VCHECK");
        const bool check_metric=check_v || std::getenv("RIRS_CELL_M");
        Row gram(check_metric?dim*dim:0);
        if(check_v) fine_rhs(ab,cc,g,{},0,0,1,gram);
        Row full[3];
        for(int t=0;t<3;++t)
        {
            int p=ip[t].count_size, pairs=ia[t].count_size*ia[t==2?1:2].count_size;
            full[t].resize(p*(p+2*pairs));
        }
        for(Point origin:sites)
        {
            if(check_v) break;
            Points neighbors{origin};
            for(auto c:g.centers)
                if((c-origin).norm()>1e-8 && (c-origin).norm()<2*radius+5)
                    neighbors.push_back(c);
            if(check_metric)
            {
                std::vector<int> images;
                for(int i=0;i<int(g.centers.size());++i)
                    if((g.centers[i]-origin).norm()<radius+10) images.push_back(i);
                for(int j=0;j<nr[level];j+=8)
                {
                    Points pts;
                    Row scale;
                    for(int l=j;l<std::min(j+8,nr[level]);++l)
                    {
                        double u=(l+.5)/nr[level],r=radius*.5*(1-std::cos(M_PI*u));
                        double dr=radius*.5*M_PI*std::sin(M_PI*u)/nr[level];
                        for(int k=0;k<na[level];++k)
                        {
                            Point q=origin+r*leb.get_grid_coor()[k];
                            double w=partition(q,neighbors)*dr*r*r*leb.get_weight()[k];
                            if(w>0) {pts.push_back(q);scale.push_back(std::sqrt(w));}
                        }
                    }
                    if(pts.empty()) continue;
                    Row values(dim*pts.size());
                    #pragma omp parallel for schedule(dynamic)
                    for(int k=0;k<int(pts.size());++k)
                    {
                        double* out=values.data()+dim*k;
                        for(int i:images)
                        {
                            Point d=pts[k]-g.centers[i];
                            int b=g.images[i].first;
                            if(d.norm2()<100) evaluate(ab[g.type[b]],d,out+g.aux[b],1);
                        }
                        for(int i=0;i<dim;++i) out[i]*=scale[k];
                    }
                    auto part=gpu.multiply(dim,dim,pts.size(),values,values,true);
                    for(size_t i=0;i<part.size();++i) gram[i]+=part[i];
                }
                continue;
            }
            #pragma omp parallel
            {
                Row local(sum.size());
                Row x(512),y(512),f(512),h(512);
                Row lhs[3],rhs[3];
                auto flush=[&](int t){
                    int p=ip[t].count_size, pairs=ia[t].count_size*ia[t==2?1:2].count_size;
                    int n=rhs[t].size()/p;
                    if(!n) return;
                    #pragma omp critical
                    {
                        auto block=gpu.multiply(p+2*pairs,p,n,lhs[t],rhs[t],true);
                        for(size_t z=0;z<block.size();++z) full[t][z]+=block[z];
                    }
                    lhs[t].clear();
                    rhs[t].clear();
                };
                #pragma omp for schedule(dynamic)
                for(int j=0;j<nr[level];++j)
                {
                    double u=(j+.5)/nr[level],r=radius*u,dr=radius/nr[level];
                    if(level>=2)
                    {
                        r=radius*.5*(1-std::cos(M_PI*u));
                        dr*=.5*M_PI*std::sin(M_PI*u);
                    }
                    for(int k=0;k<na[level];++k)
                    {
                        Point q=origin+r*leb.get_grid_coor()[k];
                        double w=partition(q,neighbors)*dr*r*r*leb.get_weight()[k];
                        if(w==0) continue;
                        local[0]+=8*w;
                        for(int t=0;t<3;++t)
                        {
                            int b=t==2?1:2;
                            Point delta=sites[b]-sites[t];
                            for(int i=-3;i<=3;++i)
                                for(int l=-3;l<=3;++l)
                                    for(int m=-3;m<=3;++m)
                                    {
                                        Point d=q-sites[t]+cell.lat0*Point(i,l,m);
                                        if(d.norm2()>=100) continue;
                                        auto sample=[&](const auto& basis,int type,Point pos,Row& out){
                                            std::fill(out.begin(),out.end(),0.);
                                            evaluate(basis[type],pos,out.data(),1);
                                        };
                                        sample(ab,t,d,f);
                                        int high=ip[t].count_size-1,tail=145+3*t;
                                        local[tail]+=w*f[high]*f[high];
                                        for(int z=0;z<=high;++z) local[154+512*t+z]+=w*f[z]*f[z];
                                        int start=1+t*48;
                                        for(int z=0;z<16;++z) local[start+z]+=w*f[z/4]*f[z%4];
                                        if(std::getenv("RIRS_ALL"))
                                        {
                                            int p=high+1,ni=ia[t].count_size,nj=ia[b].count_size;
                                            bool inside=(d-delta).norm2()<100;
                                            if(inside)
                                            {
                                                sample(ao,t,d,x);
                                                sample(ao,b,d-delta,y);
                                                sample(cc,t,d,h);
                                            }
                                            // Two products share the auxiliary columns. Screened
                                            // functions need their own columns, accumulated below.
                                            for(int z=0;z<p;++z)
                                            {
                                                lhs[t].push_back(w*f[z]);
                                                rhs[t].push_back(f[z]);
                                            }
                                            for(int i=0;i<ni;++i)
                                                for(int j=0;j<nj;++j)
                                                    lhs[t].push_back(inside?w*x[i]*y[j]:0.);
                                            lhs[t].insert(lhs[t].end(),ni*nj,0.);
                                            if(inside)
                                            {
                                                rhs[t].insert(rhs[t].end(),h.begin(),h.begin()+p);
                                                lhs[t].insert(lhs[t].end(),p+ni*nj,0.);
                                                for(int i=0;i<ni;++i)
                                                    for(int j=0;j<nj;++j)
                                                        lhs[t].push_back(w*x[i]*y[j]);
                                            }
                                            if(rhs[t].size()>=2048*p) flush(t);
                                            continue;
                                        }
                                        if((d-delta).norm2()>=100) continue;
                                        sample(ao,t,d,x);
                                        sample(ao,b,d-delta,y);
                                        sample(cc,t,d,h);
                                        double xy=w*x[ia[t].count_size-1]*y[ia[b].count_size-1];
                                        local[tail+1]+=xy*f[high];
                                        local[tail+2]+=xy*h[high];
                                        for(int z=0;z<16;++z)
                                        {
                                            double a=w*x[z/4]*y[z%4];
                                            local[start+16+z]+=a*f[0];
                                            local[start+32+z]+=a*h[0];
                                        }
                                    }
                        }
                    }
                }
                for(int t=0;t<3;++t) flush(t);
                #pragma omp critical
                for(size_t i=0;i<sum.size();++i) sum[i]+=local[i];
            }
        }
        if(check_metric)
        {
            Row metric(dim*dim);
            auto center=[&](int a){return cell.lat0*cell.atoms[g.type[a]].tau[cell.iat2ia[a]];};
            for(int shift=0;shift<8;++shift)
            {
                std::vector<int> perm(dim,-1);
                for(int a=0;a<cell.nat;++a)
                    for(int b=0;b<cell.nat;++b) if(g.type[a]==g.type[b])
                    {
                        Point d=center(a)-center(b)+center(shift)-center(0);
                        for(double* x:{&d.x,&d.y,&d.z}) *x=std::remainder(*x,2*cell.lat0);
                        if(d.norm()<1e-7)
                            for(int i=0;i<g.naux(a);++i) perm[g.aux[a]+i]=g.aux[b]+i;
                    }
                if(std::find(perm.begin(),perm.end(),-1)!=perm.end())
                    throw std::runtime_error("expected ideal BTO40 translations");
                for(int j=0;j<dim;++j)
                    for(int i=0;i<dim;++i) metric[i+j*dim]+=gram[perm[i]+dim*perm[j]];
            }
            if(check_v)
            {
                auto reference=fourier(cv,cell,0,1,true);
                for(size_t i=0;i<metric.size();++i) metric[i]-=reference[i];
            }
            else for(int a=0;a<cell.nat;++a)
                for(int k=0;k<int(g.images.size());++k)
                {
                    Point d=g.centers[k]-center(a);
                    if(d.norm2()>=400) continue;
                    int b=g.images[k].first;
                    auto block=cv.raw_metric(g.type[a],g.type[b],d*(1./cell.lat0));
                    for(int i=0;i<g.naux(a);++i)
                        for(int j=0;j<g.naux(b);++j)
                            metric[g.aux[a]+i+dim*(g.aux[b]+j)]-=block(i,j);
                }
            for(int t=0;t<3;++t)
            {
                double peak=0;
                int bad=0;
                for(int a=0;a<cell.nat;++a) if(g.type[a]==t)
                    for(int i=g.aux[a];i<g.aux[a+1];++i)
                        for(int j=0;j<dim;++j)
                        {
                            double e=std::abs(metric[i+dim*j]);
                            if(!std::isfinite(e)) throw std::runtime_error("invalid metric");
                            peak=std::max(peak,e);
                            if(e>=1e-6) ++bad;
                        }
                std::printf("%s,%d,%d,%.12g\n",check_v?"CELL_V":"CELL_M",t,bad,peak);
            }
            return;
        }
        for(int t=0;t<3;++t)
        {
            int b=t==2?1:2;
            Point delta=(sites[b]-sites[t])*(1./cell.lat0);
            auto ref=[&](Matrix_Orbs21& table){
                return table.cal_overlap_matrix<double>(t,b,{0,0,0},delta,ip,ia,ia,Matrix_Orbs21::Matrix_Order::A1A2B);
            };
            auto a=ref(plain),c=ref(screened),s=cv.raw_metric(t,t,{0,0,0});
            if(std::getenv("RIRS_ALL"))
            {
                int p=ip[t].count_size,ni=ia[t].count_size,nj=ia[b].count_size;
                for(int mode=0;mode<3;++mode)
                {
                    int count=mode?ni*nj:p,imax=-1,jmax=-1,bad=0;
                    double peak=-1;
                    for(int i=0;i<p;++i)
                        for(int j=0;j<count;++j)
                        {
                            int offset=mode?p+(mode-1)*count:0;
                            double target=mode?(mode==1?a:c)(i,j/nj,j%nj):s(i,j);
                            double e=std::abs(full[t][i*(p+2*ni*nj)+offset+j]-target);
                            if(!std::isfinite(e)) throw std::runtime_error("nonfinite grid integral");
                            if(e>=1e-6) ++bad;
                            if(e>peak) { peak=e; imax=i; jmax=j; }
                        }
                    std::printf("ALL,%d,%d,%d,%d,%d,%d,%.12g\n",t,mode,p*count,bad,imax,jmax,peak);
                }
                continue;
            }
            int high=ip[t].count_size-1,tail=145+3*t,i=ia[t].count_size-1,k=ia[b].count_size-1;
            for(int z=0;z<=high;++z)
                std::printf("DIAG,%d,%d,%d,%.12g\n",level,t,z,sum[154+512*t+z]-s(z,z));
            std::printf("GRID,%d,%d,%d,%d,16,%.12g,%.12g,%.12g,%.12g\n",level,nr[level],na[level],t,
                        sum[0]-cell.omega,sum[tail]-s(high,high),
                        sum[tail+1]-a(high,i,k),sum[tail+2]-c(high,i,k));
            for(int z=0;z<16;++z)
            {
                int start=1+t*48+z;
                std::printf("GRID,%d,%d,%d,%d,%d,%.12g,%.12g,%.12g,%.12g\n",level,nr[level],na[level],t,z,
                            sum[0]-cell.omega,sum[start]-s(z/4,z%4),
                            sum[start+16]-a(0,z/4,z%4),sum[start+32]-c(0,z/4,z%4));
            }
        }
        std::fflush(stdout);
    }
}
}
