#ifndef ABACUS_RIRS_LINEAR_SPARSE_X_H
#define ABACUS_RIRS_LINEAR_SPARSE_X_H

#include "gpu.h"
#include "linear_fock.h"
#include "linear_plan.h"
#include <algorithm>
#include <stdexcept>
#include <vector>

namespace rirs
{
namespace linear
{
struct IntBuffer
{
    int *data = nullptr;
    size_t capacity = 0;
    IntBuffer() = default;
    IntBuffer(const IntBuffer &) = delete;
    IntBuffer &operator=(const IntBuffer &) = delete;
    ~IntBuffer() { cudaFree(data); }
    void reserve(size_t count)
    {
        if (capacity >= count)
        {
            return;
        }
        cudaFree(data);
        data = nullptr;
        capacity = 0;
        const size_t bytes = checked_product(count, sizeof(int));
        if (cudaMalloc(&data, bytes) != cudaSuccess)
        {
            throw std::bad_alloc();
        }
        capacity = count;
    }
    void load(const std::vector<int> &values)
    {
        if (values.empty())
        {
            return;
        }
        reserve(values.size());
        if (cudaMemcpy(data, values.data(), values.size() * sizeof(int), cudaMemcpyHostToDevice) != cudaSuccess)
        {
            throw std::runtime_error("RI-RS linear int upload failed");
        }
    }
};

struct AtomX
{
    int nrows = 0;
    int ncols = 0;
    std::vector<int> nbr_atoms;
    std::vector<int> col_off;
    Row values;
};

struct SparseX
{
    std::vector<AtomX> atoms;

