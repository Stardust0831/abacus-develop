#ifndef ABACUS_RIRS_LINEAR_GRID_H
#define ABACUS_RIRS_LINEAR_GRID_H
#include "becke_sampling.h"
#include "fine.h"
#include "linear_sparse_x.h"

namespace rirs
{
namespace linear
{
// Use exactly the same AO support for D exchange and the forward,
// reverse and ionic contractions, including boundary images.
struct GridSupport
{
    Row points;
    double radius = 0.;
    std::vector<int> rows;
    std::vector<int> columns;
    std::vector<int> row_offsets;
    std::vector<int> column_offsets;

    template <class Multiply>
    void device_panels(int m, Multiply multiply) const
    {
        const size_t count = columns.size();
        const int height = row_offsets.back();
        if (height == 0)
        {
            return;
        }
        const size_t capacity = std::min<size_t>(1u << 27, size_t(m) * m / 2);
        const int limit = static_cast<int>(capacity / height);
        column_panels(column_offsets, 0, count, limit, multiply);
    }

    void upload(
        const DensityBlocks &d,
        size_t first,
        size_t last,
        Buffer &device) const
    {
        const int height = row_offsets.back();
        const int limit = transfer_columns(height);
        const size_t count = size_t(height) * (column_offsets[last] - column_offsets[first]);
        device.reserve(count);
        Row panel;
        column_panels(
            column_offsets, first, last, limit,
            [&](size_t begin, size_t end, int width)
            {
                d.pack(rows, row_offsets, columns, column_offsets, begin, end, panel);
                double *dst = device.data + size_t(height) * (column_offsets[begin] - column_offsets[first]);
                const size_t length = size_t(height) * width;
                distributed::upload(dst, panel.data(), length);
            });
    }

    static void offsets(const Geometry &g, const std::vector<int> &atoms, std::vector<int> &offset)
    {
        offset.push_back(0);
        for (int a : atoms)
        {
            offset.push_back(offset.back() + g.width(a));
        }
    }

    void map_columns(const Geometry &g, std::vector<int> &indices, std::vector<bool> &active) const
    {
        for (size_t k = 0; k < columns.size(); ++k)
        {
            const int b = columns[k];
            active[b] = true;
            for (int l = 0; l < g.width(b); ++l)
            {
                indices[g.ao[b] + l] = column_offsets[k] + l;
            }
        }
    }

    std::vector<int> map_rows(int nat) const
    {
        std::vector<int> indices(nat, -1);
        for (size_t k = 0; k < rows.size(); ++k)
        {
            indices[rows[k]] = row_offsets[k];
        }
        return indices;
    }
};

inline void prepare_grid(
    const Geometry &g,
    double cutoff,
    const LinearLayout &layout,
    const SparseX &sx,
    std::vector<GridSupport> &quad_cache,
    AtomPairs &products)
{
    const GridPlan &plan = grid_plan();
    QuadratureLibrary work;
    work.open(std::getenv("RIRS_LIB"));
    BeckeSampling becke(work.lib.get(), plan, false);
    std::vector<RadialShells> quadrature;
    for (const std::string &element : g.species)
    {
        const bool scaled = plan.pruned || plan.map >= GridPlan::m4;
        const double bragg = scaled ? bragg_bohr(element) : 0.0;
        quadrature.emplace_back(plan, g.grid_radius, bragg);
    }
    const Points centers = LinearLayout::unit_centers(g);
    const double bin = std::max(cutoff, 4.0);
    const ImageCells cells(g.centers, bin);
    quad_cache.resize(layout.nat);
    for (int c : layout.local_atoms)
    {
        GridSupport &domain = quad_cache[c];
        Row &pts = domain.points;
        const Point &center = centers[c];
        const PartitionSites sites(g, c, center, plan);
        const RadialShells &shells = quadrature[g.type[c]];
        if (becke.prepare(sites))
        {
            becke.weights(plan, shells, center, false, pts);
        }
        else
        {
            std::vector<Row> rings(plan.nr);
#pragma omp parallel for schedule(dynamic)
            for (int j = 0; j < plan.nr; ++j)
            {
                const RadialShell &shell = shells[j];
                const double r = shell.radius;
                PartitionPoint sample;
                for (int k = 0; k < shell.count; ++k)
                {
                    const Point q = center + r * shell.rule->get_grid_coor()[k];
                    const double part = sample.weight<3>(sites, q, layout.nat, 0.0, nullptr);
                    const double w = part * shell.dr * r * r * shell.rule->get_weight()[k];
                    if (!(std::abs(w) > plan.cut))
                    {
                        continue;
                    }
                    rings[j].insert(rings[j].end(), {q.x, q.y, q.z, w});
                }
            }
            for (const Row &ring : rings)
            {
                pts.insert(pts.end(), ring.begin(), ring.end());
            }
        }
        if (pts.empty())
        {
            continue;
        }
        double &radius = domain.radius;
        for (size_t q = 0; q < pts.size(); q += 4)
        {
            const Point sample(pts[q], pts[q + 1], pts[q + 2]);
            const double distance = (sample - center).norm();
            radius = std::max(radius, distance);
        }
        const double reach = radius + cutoff + 1e-9;
        domain.columns = LinearLayout::unique_atoms_within(g, cells, center, reach);
        std::vector<int> &rows = domain.rows;
        for (int blk : layout.quad_nbrs[c])
        {
            for (int a : layout.blocks[blk].atoms)
            {
                const std::vector<int> &neighbors = sx.atoms[a].nbr_atoms;
                rows.insert(rows.end(), neighbors.begin(), neighbors.end());
            }
        }
        std::sort(rows.begin(), rows.end());
        rows.erase(std::unique(rows.begin(), rows.end()), rows.end());
        GridSupport::offsets(g, domain.rows, domain.row_offsets);
        GridSupport::offsets(g, domain.columns, domain.column_offsets);
        products.include(rows, domain.columns);
    }
}

} // namespace linear
} // namespace rirs
#endif
