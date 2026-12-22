#pragma once
#include "polaron.h"
#include "factor_scan.h"
#include <fstream>
namespace rirs {
template<class CV,class Cell,class AO,class CC,class DS>
void fixed(CV& cv,const Cell& cell,const AO& ao,const CC& cc,int lp,const DS& ds)
{
    Geometry g(cell,cv,60.);
    GPU gpu;
    int m=g.ao.back(),p=g.aux.back(),r=m/8,h=160,k=12880;
    Row d(m*m);
    for(auto& a:ds) for(auto& b:a.second)
        for(int i=0;i<g.width(a.first);++i)
            for(int j=0;j<g.width(b.first.first);++j)
                d[g.ao[a.first]+i+m*(g.ao[b.first.first]+j)]+=std::real(b.second(i,j));
    auto center=[&](int a){return cell.lat0*cell.atoms[g.type[a]].tau[cell.iat2ia[a]];};
    auto sign=[](int a,int b){return __builtin_parity(a&b)?-1.:1.;};
    std::vector<int> A[8],P[8],base,chars;
    for(int t=0;t<8;++t)
    {
        A[t].resize(m,-1); P[t].resize(p,-1);
        for(int a=0;a<40;++a) for(int b=0;b<40;++b) if(g.type[a]==g.type[b])
        {
            Point delta=center(a)-center(b)+cell.lat0*Point(t&1,(t>>1)&1,t>>2);
            for(double* u:{&delta.x,&delta.y,&delta.z}) *u=std::remainder(*u,2*cell.lat0);
            if(delta.norm()>1e-7) continue;
            for(int i=0;i<g.width(a);++i) A[t][g.ao[a]+i]=g.ao[b]+i;
            for(int i=0;i<g.naux(a);++i) P[t][g.aux[a]+i]=g.aux[b]+i;
        }
        if(*std::min_element(A[t].begin(),A[t].end())<0) throw std::runtime_error("translations");
    }
    for(int a=0;a<40;a+=8) for(int i=0;i<g.width(a);++i) base.push_back(g.ao[a]+i);
    Row C(m*h);
    const char* root=std::getenv("RIRS_FACTORS");
    if(root)
    {
        auto load=[&](const char* file,Row& a){
            std::ifstream in(std::string(root)+file,std::ios::binary);
            if(!in.read(reinterpret_cast<char*>(a.data()),8*a.size())) throw std::runtime_error(file);
        };
        load("/Dspin.bin",d);
        load("/Cocc.bin",C);
        for(int i=0;i<h;++i) chars.push_back(i/20);
    }
    else {
    for(int q=0;q<8;++q)
    {
        Row block(r*r),eig(r),work(8*r);
        for(int i=0;i<r;++i) for(int j=0;j<r;++j)
            for(int t=0;t<8;++t) for(int u=0;u<8;++u)
                block[i+r*j]+=sign(t^u,q)*d[A[t][base[i]]+m*A[u][base[j]]]/8;
        int info,len=8*r;
        dsyev_("V","U",&r,block.data(),&r,eig.data(),work.data(),&len,&info);
        if(info) throw std::runtime_error("density spectrum");
        for(int j=r-20;j<r;++j)
        {
            if(eig[j]<=0) throw std::runtime_error("occupation");
            for(int i=0;i<r;++i) for(int t=0;t<8;++t)
                C[chars.size()+h*A[t][base[i]]]=sign(q,t)*block[i+r*j]*std::sqrt(eig[j]/8);
            chars.push_back(q);
        }
    }
    auto save=[](const char* name,const Row& a){
        std::ofstream out(name,std::ios::binary);
        out.write(reinterpret_cast<const char*>(a.data()),8*a.size());
    };
    save("Dspin.bin",d); save("Cocc.bin",C);
    }
    Row ct(m*h);
    for(int i=0;i<m;++i) for(int j=0;j<h;++j) ct[i+m*j]=C[j+h*i];
    double residual=error(d,gpu.multiply(m,m,h,ct,C));
    Row s(m*m),S(m*m);
    fine_rhs(ao,ao,g,{},0,0,1,s);
    for(int t=0;t<8;++t) for(int i=0;i<m;++i) for(int j=0;j<m;++j)
        S[i+m*j]+=s[A[t][i]+m*A[t][j]];
    auto norm=gpu.multiply(h,h,m,gpu.multiply(h,m,m,C,S),ct);
    double ne=0;
    for(int i=0;i<h;++i) {ne+=2*norm[i+h*i]; norm[i+h*i]-=1;}
    double orth=error(norm,Row(h*h));
    std::printf("FIXED residual %.12g orth %.12g ne %.12g\n",residual,orth,ne);
    std::fflush(stdout);
    if(residual>1e-5 || orth>1e-4) throw std::runtime_error("density check");
    auto V=fourier(cv,cell,0,1,true);
    Row ev;
    auto vi=inverse_metric(gpu,V,p,"V",0,root?&ev:nullptr);
    auto report=[&](const char* name,const Row& b,const Row& metric){
        auto left=gpu.multiply(k,p,p,b,metric);
        std::printf("FIXED %s %.15g\n",name,-2*std::inner_product(b.begin(),b.end(),left.begin(),0.));
        std::fflush(stdout);
    };
    auto direct=[&](const auto& aux){
        Row part(k*p),b(k*p);
        fine_rhs(ao,aux,g,C,h,0,1,part);
        for(int t=0;t<8;++t)
        {
            #pragma omp parallel for
            for(int j=0;j<p;++j)
                for(int a=0;a<h;++a) for(int l=0;l<=a;++l)
                {
                    int i=a*(a+1)/2+l;
                    b[i+k*j]+=sign(t,chars[a]^chars[l])*part[i+k*P[t][j]];
                }
        }
        return b;
    };
    auto direct_b=direct(cc);
    if(!root) {
    report("V",direct_b,vi);
    Row M(p*p);
    for(int a=0;a<40;++a) for(size_t j=0;j<g.images.size();++j)
    {
        auto delta=g.centers[j]-center(a);
        if(delta.norm()>=20) continue;
        int b=g.images[j].first;
        auto block=cv.raw_metric(g.type[a],g.type[b],delta*(1./cell.lat0));
        for(int i=0;i<g.naux(a);++i) for(int l=0;l<g.naux(b);++l)
            M[g.aux[a]+i+p*(g.aux[b]+l)]+=block(i,l);
    }
    auto mi=inverse_metric(gpu,M,p,"M",0);
    report("SVS",gpu.multiply(k,p,p,direct(cv.raw_basis(false)),mi),V);
    }
    int la=0;
    for(auto& b:ao) la=std::max(la,int(b.size())-1);
    for(int alpha:{10,12})
    {
        int n=m*alpha,w=n/8;
        Row x(n*m),part(n*p),rhs(n*p);
        Points probes(n);
        int off=0;
        for(int a=0;a<40;a+=8)
        {
            auto pts=g.grid(a,alpha,la,lp,10.,ao);
            auto val=g.samples(pts,10.,ao);
            for(int t=0;t<8;++t) for(size_t j=0;j<pts.size();++j)
                probes[off+w*t+j]=pts[j]+cell.lat0*Point(t&1,(t>>1)&1,t>>2);
            for(int t=0;t<8;++t) for(int j=0;j<m;++j)
                std::copy_n(val.data()+pts.size()*j,pts.size(),x.data()+off+w*t+n*A[t][j]);
            off+=pts.size();
        }
        bool orthogonal=std::getenv("RIRS_ORTH");
        Row weighted=orthogonal?gpu.multiply(n,m,m,x,inverse_metric(gpu,S,m,"S",0)):Row{};
        fine_rhs(ao,cc,g,orthogonal?weighted:x,n,0,1,part);
        for(int t=0;t<8;++t) for(int j=0;j<p;++j) for(int u=0;u<8;++u)
            for(int i=0;i<w;++i) rhs[i+w*u+n*j]+=part[i+w*(u^t)+n*P[t][j]];
        std::vector<int> idx(n);
        std::iota(idx.begin(),idx.end(),0);
        Row().swap(part);
        auto occ=gpu.multiply(n,h,m,x,ct);
        Row y(k*n);
        #pragma omp parallel for
        for(int j=0;j<n;++j) for(int a=0;a<h;++a) for(int b=0;b<=a;++b)
            y[a*(a+1)/2+b+k*j]=occ[j+n*a]*occ[j+n*b]*(a==b?1.:std::sqrt(2.));
        if(std::getenv("RIRS_OCC"))
        {
            fine_rhs(ao,cc,g,x,n,0,1,part,&probes);
            auto ref=gpu.multiply(k,p,p,direct_b,vi);
            for(int mode:orthogonal?std::vector<int>{2}:std::vector<int>{0,1})
            {
                if(mode==1)
                {
                    Row yt(n*k);
                    for(int i=0;i<n;++i) for(int j=0;j<k;++j) yt[i+n*j]=y[j+k*i];
                    rhs=gpu.multiply(n,p,k,yt,direct_b);
                }
                auto gram=mode==1?gpu.multiply(n,n,h,occ,occ,true):gpu.multiply(n,n,m,orthogonal?weighted:x,x,true);
                auto z=SphereFit().solve(gram,rhs,idx,n,p,1e-8);
                auto fit=gpu.multiply(k,p,n,y,z);
                long double norm=0,err=0;
                std::vector<std::pair<double,int>> top;
                for(int i=0;i<k*p;++i)
                {
                    double d=std::abs(fit[i]-direct_b[i]);
                    norm+=direct_b[i]*direct_b[i];err+=d*d;
                    if(top.size()<10 || d>top.back().first)
                    {
                        top.emplace_back(d,i);
                        std::sort(top.rbegin(),top.rend());
                        if(top.size()>10) top.pop_back();
                    }
                }
                std::printf("BNORM,%d,%d,%.17g,%.17g\n",alpha,mode,top[0].first,std::sqrt(double(err/norm)));
                for(auto entry:top)
                {
                    int i=entry.second,j=i%k,q=i/k;
                    int a=int((std::sqrt(8.*j+1)-1)/2),b=j-a*(a+1)/2;
                    int atom=std::upper_bound(g.aux.begin(),g.aux.end(),q)-g.aux.begin()-1;
                    int t=g.type[atom],l=0,local=q-g.aux[atom];
                    while(local>=int(cc[t][l].size())*(2*l+1))
                    {
                        local-=cc[t][l].size()*(2*l+1);
                        ++l;
                    }
                    double scale=a==b?1.:std::sqrt(2.);
                    std::printf("TOP,%d,%d,%d,%d,%d,%d,%s,%d,%.17g,%.17g,%.17g,%.17g\n",
                        alpha,mode,a,b,q,atom,t==0?"Ba":t==1?"Ti":"O",l,direct_b[i]/scale,
                        fit[i]/scale,(fit[i]-direct_b[i])/scale,entry.first);
                }
                fit=gpu.multiply(k,p,p,fit,vi);
                long double lin[2]={},quad[2]={},base=0;
                for(int j=0;j<p;++j) for(int a=0;a<h;++a) for(int b=0;b<=a;++b)
                {
                    int i=k*j+a*(a+1)/2+b;
                    long double delta=fit[i]-ref[i];
                    base-=.5L*ref[i]*ref[i]/ev[j];
                    lin[a!=b]-=ref[i]*delta/ev[j];
                    quad[a!=b]-=.5L*delta*delta/ev[j];
                }
                for(int pair:{0,1})
                    std::printf("PAIR,%d,%d,%d,%.17Lg,%.17Lg,%.17Lg,%.17Lg\n",alpha,mode,pair,
                        base,lin[pair],quad[pair],lin[pair]+quad[pair]);
                std::fflush(stdout);
            }
        }
        else if(root) scan_factors(gpu,alpha,n,m,p,k,x,rhs,y,gpu.multiply(m,m,h,ct,C),direct_b,vi,ev);
        else
        {
            auto z=SphereFit().solve(gpu.multiply(n,n,m,x,x,true),rhs,idx,n,p);
            report(alpha==10?"RS10":"RS12",gpu.multiply(k,p,n,y,z),vi);
        }
    }
}
}