    template <class Basis>
    void build(
        const Geometry &g,
        const Points &points,
        double cutoff,
        const Basis &basis,
        const LinearLayout &layout,
        const std::vector<bool> &needed)
    {
        const int nat = layout.nat;
        const int alpha = layout.alpha;
        atoms.clear();
        atoms.resize(nat);
        const Points centers = LinearLayout::unit_centers(g);
        const ImageCells cells(g.centers, std::max(cutoff, 4.0));
        const double reach = 2.0 * cutoff + 1e-9;

#pragma omp parallel for schedule(dynamic)
        for (int a = 0; a < nat; ++a)
        {
            if (!needed[a])
            {
                continue;
            }
            AtomX &ax = atoms[a];
            ax.nrows = alpha * g.width(a);
            const int row0 = alpha * g.ao[a];
            double r_pt_max = 0.0;
            for (int r = 0; r < ax.nrows; ++r)
            {
                r_pt_max = std::max(r_pt_max, (points[row0 + r] - centers[a]).norm());
            }
            const std::vector<size_t> img_ids = cells.within(g.centers, centers[a], r_pt_max + cutoff + 1e-9);
            std::vector<size_t> active_imgs;
            active_imgs.reserve(img_ids.size());
            std::vector<int> active_atoms;
            active_atoms.reserve(img_ids.size());
            for (size_t img : img_ids)
            {
                const Point &center_b = g.centers[img];
                bool hit = false;
                for (int r = 0; r < ax.nrows; ++r)
                {
                    if ((points[row0 + r] - center_b).norm() < cutoff)
                    {
                        hit = true;
                        break;
                    }
                }
                if (hit)
                {
                    active_imgs.push_back(img);
                    active_atoms.push_back(g.images[img].first);
                }
            }
            std::sort(active_atoms.begin(), active_atoms.end());
            active_atoms.erase(std::unique(active_atoms.begin(), active_atoms.end()), active_atoms.end());
            ax.nbr_atoms.swap(active_atoms);
            ax.col_off.resize(ax.nbr_atoms.size() + 1, 0);
            for (size_t k = 0; k < ax.nbr_atoms.size(); ++k)
            {
                ax.col_off[k + 1] = ax.col_off[k] + g.width(ax.nbr_atoms[k]);
            }
            ax.ncols = ax.col_off.back();
            ax.values.assign(size_t(ax.nrows) * ax.ncols, 0.0);

            for (size_t img : active_imgs)
            {
                const int b = g.images[img].first;
                const std::vector<int>::const_iterator it =
                    std::lower_bound(ax.nbr_atoms.begin(), ax.nbr_atoms.end(), b);
                const int col0 = ax.col_off[static_cast<size_t>(it - ax.nbr_atoms.begin())];
                const Point &center_b = g.centers[img];
                for (int r = 0; r < ax.nrows; ++r)
                {
                    const Point delta = points[row0 + r] - center_b;
                    if (delta.norm() < cutoff)
                    {
                        evaluate(basis[g.type[b]], delta, ax.values.data() + r + size_t(col0) * ax.nrows, ax.nrows);
                    }
                }
            }
        }
    }
};

// Panels split the free index of each GEMM. Never split its summation
// dimension, including the transposed contraction in the ionic pass.
template <class Multiply>
void column_panels(
    const std::vector<int> &offsets,
    size_t begin,
    size_t end,
    int limit,
    Multiply multiply)
{
    for (size_t first = begin; first < end;)
    {
        size_t last = first + 1;
        while (last < end && offsets[last + 1] - offsets[first] <= limit)
        {
            ++last;
        }
        const int width = offsets[last] - offsets[first];
        multiply(first, last, width);
        first = last;
    }
}

template <class Multiply>
void ao_panels(const std::vector<int> &offsets, Multiply multiply)
{
    const int half = offsets.back() / 2 + offsets.back() % 2;
    const int limit = std::min(2048, half);
    const size_t count = offsets.size() - 1;
    column_panels(offsets, 0, count, limit, multiply);
}

// Limit host transfers to 128 MiB. A wider device panel reuses the same
// uploaded X chunks for multiple transfers without changing GEMM's K axis.
inline int transfer_columns(int rows) { return rows > 0 ? (1 << 24) / rows : 0; }

inline void build_xd_act(
    cublasHandle_t handle,
    const SparseX &sx,
    const std::vector<int> &act_atoms,
    const std::vector<int> &act_row_off,
    int n_act,
    const std::vector<int> &u_map,
    int m_u,
    int m_act,
    const double *d_u_dev,
    Buffer &x_chunk_dev,
    double *xd_act_dev)
{
    const double one = 1.0;
    const double zero = 0.0;
    const int chunk_cap = 2048;
    Row x_chunk;
    for (size_t a_begin = 0; a_begin < act_atoms.size();)
    {
        size_t a_end = a_begin;
        int rows = 0;
        while (a_end < act_atoms.size())
        {
            const int na = sx.atoms[act_atoms[a_end]].nrows;
            if (rows > 0 && rows + na > chunk_cap)
            {
                break;
            }
            rows += na;
            ++a_end;
        }
        x_chunk.assign(size_t(rows) * m_u, 0.0);
        const int base_row = act_row_off[a_begin];
#pragma omp parallel for schedule(dynamic)
        for (size_t idx = a_begin; idx < a_end; ++idx)
        {
            const AtomX &ax = sx.atoms[act_atoms[idx]];
            const int r0 = act_row_off[idx] - base_row;
            for (size_t k = 0; k < ax.nbr_atoms.size(); ++k)
            {
                const int u_col0 = u_map[ax.nbr_atoms[k]];
                const int w = ax.col_off[k + 1] - ax.col_off[k];
                for (int j = 0; j < w; ++j)
                {
                    const double *src = ax.values.data() + size_t(ax.col_off[k] + j) * ax.nrows;
                    double *dst = x_chunk.data() + r0 + size_t(u_col0 + j) * rows;
                    std::copy_n(src, ax.nrows, dst);
                }
            }
        }
        x_chunk_dev.load(x_chunk);
        if (cublasDgemm(
                handle, CUBLAS_OP_N, CUBLAS_OP_N, rows, m_act, m_u, &one, x_chunk_dev.data, rows, d_u_dev, m_u, &zero,
                xd_act_dev + base_row, n_act) != CUBLAS_STATUS_SUCCESS)
        {
            throw std::runtime_error("RI-RS linear xd_act GEMM");
        }
        a_begin = a_end;
    }
}

inline void contract_back_to_h(
    cublasHandle_t handle,
    const SparseX &sx,
    const std::vector<int> &act_atoms,
    const std::vector<int> &act_row_off,
    int n_act,
    const std::vector<int> &u_atoms,
    const std::vector<int> &u_off,
    const std::vector<int> &u_map,
    int m_u,
    const std::vector<int> &ao_atoms,
    const std::vector<int> &ao_off,
    size_t first_col,
    size_t last_col,
    int m_act,
    const double *back_dev,
    Buffer &x_chunk_dev,
    Buffer &h_sub_dev,
    FockBlocks &h_out)
{
    const double two = 2.0;
    const double one = 1.0;
    const double zero = 0.0;
    h_sub_dev.reserve(size_t(m_u) * m_act);
    const int chunk_cap = 2048;
    Row x_chunk;
    bool first = true;
    for (size_t a_begin = 0; a_begin < act_atoms.size();)
    {
        size_t a_end = a_begin;
        int rows = 0;
        while (a_end < act_atoms.size())
        {
            const int na = sx.atoms[act_atoms[a_end]].nrows;
            if (rows > 0 && rows + na > chunk_cap)
            {
                break;
            }
            rows += na;
            ++a_end;
        }
        x_chunk.assign(size_t(rows) * m_u, 0.0);
        const int base_row = act_row_off[a_begin];
#pragma omp parallel for schedule(dynamic)
        for (size_t idx = a_begin; idx < a_end; ++idx)
        {
            const AtomX &ax = sx.atoms[act_atoms[idx]];
            const int r0 = act_row_off[idx] - base_row;
            for (size_t k = 0; k < ax.nbr_atoms.size(); ++k)
            {
                const int u_col0 = u_map[ax.nbr_atoms[k]];
                const int w = ax.col_off[k + 1] - ax.col_off[k];
                for (int j = 0; j < w; ++j)
                {
                    const double *src = ax.values.data() + size_t(ax.col_off[k] + j) * ax.nrows;
                    double *dst = x_chunk.data() + r0 + size_t(u_col0 + j) * rows;
                    std::copy_n(src, ax.nrows, dst);
                }
            }
        }
        x_chunk_dev.load(x_chunk);
        const double beta = first ? zero : one;
        if (cublasDgemm(
                handle, CUBLAS_OP_T, CUBLAS_OP_N, m_u, m_act, rows, &two, x_chunk_dev.data, rows, back_dev + base_row,
                n_act, &beta, h_sub_dev.data, m_u) != CUBLAS_STATUS_SUCCESS)
        {
            throw std::runtime_error("RI-RS linear back-to-H GEMM");
        }
        first = false;
        a_begin = a_end;
    }
    if (first)
    {
        return;
    }
    const int limit = transfer_columns(m_u);
    Row panel;
    column_panels(
        ao_off, first_col, last_col, limit,
        [&](size_t first, size_t last, int width)
        {
            const size_t count = size_t(m_u) * width;
            panel.resize(count);
            const double *src = h_sub_dev.data + size_t(m_u) * (ao_off[first] - ao_off[first_col]);
            const size_t bytes = count * sizeof(double);
            if (cudaMemcpy(panel.data(), src, bytes, cudaMemcpyDeviceToHost) != cudaSuccess)
            {
                throw std::runtime_error("RI-RS linear H submatrix download");
            }
            h_out.accumulate(u_atoms, u_off, ao_atoms, ao_off, first, last, panel.data());
        });
}
} // namespace linear
} // namespace rirs
#endif
