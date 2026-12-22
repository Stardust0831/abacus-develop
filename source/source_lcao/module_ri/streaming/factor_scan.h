#pragma once
namespace rirs {
inline void scan_factors(GPU& gpu,int alpha,int n,int m,int p,int k,const Row& x,
    const Row& rhs,const Row& y,const Row& density,const Row& b,const Row& u,const Row& ev)
{
    auto gram=gpu.multiply(n,n,m,x,x,true);
    for(int balanced:{0,1})
    {
        Row a(gram.size()),eig;
        for(int j=0;j<n;++j) for(int i=0;i<n;++i)
        {
            double g=gram[i+n*j];
            a[i+n*j]=g*g/(balanced?gram[i+n*i]*gram[j+n*j]:1.);
        }
        inverse_metric(gpu,std::move(a),n,"G",0,&eig);
        std::printf("GRAM,%d,%d,%.16g,%.16g,%.16g\n",alpha,balanced,eig.front(),eig.back(),eig.back()/eig.front());
    }
    auto w=gpu.multiply(n,n,m,gpu.multiply(n,m,m,x,density),x,true);
    for(auto& t:w) t*=t;
    auto ref=gpu.multiply(k,p,p,b,u);
    std::vector<int> idx(n);
    std::iota(idx.begin(),idx.end(),0);
    for(double lambda:{1e-8,1e-7,1e-6,1e-5,1e-4})
    {
        auto z=SphereFit().solve(gram,rhs,idx,n,p,lambda);
        auto fit=gpu.multiply(k,p,n,y,z);
        long double norm=0,err=0,z2=0;
        double peak=0,small=0,rel=0;
        long count=0;
        for(double t:z) z2+=t*t;
        for(size_t i=0;i<b.size();++i)
        {
            double e=std::abs(fit[i]-b[i]);
            norm+=b[i]*b[i]; err+=e*e;
            peak=std::max(peak,e);
            if(std::abs(b[i])<1e-12) {++count;small=std::max(small,e);}
            else rel=std::max(rel,e/std::abs(b[i]));
        }
        std::printf("NORM,%d,%.1e,%.14g,%.14g,%.14g,%.14g,%ld,%.14g\n",
            alpha,lambda,std::sqrt(double(z2)),std::sqrt(double(err/norm)),peak,rel,count,small);
        fit=gpu.multiply(k,p,p,fit,u);
        auto a=gpu.multiply(n,p,p,z,u);
        auto wa=gpu.multiply(n,p,n,w,a);
        long double base=0,exact=0,linear=0,quad=0,other=0;
        int j=p;
        for(double cut:{1e-6,1e-7,1e-8,1e-10})
        {
            while(j && ev[j-1]>cut*ev.back())
            {
                --j;
                long double scale=-.5L/ev[j];
                for(int i=j*k;i<(j+1)*k;++i)
                {
                    long double f=fit[i],r=ref[i],delta=f-r;
                    base+=scale*r*r; exact+=scale*f*f;
                    linear+=2*scale*r*delta; quad+=scale*delta*delta;
                }
                for(int i=j*n;i<(j+1)*n;++i) other+=scale*a[i]*wa[i];
            }
            std::printf("SCAN,%d,%.1e,%.1e,%d,%.17Lg,%.17Lg,%.17Lg,%.17Lg,%.17Lg,%.10Lg,%.10Lg,%.10Lg\n",
                alpha,lambda,cut,j,base,exact,linear,quad,other,exact-base-linear-quad,
                std::abs(exact-other),std::abs((exact-other)/exact));
            std::fflush(stdout);
        }
    }
}
}
