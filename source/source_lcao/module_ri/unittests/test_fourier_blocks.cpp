#include "source_lcao/module_ri/streaming/matrix_collective.h"
#include "source_lcao/module_ri/streaming/fourier_blocks.h"
#include "source_lcao/module_ri/streaming/linear_fourier.h"
#include <gtest/gtest.h>

namespace
{
struct OneOrbitalCell
{
    struct Atom
    {
        int nw = 1;
        rirs::Point tau[16];
    };
    Atom atoms[1];
    int iat2it[16] = {};
    int nat = 1;
    int iat2ia[16] = {};
    double omega = 100.;
    struct Orbital
    {
        int getNr() const { return 0; }
        double getRadial(int) const { return 0.; }
        double getRab(int) const { return 0.; }
        double getPsi(int) const { return 0.; }
    };
    typedef std::vector<std::vector<std::vector<Orbital>>> Basis;
    Basis basis = {{{Orbital()}}};
    const Basis& raw_basis(bool) const { return basis; }
    double lat0 = 1.;
    ModuleBase::Matrix3 latvec{4., .1, 0., 0., 5., 0., 0., 0., 5.};
    int get_index_abfs_size(int) const { return 1; }
};
}

TEST(FourierBlocks, RejectMissingLibraryBeforeCreatingHandle)
{
    rirs::QuadratureLibrary workspace;
    EXPECT_THROW(workspace.open(nullptr), std::invalid_argument);
    EXPECT_THROW(workspace.open(""), std::invalid_argument);
    EXPECT_THROW(workspace.open("/nonexistent/rirs-quadrature.so"), std::runtime_error);
    EXPECT_FALSE(workspace.lib);
    EXPECT_EQ(workspace.handle, nullptr);
}

TEST(FourierBlocks, DirectProjectionWithEmptyOwners)
{
    int rank;
    int ranks;
    BlacsConnector::pinfo(rank, ranks);
    int devices = 0;
    ASSERT_EQ(cudaGetDeviceCount(&devices), cudaSuccess);
    ASSERT_GT(devices, 0);
    const int device = rank % devices;
    ASSERT_EQ(cudaSetDevice(device), cudaSuccess);
    OneOrbitalCell cell;
    const rirs::Geometry g(cell, cell);
    const rirs::Points centers(1);
    const std::vector<std::vector<std::vector<int>>> basis = {{{0}}};
    rirs::GammaWaves waves;
    waves.vectors.emplace_back(0., 0., 0.);
    rirs::GammaRadials radial;
    radial.table = {{1., 0.}, {1., 0.}};
    const double omega = .2;
    const double volume = 100.;
    const rirs::GammaProjector pack(waves, radial, volume, omega, true, true, basis);
    const rirs::distributed::ProcessGrid shape(rank, ranks, 1, 1);
    const rirs::Row metric = rirs::distributed::fourier_blocks(g, centers, pack, shape, nullptr);
    const size_t expected = rank == 0 ? 1 : 0;
    ASSERT_EQ(metric.size(), expected);
    const rirs::Row adjoint(expected, 1.);
    const rirs::Row response = rirs::distributed::fourier_blocks(g, centers, pack, shape, &adjoint);
    ASSERT_EQ(response.size(), 12u);
    if (rank == 0)
    {
        EXPECT_NEAR(metric[0], 1./(4*omega*omega*volume), 1.e-13);
        for (int i = 0; i < 3; ++i) EXPECT_NEAR(response[3 + 4*i], -metric[0], 1.e-13);
    }
    else
    {
        for (const double entry : response) EXPECT_EQ(entry, 0.);
    }
}

