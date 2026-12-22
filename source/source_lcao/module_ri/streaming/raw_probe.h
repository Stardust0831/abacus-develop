#pragma once
#include "sample.h"
#include <cstdio>
namespace rirs
{
// Compact Becke switch. Images beyond the switch plateau contribute zero.
inline double becke(Point q,const Points& centers,int owner)
{
    double den=0,num=0;
    for(size_t a=0;a<centers.size();++a)
    {
        double w=1;
        for(size_t b=0;b<centers.size();++b) if(a!=b)
        {
            double u=((q-centers[a]).norm()-(q-centers[b]).norm())/
                     (.64*(centers[a]-centers[b]).norm());
            u=std::max(-1.,std::min(1.,u));
            for(int i=0;i<3;++i) u*=1.5-.5*u*u;
            w*=.5*(1-u);
        }
        if(int(a)==owner) num=w;
        den+=w;
    }
    return num/den;
}

template<class Basis,class Index>
void probe(const Basis& ao,const Basis& ab,const Basis& cc,const Index& ia,const Index& ip,
           Matrix_Orbs21& plain,Matrix_Orbs21& screened,double lat)
{
    constexpr int t=2;
    Points sites{{0,0,0},{3.775,0,0},{0,3.775,0}};
    auto endpoint=[&](Matrix_Orbs21& table){
        return table.cal_overlap_matrix<double>(t,t,{0,0,0},sites[1]*(1./lat),
                ip,ia,ia,Matrix_Orbs21::Matrix_Order::A1A2B);
    };
    auto a=endpoint(plain),b=endpoint(screened);
    const int m=ia[t].count_size,p=ip[t].count_size;
    for(int angular:{302,974,2030,5810})
    {
        ModuleBase::Lebedev_laikov_grid grid(angular);
        grid.generate_grid_points();
        const int nr=angular<1000?160:320;
        Row sum(34);
        #pragma omp parallel
        {
            Row local(34),x(m),y(m),f(p),h(p),z(p),v(p);
            #pragma omp for schedule(dynamic)
            for(int j=0;j<3*nr;++j)
            {
                int owner=j/nr;
                double dr=14./nr,r=(j%nr+.5)*dr;
                for(int k=0;k<angular;++k)
                {
                    Point q=sites[owner]+r*grid.get_grid_coor()[k];
                    if(q.norm()>=10 || (q-sites[1]).norm()>=10) continue;
                    double w=dr*r*r*grid.get_weight()[k]*becke(q,sites,owner);
                    if(w==0) continue;
                    auto sample=[&](const auto& basis,Point d,Row& out){
                        std::fill(out.begin(),out.end(),0.);
                        evaluate(basis[t],d,out.data(),1);
                    };
                    sample(ao,q,x);
                    sample(ao,q-sites[1],y);
                    sample(ab,q,f);
                    sample(cc,q,h);
                    sample(ab,q-sites[2],z);
                    sample(cc,q-sites[2],v);
                    for(int l=0;l<16;++l)
                    {
                        double xy=w*x[l/4]*y[l%4];
                        local[l]+=xy*f[0];
                        local[16+l]+=xy*h[0];
                    }
                    local[32]+=w*x[0]*y[0]*z[0];
                    local[33]+=w*x[0]*y[0]*v[0];
                }
            }
            #pragma omp critical
            for(int i=0;i<34;++i) sum[i]+=local[i];
        }
        for(int i=0;i<34;++i)
        {
            int l=i%16;
            double ref=i>=32?0:(i<16?a:b)(0,l/4,l%4);
            std::printf("RAW3C,%d,%d,%d,%.16g,%.16g\n",nr,angular,i,sum[i],ref);
        }
        std::fflush(stdout);
    }
}
}
