#pragma once
#include "sweep.h"

namespace rirs
{
// Fit C + C^T on the central atom and its nearest coordination shell.
// Differentiate the minimized regularized objective at fixed optimal Z.
template<class CV,class Cell,class Basis>
Points optimize_cluster(CV& cv,const Cell& cell,const Geometry& g,const Basis& basis,
                        int a,Points pts,double lambda,GPU& gpu,SphereFit& fit)
{
    const int n=pts.size(),p=g.naux(a),w=g.width(a);
    Point center=cell.lat0*cell.atoms[g.type[a]].tau[cell.iat2ia[a]];
    double nearest=1e30;
    for(auto c:g.centers)
        if((c-center).norm()>1e-8) nearest=std::min(nearest,(c-center).norm());
    std::vector<Image> images{{a,{0,0,0}}};
    Points positions{center};
    std::map<Image,int> offset{{images.front(),0}};
    int m=w;
    for(size_t i=0;i<g.images.size();++i)
    {
        double r=(g.centers[i]-center).norm();
        if(r<1e-8 || r>1.4*nearest) continue;
        offset[g.images[i]]=m;
        images.push_back(g.images[i]);
        positions.push_back(g.centers[i]);
        m+=g.width(g.images[i].first);
    }
    Row c(m*w*p);
    stream(cv,cell,a,images,[&](Image b){return offset.at(b);},
           [&](int,int ni,int j,int nj,const double* block,int nq) {
        for(int q=0;q<nq;++q)
            for(int i=0;i<ni;++i)
                for(int k=0;k<nj;++k) c[j+k+m*(i+w*q)]+=*block++;
    });
    double norm=2*std::inner_product(c.begin(),c.end(),c.begin(),0.);
    for(int q=0;q<p;++q)
        for(int i=0;i<w;++i)
            for(int j=0;j<w;++j) norm+=2*c[i+m*(j+w*q)]*c[j+m*(i+w*q)];
    std::vector<int> idx(n);
    std::iota(idx.begin(),idx.end(),0);
    for(auto& pt:pts) pt=pt-center;
    int fd=connect_grid(std::getenv("RIRS_LBFGS"));
    int count=n;
    grid_io(fd,&count,sizeof(count),true);
    grid_io(fd,pts.data(),n*sizeof(Point),true);
    while(true)
    {
        int request=0;
        grid_io(fd,&request,sizeof(request),false);
        grid_io(fd,pts.data(),n*sizeof(Point),false);
        if(!request) break;
        Row x(n*m);
        auto sample=[&](Row& values,Points* grad) {
            for(size_t b=0;b<images.size();++b)
                for(int i=0;i<n;++i)
                    evaluate(basis[g.type[images[b].first]],pts[i]+center-positions[b],
                             values.data()+i+n*offset.at(images[b]),n,grad?&grad->at(i):nullptr);
        };
        sample(x,nullptr);
        auto gram=gpu.multiply(n,n,m,x,x,true);
        auto rhs=project(gpu,x,c,n,m,0,w,p);
        for(double& v:rhs) v*=2;
        auto z=fit.solve(gram,rhs,idx,n,p,lambda);
        double loss=1-std::inner_product(z.begin(),z.end(),rhs.begin(),0.)/norm;
        auto zz=gpu.multiply(n,n,p,z,z,true);
        for(int i=0;i<n*n;++i) zz[i]*=gram[i]*(i%(n+1)==0?1+lambda:1.);
        auto dx=gpu.multiply(n,m,n,zz,x);
        auto y=gpu.multiply(n,w*p,m,x,c);
        for(int q=0;q<p;++q)
            for(int j=0;j<w;++j)
                for(int i=0;i<n;++i)
                {
                    int l=i+n*(j+w*q);
                    dx[i+n*j]-=z[i+n*q]*y[l];
                    y[l]=z[i+n*q]*x[i+n*j];
                }
        auto adj=gpu.multiply(n,m,w*p,y,c,true);
        for(size_t i=0;i<dx.size();++i) dx[i]=4*(dx[i]-adj[i])/norm;
        Points grad(n);
        sample(dx,&grad);
        grid_io(fd,&loss,sizeof(loss),true);
        grid_io(fd,grad.data(),n*sizeof(Point),true);
    }
    close(fd);
    return pts;
}
}
