#ifndef RIRS_TRANSLATIONS_H
#define RIRS_TRANSLATIONS_H

#include "translation_data.h"
#include "sample.h"
#include <limits>
#include <map>

namespace rirs
{
// Only the auxiliary response is circulant. The density, AO samples and
// partition weights remain specific to every site, including ideal sites.
inline void translation_modes(TranslationGrid& grid)
{
    const int count=grid.cells;
    const int nx=grid.nx;
    const int ny=grid.ny;
    const int nz=grid.nz;
    for(int pass=0;pass<2;++pass)
        for(int k=0;k<count;++k)
        {
            const int i=k%nx;
            const int j=k/nx%ny;
            const int l=k/(nx*ny);
            const int minus=(nx-i)%nx+nx*((ny-j)%ny+ny*((nz-l)%nz));
            if(minus<k || (minus!=k)!=bool(pass)) continue;
            if(!pass) ++grid.self_conjugate;
            for(int imaginary=0;imaginary<=pass;++imaginary)
                for(int r=0;r<count;++r)
                {
                    const int dot=i*(r%nx)*ny*nz+j*(r/nx%ny)*nx*nz+l*(r/(nx*ny))*nx*ny;
                    const double phase=2*M_PI*(dot%count)/count;
                    const double value=imaginary ? std::sin(phase) : std::cos(phase);
                    grid.transform.push_back(value);
                    grid.inverse.push_back((1+pass)*value/count);
                }
        }
}

// Infer the repeat count from a one-site species, then verify all channels
// and the complete rectangular translation group before folding any site.
// Off-site centers and columns are integrated at their actual coordinates.
inline bool translation_sites(const Geometry& g,TranslationGrid& grid)
{
    const int nat=g.type.size();
    std::map<int,int> population;
    for(int t:g.type) ++population[t];
    int count=nat;
    for(const std::pair<const int,int>& item:population) count=std::min(count,item.second);
    if(count<2 || nat%count) return false;
    Points centers(nat);
    Point shift;
    for(size_t j=0;j<g.images.size();++j)
    {
        const int atom=g.images[j].first;
        if(g.images[j]==Image{atom,{0,0,0}}) centers[atom]=g.centers[j];
        if(g.images[j]==Image{0,{1,1,1}}) shift=g.centers[j];
    }
    const Point periods=shift-centers[0];
    if(periods.x<=0 || periods.y<=0 || periods.z<=0) return false;
    const double unit=std::cbrt(periods.x*periods.y*periods.z/count);
    const int nx=std::lround(periods.x/unit);
    const int ny=std::lround(periods.y/unit);
    const int nz=std::lround(periods.z/unit);
    if(nx*ny*nz!=count) return false;
    grid.nx=nx;
    grid.ny=ny;
    grid.nz=nz;
    grid.lx=periods.x;
    grid.ly=periods.y;
    grid.lz=periods.z;
    const double hx=periods.x/(2*nx);
    const double hy=periods.y/(2*ny);
    const double hz=periods.z/(2*nz);
    const double roundoff=16*std::numeric_limits<double>::epsilon()*std::max({periods.x,periods.y,periods.z});
    grid.cells=count;
    grid.family.assign(nat,-1);
    grid.cell.assign(nat,-1);
    std::map<std::pair<int,int>,int> families;
    for(int a=0;a<nat;++a)
    {
        const Point c=centers[a];
        const int x=std::lround(c.x/hx);
        const int y=std::lround(c.y/hy);
        const int z=std::lround(c.z/hz);
        const Point site(x*hx,y*hy,z*hz);
        // read_stru.cpp::check_dtau wraps direct coordinates after adding
        // 10000. Recognize that exact representation of a half-cell too.
        const Point wrapped(periods.x*std::fmod(10000.+x/(2.*nx),1.),
                            periods.y*std::fmod(10000.+y/(2.*ny),1.),
                            periods.z*std::fmod(10000.+z/(2.*nz),1.));
        if(((site-c).norm()>roundoff && (wrapped-c).norm()>roundoff) || x<0 || y<0 || z<0 ||
           x>=2*nx || y>=2*ny || z>=2*nz)
        {
            for(int j=g.aux[a];j<g.aux[a+1];++j) grid.defects.push_back(j);
            continue;
        }
        const int phase=x%2+2*(y%2+2*(z%2));
        const std::pair<int,int> label(g.type[a],phase);
        if(!families.count(label))
        {
            const int next=families.size();
            families.emplace(label,next);
            grid.sublattices.emplace_back();
            Sublattice& family=grid.sublattices.back();
            family.origin={hx*(x%2),hy*(y%2),hz*(z%2)};
            family.sites.resize(count);
            grid.channels+=g.naux(a);
        }
        grid.family[a]=families.at(label);
        grid.cell[a]=x/2+nx*(y/2+ny*(z/2));
        SiteSamples& samples=grid.sublattices[grid.family[a]].sites[grid.cell[a]];
        if(!samples.center.empty()) return false;
        samples.center={c.x,c.y,c.z};
    }
    if(families.size()*count!=size_t(nat) || count*grid.channels!=g.aux.back() ||
       grid.defects.size()*5>size_t(g.aux.back())) return false;
    translation_modes(grid);
    return true;
}

inline int auxiliary_shells(Row& tables,int begin,int count,int first)
{
    const int start=tables.size();
    for(int i=0;i<count;++i,begin+=5)
    {
        if(tables[begin+4]>=0) continue;
        const double l=tables[begin+2];
        tables.insert(tables.end(),{tables[begin],tables[begin+1],l,tables[begin+3],double(-1-first)});
        first+=2*int(l)+1;
    }
    return start;
}

// Fill vacancies with a virtual column for the convolution only. Its
// real-space adjoint is zero, and its forward result is never scattered.
inline void translation_images(const Geometry& g,TranslationGrid& grid,
                               const std::vector<int>& offsets,const std::vector<int>& counts,
                               const Row& radii,const Row& order,Row& tables)
{
    const int ncell=grid.cells;
    const int nat=g.type.size();
    std::vector<int> column(nat);
    std::vector<int> prototype(grid.sublattices.size());
    grid.index.assign(g.aux.back(),-1.);
    int first=0;
    for(size_t f=0;f<grid.sublattices.size();++f)
    {
        prototype[f]=std::find(grid.family.begin(),grid.family.end(),f)-grid.family.begin();
        for(int a=0;a<nat;++a) if(grid.family[a]==int(f))
        {
            const int start=first+grid.cell[a]*grid.channels;
            for(int j=0;j<g.naux(a);++j) grid.index[start+j]=g.aux[a]+j;
        }
        first+=g.naux(prototype[f]);
    }
    int defect=0;
    std::vector<int> lengths(nat);
    for(int a=0;a<nat;++a) if(grid.family[a]<0)
    {
        column[a]=auxiliary_shells(tables,offsets[a],counts[a],defect);
        lengths[a]=(tables.size()-column[a])/5;
        defect+=g.naux(a);
    }
    const int span=std::lround(std::cbrt(g.images.size()/nat));
    const int mid=span/2;
    const double dx=grid.lx/grid.nx;
    const double dy=grid.ly/grid.ny;
    const double dz=grid.lz/grid.nz;
    for(size_t j=0;j<g.images.size();++j)
    {
        const int a=g.images[j].first;
        if(grid.family[a]>=0) continue;
        const Point p=g.centers[j];
        grid.defect_images.insert(grid.defect_images.end(),
            {p.x,p.y,p.z,double(column[a]),double(lengths[a]),order[a],radii[a]});
    }
    for(int r=0;r<ncell;++r)
    {
        int start=r*grid.channels;
        for(size_t f=0;f<prototype.size();++f)
        {
            const int a=prototype[f];
            const int base=auxiliary_shells(tables,offsets[a],counts[a],start);
            const int shells=(tables.size()-base)/5;
            const Row& site=grid.sublattices[f].origin;
            start+=g.naux(a);
            for(int x=-mid;x<=mid;++x)
                for(int y=-mid;y<=mid;++y)
                    for(int z=-mid;z<=mid;++z)
                    {
                        const Point p(site[0]+dx*(r%grid.nx)+grid.lx*x,
                                      site[1]+dy*(r/grid.nx%grid.ny)+grid.ly*y,
                                      site[2]+dz*(r/(grid.nx*grid.ny))+grid.lz*z);
                        for(Sublattice& group:grid.sublattices)
                        {
                            const Point center(group.origin[0],group.origin[1],group.origin[2]);
                            if((p-center).norm()>radii[a]+10+1e-10) continue;
                            group.images.insert(group.images.end(),
                                {p.x,p.y,p.z,double(base),double(shells),order[a],radii[a]});
                        }
                    }
        }
    }
}

inline void translation_site(TranslationGrid& grid,int a,const Row& points,const Geometry& g,
                             const Row& images,const std::vector<int>& atoms)
{
    SiteSamples& site=grid.sublattices[grid.family[a]].sites[grid.cell[a]];
    const Point c(site.center[0],site.center[1],site.center[2]);
    const int n=grid.offsets.size()/3;
    site.weights.assign(n,0.);
    size_t cursor=0;
    double radius=0;
    for(int i=0;i<n && cursor<points.size();++i)
    {
        const double* q=grid.offsets.data()+3*i;
        const Point delta(q[0],q[1],q[2]);
        const Point p=delta+c;
        if(p.x==points[cursor] && p.y==points[cursor+1] && p.z==points[cursor+2])
        {
            site.weights[i]=points[cursor+3];
            cursor+=4;
            radius=std::max(radius,delta.norm());
        }
    }
    if(cursor!=points.size()) throw std::invalid_argument("inconsistent cached quadrature");
    site.lower.assign(g.ao.back(),std::numeric_limits<double>::infinity());
    for(size_t j=0;j<atoms.size();++j)
    {
        const double* image=images.data()+7*j;
        const Point origin(image[0],image[1],image[2]);
        const double lower=(origin-c).norm()-10-1e-10;
        if(lower>radius) continue;
        for(int k=g.ao[atoms[j]];k<g.ao[atoms[j]+1];++k)
            site.lower[k]=std::min(site.lower[k],lower);
        site.images.insert(site.images.end(),image,image+7);
        site.images.back()=10.;
    }
}
}
#endif