namespace
{
template<class T>
void compare_scalar_projection(bool shifted)
{
    int rank;
    int ranks;
    BlacsConnector::pinfo(rank, ranks);
    int devices = 0;
    ASSERT_EQ(cudaGetDeviceCount(&devices), cudaSuccess);
    ASSERT_GT(devices, 0);
    const int device = rank % devices;
    ASSERT_EQ(cudaSetDevice(device), cudaSuccess);
    OneOrbitalCell cell;
    cell.nat = 16;
    cell.latvec = ModuleBase::Matrix3(16.,0.,0.,0.,1.,0.,0.,0.,1.);
    rirs::Geometry g(cell, cell);
    rirs::GammaWaves waves;
    const double shift = shifted ? 1. / 3. : 0.;
    for (int i = 0; i < cell.nat; ++i)
    {
        const double center = shifted && i == 7 ? 7.15 : i;
        const double k = 2 * M_PI * (i + shift) / cell.nat;
        g.centers.emplace_back(center, .1 * i, 0.);
        waves.vectors.emplace_back(k, .2, -.1);
    }
    rirs::GammaRadials radial;
    radial.table.assign(2200, {1., 0.});
    const bool half = !shifted;
    const rirs::GammaProjector pack(waves, radial, 16., .2, true, half, cell.basis);
    rirs::distributed::ProcessGrid shape(rank, ranks, cell.nat, cell.nat);
    shape.block = 3;
    const int rows = shape.prefix(cell.nat, shape.block, shape.ir, shape.nr);
    const int cols = shape.prefix(cell.nat, shape.block, shape.ic, shape.nc);
    std::vector<T> metric;
    const std::vector<T>* empty = nullptr;
    rirs::distributed::project_blocks(g, g.centers, pack, shape, empty, metric);
    ASSERT_EQ(metric.size(), size_t(rows) * cols);
    std::vector<T> adjoint(metric);
    for (T& entry : adjoint) entry *= .31;
    const rirs::Row response = rirs::distributed::project_blocks(g, g.centers, pack, shape, &adjoint, metric);
    const int nf = 3 * cell.nat;
    rirs::Row reference(nf + 9);
    rirs::Row packet(pack.stride());
    for (int j = 0; j < cols; ++j)
        for (int i = 0; i < rows; ++i)
        {
            const int a = shape.global(i, shape.ir, shape.nr);
            const int b = shape.global(j, shape.ic, shape.nc);
            const rirs::Point delta = g.centers[a] - g.centers[b];
            const int pos = i + rows * j;
            rirs::Complex expected = 0.;
            for (size_t k = 0; k < waves.vectors.size(); ++k)
            {
                pack(packet.data(), k);
                const rirs::Point& q = waves.vectors[k];
                const double angle = q * delta;
                const rirs::Complex phase(std::cos(angle), std::sin(angle));
                const double amp = packet[3];
                const rirs::Complex weight = rirs::Complex(adjoint[pos]) * std::conj(phase);
                expected += amp * amp * phase;
                for (int x = 0; x < 3; ++x)
                {
                    reference[3*a+x] += 2 * amp * amp * weight.imag() * q[x];
                    for (int y = 0; y < 3; ++y)
                    {
                        const double trace = x == y ? amp : 0.;
                        reference[nf+3*x+y] -= weight.real() * amp * (2*q[x]*packet[4+y] + trace);
                    }
                }
            }
            if (!shifted) expected.imag(0.);
            EXPECT_NEAR(std::abs(metric[pos] - expected), 0., 1.e-12);
        }
    ASSERT_EQ(response.size(), reference.size());
    for (size_t i = 0; i < response.size(); ++i) EXPECT_NEAR(response[i], reference[i], 1.e-11);
}
}

TEST(DirectFourier, GammaMetricAndAdjointMatchScalarProjection)
{
    compare_scalar_projection<double>(false);
}

TEST(DirectFourier, ShiftedDefectAndAdjointMatchComplexProjection)
{
    compare_scalar_projection<rirs::Complex>(true);
}

TEST(DirectFourier, OverlappingOrderedNeighborsMatchDenseProjectionAcrossChunks)
{
    int rank;
    int ranks;
    BlacsConnector::pinfo(rank, ranks);
    int devices = 0;
    ASSERT_EQ(cudaGetDeviceCount(&devices), cudaSuccess);
    ASSERT_GT(devices, 0);
    const int device = rank % devices;
    ASSERT_EQ(cudaSetDevice(device), cudaSuccess);
    OneOrbitalCell cell;
    cell.nat = 5;
    rirs::LinearLayout layout;
    layout.rank = rank;
    layout.ranks = ranks;
    layout.blocks.resize(cell.nat);
    layout.q_nbrs.resize(cell.nat);
    for (int a = 0; a < cell.nat; ++a)
    {
        cell.iat2ia[a] = a;
        cell.atoms[0].tau[a] = rirs::Point(.67*a, .22*a, .31*a);
        layout.blocks[a].atoms = {a};
        layout.blocks[a].ncols = 1;
        layout.q_nbrs[a] = {(a+1)%cell.nat, a, (a+cell.nat-1)%cell.nat};
        if (a % ranks == rank) layout.local_blocks.push_back(a);
    }
    rirs::RadialTable table;
    table.sphere.radius = 12.;
    table.sphere.reference = cell.latvec;
    table.radial.table.assign(4100, {1., 0.});
    table.split.omega = .2;
    rirs::linear::SparseBlocks sparse;
    rirs::linear::sparse_fourier(cell, cell, layout, &sparse, nullptr, false, table);
    const rirs::distributed::ProcessGrid single(0, 1, cell.nat, cell.nat);
    const rirs::Row dense = rirs::distributed_fourier(cell, cell, single, nullptr, false, table);
    rirs::Row adjoint(dense.size());
    ASSERT_EQ(sparse.size(), layout.local_blocks.size());
    for (size_t lg = 0; lg < sparse.size(); ++lg)
    {
        const int a = layout.local_blocks[lg];
        ASSERT_EQ(sparse[lg].size(), layout.q_nbrs[a].size());
        for (size_t k = 0; k < sparse[lg].size(); ++k)
        {
            const int b = layout.q_nbrs[a][k];
            const size_t pos = a + cell.nat * b;
            ASSERT_EQ(sparse[lg][k].size(), 1u);
            EXPECT_NEAR(sparse[lg][k][0], dense[pos], 1.e-12);
            adjoint[pos] = sparse[lg][k][0];
        }
    }
    const rirs::Row response = rirs::linear::sparse_fourier(cell, cell, layout, nullptr, &sparse, true, table);
    const rirs::Row reference = rirs::distributed_fourier(cell, cell, single, &adjoint, true, table);
    ASSERT_EQ(response.size(), reference.size());
    for (size_t i = 0; i < response.size(); ++i) EXPECT_NEAR(response[i], reference[i], 1.e-10);
}
