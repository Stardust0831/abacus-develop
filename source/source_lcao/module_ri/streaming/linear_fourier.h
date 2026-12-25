#ifndef ABACUS_RIRS_LINEAR_FOURIER_H
#define ABACUS_RIRS_LINEAR_FOURIER_H

#include "fourier.h"
#include "linear_plan.h"
#include <deque>
#include <dlfcn.h>

namespace rirs
{
namespace linear
{
// Sparse neighbor-block metric storage for locally-owned blocks g.
// blocks[local_g][k] holds the column-major p_g x p_h matrix for h = layout.q_nbrs[g][k].
typedef std::vector<std::vector<Row>> SparseBlocks;

template<class CV, class Cell>
Row sparse_fourier(CV& cv, const Cell& cell, const LinearLayout& layout,
                   SparseBlocks* v_out, const SparseBlocks* adjoint,
                   bool strain, RadialTable& table)
{
    Geometry g(cell, cv);
    typedef typename std::decay<decltype(cv.raw_basis(false))>::type AuxBasis;
    const AuxBasis& basis = cv.raw_basis(false);
    const Point origin;
    const GammaWaves waves = table.sample(basis, g.lattice, origin, true);
    const GammaProjector pack(waves, table.radial, cell.omega, table.split, strain, true, basis);
    const int nat = cell.nat;
    for (int a = 0; a < nat; ++a)
    {
        g.images.push_back({a, {0, 0, 0}});
        const Point center = cell.lat0 * cell.atoms[g.type[a]].tau[cell.iat2ia[a]];
        g.centers.push_back(center);
    }

    const int nlocal = static_cast<int>(layout.local_blocks.size());
    if (v_out)
    {
        v_out->resize(nlocal);
        for (int lg = 0; lg < nlocal; ++lg)
        {
            const int blk_g = layout.local_blocks[lg];
            const int rows = layout.blocks[blk_g].ncols;
            const std::vector<int>& nbrs = layout.q_nbrs[blk_g];
            (*v_out)[lg].resize(nbrs.size());
            for (size_t k = 0; k < nbrs.size(); ++k)
            {
                const int cols = layout.blocks[nbrs[k]].ncols;
                (*v_out)[lg][k].assign(size_t(rows) * cols, 0.0);
            }
        }
    }

    const double begin = grid_seconds();
    const int stride = pack.stride();
    const int nf = dimension(3 * size_t(nat));
    QuadratureLibrary workspace;
    workspace.open(std::getenv("RIRS_LIB"));
    void* library = workspace.lib.get();
    cublasHandle_t h = workspace.handle;

    const std::function<void(Row&, const Point&, int, int)> describe =
        [&](Row& descriptors, const Point& c, int a, int l) {
            const int ch = pack.initial[g.type[a]] + l;
            descriptors.insert(descriptors.end(),
                               {c.x, c.y, c.z, M_PI * pack.harmonics[ch].l / 2.0, double(ch), double(a)});
        };

    Row result;
    {
        using Sample = void (*)(int, int, int, const double*, const double*, double*);
        using Contract = void (*)(cublasHandle_t, int, int, int, int, const double*, const double*, int,
                                  const double*, const double*, double*, double*, double*, double*, double*, bool, int);
        Sample sample = reinterpret_cast<Sample>(dlsym(library, "gamma_samples"));
        Contract contract = reinterpret_cast<Contract>(dlsym(library, "gamma_neighbors"));
        if (!sample || !contract) throw std::runtime_error("RI-RS requires updated gamma quadrature kernels");
        struct NeighborMetric
        {
            int rows = 0;
            int cols = 0;
            Buffer indices;
            Buffer orbitals;
            Buffer metric;
        };
        Buffer gradient;
        if (adjoint)
        {
            result.assign(size_t(nf) + (strain ? 9 : 0), 0.0);
            gradient.load(result);
        }
        const int stress_offset = strain ? nf : 0;
        const int chunk = 1024;
        size_t free_bytes = 0;
        size_t total = 0;
        if (cudaMemGetInfo(&free_bytes, &total) != cudaSuccess)
            throw std::runtime_error("RI-RS sparse metric memory query");
        const size_t budget = free_bytes / (2 * sizeof(double));
        for (int start = 0; start < nlocal;)
        {
            // Keep the sum of resident sparse tiles bounded. The orbital
            // union is indexed by physical column, never by species alone.
            std::vector<int> slots(g.aux.back(), -1);
            Row descriptors;
            std::deque<NeighborMetric> tiles;
            size_t resident = 0;
            int max_rows = 0;
            int max_cols = 0;
            for (int lg = start; lg < nlocal; ++lg)
            {
                const int block = layout.local_blocks[lg];
                const BlockInfo& left_block = layout.blocks[block];
                const std::vector<int>& neighbors = layout.q_nbrs[block];
                const int rows = left_block.ncols;
                int cols = 0;
                for (int neighbor : neighbors) cols += layout.blocks[neighbor].ncols;
                const size_t elements = size_t(rows) * cols;
                const size_t next = resident + elements + size_t(7) * rows + cols;
                const int row_cap = std::max(max_rows, rows);
                const int col_cap = std::max(max_cols, cols);
                const size_t bound = descriptors.size() / 6 + rows + cols;
                const size_t orbitals = std::min(bound, slots.size());
                const size_t scratch = 2 * chunk * (orbitals + 2 * row_cap + col_cap);
                if (!tiles.empty() && next + scratch + 6 * orbitals > budget) break;
                resident = next;
                max_rows = row_cap;
                max_cols = col_cap;
                Row indices;
                Row rowmap;
                for (int side = -1; side < int(neighbors.size()); ++side)
                {
                    const int id = side < 0 ? block : neighbors[side];
                    for (int atom : layout.blocks[id].atoms)
                        for (int j = 0; j < g.naux(atom); ++j)
                        {
                            int& slot = slots[g.aux[atom] + j];
                            if (slot < 0)
                            {
                                slot = descriptors.size() / 6;
                                describe(descriptors, g.centers[atom], atom, j);
                            }
                            indices.push_back(slot);
                            if (side < 0) describe(rowmap, g.centers[atom], atom, j);
                        }
                }
                tiles.emplace_back();
                NeighborMetric& tile = tiles.back();
                tile.rows = rows;
                tile.cols = cols;
                tile.orbitals.load(rowmap);
                tile.indices.load(indices);
                if (adjoint)
                {
                    Row packed;
                    packed.reserve(elements);
                    for (const Row& part : (*adjoint)[lg])
                        packed.insert(packed.end(), part.begin(), part.end());
                    tile.metric.load(packed);
                }
                else tile.metric.reserve(elements);
            }
            const int columns = descriptors.size() / 6;
            const size_t memory = 2 * size_t(chunk);
            Buffer maps;
            Buffer chi;
            Buffer left;
            Buffer right;
            Buffer back;
            Buffer waves_dev;
            maps.load(descriptors);
            chi.reserve(memory * columns);
            left.reserve(memory * max_rows);
            right.reserve(memory * max_cols);
            if (adjoint) back.reserve(memory * max_rows);
            Row packet;
            const size_t wave_count = waves.vectors.size();
            for (size_t first = 0; first < wave_count; first += chunk)
            {
                const int count = std::min<size_t>(chunk, wave_count - first);
                packet.resize(size_t(count) * stride);
                #pragma omp parallel for
                for (int k = 0; k < count; ++k)
                    pack(packet.data() + size_t(k) * stride, first + k);
                waves_dev.load(packet);
                sample(columns, count, stride, waves_dev.data, maps.data, chi.data);
                const bool init = first == 0;
                for (NeighborMetric& tile : tiles)
                    contract(h, tile.rows, tile.cols, count, stride, waves_dev.data, tile.orbitals.data,
                             columns, tile.indices.data, chi.data, left.data, right.data, tile.metric.data,
                             back.data, gradient.data, init, stress_offset);
            }
            if (!adjoint)
            {
                int lg = start;
                for (const NeighborMetric& tile : tiles)
                {
                    Row packed_v(size_t(tile.rows) * tile.cols);
                    distributed::download(packed_v.data(), tile.metric.data, packed_v.size());
                    size_t offset = 0;
                    for (Row& part : (*v_out)[lg])
                    {
                        std::copy_n(packed_v.data() + offset, part.size(), part.data());
                        offset += part.size();
                    }
                    ++lg;
                }
            }
            start += tiles.size();
        }
        if (adjoint) distributed::download(result.data(), gradient.data, result.size());
    }

    if (strain && adjoint && !table.split.omega)
    {
        Row monopoles(g.aux.back());
        Row packet(pack.stride());
        pack(packet.data(), 0);
        for (int a = 0; a < nat; ++a)
        {
            const double* first = packet.data() + 3 + pack.initial[g.type[a]];
            std::copy_n(first, g.naux(a), monopoles.data() + g.aux[a]);
        }
        double weight = 0.0;
        for (int lg = 0; lg < nlocal; ++lg)
        {
            const int blk_g = layout.local_blocks[lg];
            const BlockInfo& info_g = layout.blocks[blk_g];
            const std::vector<int>& nbrs = layout.q_nbrs[blk_g];
            const int ld = info_g.ncols;
            for (size_t k = 0; k < nbrs.size(); ++k)
            {
                const BlockInfo& info_h = layout.blocks[nbrs[k]];
                const Row& mat = (*adjoint)[lg][k];
                for (size_t ia = 0; ia < info_g.atoms.size(); ++ia)
                {
                    const int a = info_g.atoms[ia];
                    for (size_t ib = 0; ib < info_h.atoms.size(); ++ib)
                    {
                        const int b = info_h.atoms[ib];
                        for (int j = 0; j < g.naux(b); ++j)
                        {
                            const double mb = monopoles[g.aux[b] + j];
                            if (!mb) continue;
                            for (int i = 0; i < g.naux(a); ++i)
                                weight += mat[info_g.col_off[ia] + i + size_t(info_h.col_off[ib] + j) * ld]
                                          * monopoles[g.aux[a] + i] * mb;
                        }
                    }
                }
            }
        }
        for (int i = 0; i < 9; ++i)
            result[size_t(nf) + i] += weight * table.split.zero.strain[i] / table.split.zero.value;
    }

    std::printf("RIRS_LINEAR_FOURIER,%d,%d,%.9g\n", layout.rank, int(adjoint != nullptr),
                grid_seconds() - begin);
    return result;
}
} // namespace linear
} // namespace rirs
#endif
