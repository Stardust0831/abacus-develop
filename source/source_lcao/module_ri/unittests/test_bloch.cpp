#include "source_lcao/module_ri/streaming/bloch.h"
#include <gtest/gtest.h>

TEST(BlochGrid, MatchesNativeCellsAndInverse)
{
    const rirs::Point origin;
    const rirs::CellIndex dims={2,3,4};
    const rirs::Mesh mesh(dims,origin);
    ASSERT_EQ(mesh.count,24);
    for (int r=0; r<mesh.count; ++r)
    {
        const int index=mesh.index(mesh.cells[r]);
        EXPECT_EQ(index,r);
        const int neg=mesh.opposite(r);
        const int twice=mesh.opposite(neg);
        EXPECT_EQ(twice,r);
        rirs::CellIndex image=mesh.cells[r];
        image[0]-=2;
        image[1]+=3;
        image[2]-=8;
        const int alias=mesh.index(image);
        EXPECT_EQ(alias,r);
    }
}

TEST(BlochGrid, DistinguishesTwistedAndUnpairedMeshes)
{
    const rirs::CellIndex dims={2,1,1};
    const rirs::Point first(-0.25,0,0);
    const rirs::Mesh mp(dims,first);
    const rirs::Complex boundary=rirs::Mesh::phase(mp.origin,dims);
    EXPECT_NEAR(boundary.real(),-1.,1.e-14);
    EXPECT_NEAR(boundary.imag(),0.,1.e-14);
    EXPECT_TRUE(mp.real_boundary());
    const rirs::CellIndex one={1,1,1};
    const rirs::Mesh quarter(one,first);
    EXPECT_FALSE(quarter.real_boundary());
    const rirs::Complex twist=rirs::Mesh::phase(quarter.origin,one);
    EXPECT_NEAR(twist.imag(),-1.,1.e-14);
}

TEST(BlochGrid, ComplexLinearMapPreservesBothQuadratures)
{
    const rirs::Matrix a={{1,2},{3,4},{-2,1},{4,-5},{1,6},{2,3}};
    const rirs::Row real=rirs::real_map(a.data(),2,3);
    rirs::Matrix b(6);
    rirs::complex_map(real,2,3,b.data());
    EXPECT_EQ(a,b);
    const rirs::Matrix v={{-1,2},{5,4},{-1,0}};
    for (int i=0; i<2; ++i)
    {
        rirs::Complex expected;
        rirs::Complex actual;
        for (int j=0; j<3; ++j)
        {
            expected+=a[i+2*j]*v[j];
            const double re=real[i+4*j]*v[j].real()+real[i+4*(j+3)]*v[j].imag();
            const double im=real[i+2+4*j]*v[j].real()+real[i+2+4*(j+3)]*v[j].imag();
            actual+=rirs::Complex(re,im);
        }
        EXPECT_EQ(expected,actual);
    }
}
