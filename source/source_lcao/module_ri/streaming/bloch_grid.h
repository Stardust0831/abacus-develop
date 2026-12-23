#ifndef ABACUS_RIRS_BLOCH_GRID_H
#define ABACUS_RIRS_BLOCH_GRID_H
#include "fine.h"
#include "bloch.h"

namespace rirs
{
// Sample one primitive cell. Only images in the same BvK class *and*
// carrying the same twist can share a real orbital column in fine_batch.
struct ImageGrid
{
    Geometry orbitals;
    std::vector<CellIndex> shifts;
    Matrix twist;
    std::vector<Row> points;
    Samples samples;
    int components;

    template<class Aux>
    ImageGrid(const Geometry& g,const Mesh& mesh,const Aux& aux,bool real_density) : orbitals(g)
    {
        components=mesh.components(real_density);
        const int nat=g.type.size();
        points.resize(nat);
        shifts.push_back({0,0,0});
        twist.push_back(1.);
        Points centers(nat);
        for (size_t j=0; j<g.images.size(); ++j)
            if (g.images[j].second==shifts.front()) centers[g.images[j].first]=g.centers[j];
        orbitals.images.clear();
        orbitals.centers.clear();
        for (size_t j=0; j<g.images.size(); ++j)
        {
            double distance=std::numeric_limits<double>::max();
            for (const Point& center:centers)
            {
                const double d=(center-g.centers[j]).norm();
                distance=std::min(distance,d);
            }
            const CellIndex& t=g.images[j].second;
            const int type=g.type[g.images[j].first];
            const double reach=10.+aux[type][0][0].getRcut();
            if (distance>=25. && distance>=reach) continue;
            const Complex phase=Mesh::phase(mesh.origin,t);
            size_t block=0;
            while (block<shifts.size() && (mesh.index(t)!=mesh.index(shifts[block])
                   || std::abs(phase-twist[block])>1.e-10)) ++block;
            if (block==shifts.size())
            {
                shifts.push_back(t);
                twist.push_back(phase);
                for (int a=0; a<nat; ++a)
                {
                    orbitals.type.push_back(g.type[a]);
                    const int end=orbitals.ao.back()+g.width(a);
                    const int aux_end=orbitals.aux.back()+g.naux(a);
                    orbitals.ao.push_back(end);
                    orbitals.aux.push_back(aux_end);
                }
            }
            const int atom=block*nat+g.images[j].first;
            orbitals.images.push_back({atom,t});
            orbitals.centers.push_back(g.centers[j]);
        }
    }

    // l labels the translated coarse grid. O_l = sum_J (XD)'[J-l]
    // exp(-ik0.J) phi_J, up to a common phase lost in the modulus.
    // The reverse pass scatters with the conjugate of the forward factor.
    template<class Basis,class Aux>
    Matrix integrate(const Basis& basis, const Aux& aux, const Mesh& mesh, const Geometry& g,
                     const Matrix& xd, const Matrix* bar, Row* forces, int rank, int size)
    {
        const int m=g.ao.back();
        const int p=g.aux.back();
        const int n=xd.size()/(m*mesh.count);
        const int nat=g.type.size();
        const int mw=orbitals.ao.back();
        const int pw=orbitals.aux.back();
        const int width=bar?m:p;
        const int cols=bar?mw:pw;
        const GridPlan& plan=grid_plan();
        const double bytes=double(plan.nr)*plan.na*nat*(mw+pw)*sizeof(double);
        int groups=std::min(size,mesh.count);
        // Distribute radial shells before duplicating large orbital tables.
        // Account for all grid points, including those dropped by the partition.
        const double per_rank=2.*1024*1024*1024;
        while (groups>1 && (bytes*groups>size*per_rank || size%groups!=0)) --groups;
        const int group=rank%groups;
        const int local_rank=rank/groups;
        const int local_size=1+(size-1-group)/groups;
        Matrix out(forces?0:size_t(n)*width*mesh.count);
        Row response(3*orbitals.type.size());
        Row* gradient=forces?&response:nullptr;
        const size_t input_width=bar?mw+pw:mw;
        Row x(size_t(n)*input_width);
        const size_t output_size=forces?0:size_t(n)*cols;
        Row rhs(output_size);
        for (int l=group; l<mesh.count; l+=groups)
        {
            for (int part=0; part<components; ++part)
            {
                double magnitude=0;
                for (size_t j=0; j<shifts.size(); ++j)
                {
                    const int r=mesh.difference(shifts[j],mesh.cells[l]);
                    const Complex phase=std::conj(twist[j]);
                    for (int i=0; i<n*m; ++i)
                    {
                        const Complex value=xd[i+size_t(n)*m*r]*phase;
                        const double component=part?value.imag():value.real();
                        x[i+size_t(n)*m*j]=component;
                        const double amplitude=std::abs(component);
                        magnitude=std::max(magnitude,amplitude);
                    }
                    if (bar && !part)
                        for (int i=0; i<n*p; ++i)
                            x[i+size_t(n)*(mw+p*j)]=(*bar)[i+size_t(n)*p*r].real();
                }
                if (magnitude==0) continue;
                const bool reverse=bar!=nullptr;
                fine_rhs<true>(basis,aux,orbitals,x,n,local_rank,local_size,rhs,&points,reverse,gradient,&samples);
                if (forces) continue;
                for (size_t j=0; j<shifts.size(); ++j)
                {
                    const int r=mesh.difference(shifts[j],mesh.cells[l]);
                    const Complex axis=part?Complex(0,1):Complex(1,0);
                    const Complex factor=bar?twist[j]*axis:Complex(1,0);
                    for (int i=0; i<n*width; ++i)
                        out[i+size_t(n)*width*r]+=factor*rhs[i+size_t(n)*width*j];
                }
            }
        }
        if (forces)
            for (size_t i=0; i<response.size(); ++i) (*forces)[i%(3*nat)]+=response[i];
        return out;
    }
};
}
#endif
