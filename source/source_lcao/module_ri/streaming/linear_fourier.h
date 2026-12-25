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
                                  const double*, const double*, double*, double*, double*, bool, bool, bool, int);
        Sample sample = reinterpret_cast<Sample>(dlsym(library, "gamma_samples"));
        Contract contract = reinterpret_cast<Contract>(dlsym(library, "gamma_span"));
        if (!sample || !contract) throw std::runtime_error("RI-RS requires updated gamma quadrature kernels");
        struct NeighborMetric
        {
            int rows = 0;
            int cols = 0;
            int first = 0;
            std::vector<int> order;
            std::vector<std::pair<int, int>> spans;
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
            std::vector<std::vector<int>> consumers(layout.blocks.size());
            std::vector<int> active;
            std::deque<NeighborMetric> tiles;
            size_t resident = size_t(chunk) * stride;
            int max_rows = 0;
            size_t covered = 0;
            for (int lg = start; lg < nlocal; ++lg)
            {
                const int block = layout.local_blocks[lg];
                const std::vector<int>& neighbors = layout.q_nbrs[block];
                const int rows = layout.blocks[block].ncols;
                int cols = 0;
                size_t orbitals = covered;
                for (int neighbor : neighbors)
                {
                    cols += layout.blocks[neighbor].ncols;
                    if (consumers[neighbor].empty()) orbitals += layout.blocks[neighbor].ncols;
                }
                const size_t next = resident + size_t(rows) * cols;
                const int row_cap = std::max(max_rows, rows);
                const size_t scratch = 2 * chunk * (orbitals + row_cap);
                if (!tiles.empty() && next + scratch + 6 * orbitals > budget) break;
                resident = next;
                max_rows = row_cap;
                covered = orbitals;
                for (int neighbor : neighbors)
                {
                    if (consumers[neighbor].empty()) active.push_back(neighbor);
                    consumers[neighbor].push_back(lg);
                }
                tiles.emplace_back();
                tiles.back().rows = rows;
                tiles.back().cols = cols;
            }
            // Adjacent blocks with the same owners form a single GEMM operand.
            // Each column of chi is sampled once, with no per-wave gather.
            std::stable_sort(active.begin(), active.end(), [&](int a, int b) {
                return consumers[a] < consumers[b];
            });
            Row descriptors;
            std::vector<int> offset(layout.blocks.size());
            for (int id : active)
            {
                offset[id] = descriptors.size() / 6;
                for (int atom : layout.blocks[id].atoms)
                    for (int j = 0; j < g.naux(atom); ++j)
                        describe(descriptors, g.centers[atom], atom, j);
            }
            int local = start;
            for (NeighborMetric& tile : tiles)
            {
                const int block = layout.local_blocks[local];
                tile.first = offset[block];
                const std::vector<int>& neighbors = layout.q_nbrs[block];
                for (int j = 0; j < int(neighbors.size()); ++j) tile.order.push_back(j);
                std::sort(tile.order.begin(), tile.order.end(), [&](int i, int j) {
                    return offset[neighbors[i]] < offset[neighbors[j]];
                });
                const size_t elements = size_t(tile.rows) * tile.cols;
                Row packed;
                if (adjoint) packed.reserve(elements);
                for (int j : tile.order)
                {
                    const int id = neighbors[j];
                    const int first = offset[id];
                    if (tile.spans.empty() || tile.spans.back().second != first)
                        tile.spans.emplace_back(first, first);
                    tile.spans.back().second += layout.blocks[id].ncols;
                    if (adjoint)
                    {
                        const Row& part = (*adjoint)[local][j];
                        packed.insert(packed.end(), part.begin(), part.end());
                    }
                }
                if (adjoint) tile.metric.load(packed);
                else tile.metric.reserve(elements);
                ++local;
            }
            const int columns = descriptors.size() / 6;
            const size_t memory = 2 * size_t(chunk);
            Buffer maps;
            Buffer chi;
            Buffer back;
            Buffer waves_dev;
            maps.load(descriptors);
            chi.reserve(memory * columns);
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
                {
                    const double* rowmap = maps.data + size_t(6) * tile.first;
                    const double* left = chi.data + tile.first;
                    double* metric = tile.metric.data;
                    for (const std::pair<int, int>& span : tile.spans)
                    {
                        const int cols = span.second - span.first;
                        const double* right = chi.data + span.first;
                        const bool reset = &span == &tile.spans.front();
                        const bool finish = &span == &tile.spans.back();
                        contract(h, tile.rows, cols, count, stride, waves_dev.data, rowmap, columns,
                                 left, right, metric, back.data, gradient.data, init, reset, finish, stress_offset);
                        metric += size_t(tile.rows) * cols;
                    }
                }
            }
            if (!adjoint)
            {
                int lg = start;
                for (const NeighborMetric& tile : tiles)
                {
                    Row packed_v(size_t(tile.rows) * tile.cols);
                    distributed::download(packed_v.data(), tile.metric.data, packed_v.size());
                    size_t offset = 0;
                    for (int j : tile.order)
                    {
                        Row& part = (*v_out)[lg][j];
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
