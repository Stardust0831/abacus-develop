#ifndef ABACUS_RIRS_LINEAR_SCHWARZ_H
#define ABACUS_RIRS_LINEAR_SCHWARZ_H

#include "linear_fourier.h"
#include "local_solver.h"

namespace rirs
{
namespace linear
{
struct BlockSchwarz
{
    SparseBlocks v_blocks;
    Buffer v_pool_persistent;
    std::vector<std::vector<size_t>> v_off_persistent;
    bool v_on_gpu = false;
    std::vector<Row> lv_host;

    void factor_v_diagonals(const LinearLayout &layout)
    {
        const int nlocal = static_cast<int>(layout.local_blocks.size());
        lv_host.resize(nlocal);
        v_off_persistent.assign(nlocal, std::vector<size_t>());
        size_t v_total = 0;
        LocalSolver solver;
        Buffer work;
        for (int lg = 0; lg < nlocal; ++lg)
        {
            const int blk_g = layout.local_blocks[lg];
            const std::vector<int> &nbrs = layout.q_nbrs[blk_g];
            const size_t diag_k = static_cast<size_t>(std::lower_bound(nbrs.begin(), nbrs.end(), blk_g) - nbrs.begin());
            const int p_g = layout.blocks[blk_g].ncols;
            work.load(v_blocks[lg][diag_k]);
            solver.factor(CUBLAS_FILL_MODE_LOWER, p_g, work.data, "RI-RS linear V diagonal Cholesky");
            lv_host[lg].resize(size_t(p_g) * p_g);
            distributed::download(lv_host[lg].data(), work.data, lv_host[lg].size());
            v_off_persistent[lg].resize(v_blocks[lg].size());
            for (size_t k = 0; k < v_blocks[lg].size(); ++k)
            {
                v_off_persistent[lg][k] = v_total;
                v_total += v_blocks[lg][k].size();
            }
        }
        work.clear();
        size_t free_mem = 0;
        size_t total_mem = 0;
        cudaMemGetInfo(&free_mem, &total_mem);
        const size_t v_bytes = v_total * sizeof(double);
        if (v_total > 0 && v_bytes * 3 < free_mem)
        {
            v_pool_persistent.reserve(v_total);
            for (int lg = 0; lg < nlocal; ++lg)
            {
                for (size_t k = 0; k < v_blocks[lg].size(); ++k)
                {
                    distributed::upload(
                        v_pool_persistent.data + v_off_persistent[lg][k], v_blocks[lg][k].data(),
                        v_blocks[lg][k].size());
                }
            }
            v_on_gpu = true;
            SparseBlocks().swap(v_blocks);
        }
    }

    static void apply_preconditioner(
        cublasHandle_t blas,
        LocalSolver &solver,
        const LinearLayout &layout,
        const double *lq_pool,
        const std::vector<size_t> &lq_off,
        const double *lv_pool,
        const std::vector<size_t> &lv_off,
        const Row &r_local,
        Row &z_local,
        Buffer &buf_a,
        Buffer &buf_b)
    {
        const double one = 1.0;
        const double zero = 0.0;
        const int nlocal = static_cast<int>(layout.local_blocks.size());
        size_t pos = 0;
        for (int lg = 0; lg < nlocal; ++lg)
        {
            const int blk_g = layout.local_blocks[lg];
            const int ng = layout.blocks[blk_g].nrows;
            const int pg = layout.blocks[blk_g].ncols;
            const size_t area = size_t(ng) * pg;
            buf_a.reserve(area);
            buf_b.reserve(area);
            distributed::upload(buf_a.data, r_local.data() + pos, area);
            double *lq_ptr = const_cast<double *>(lq_pool + lq_off[lg]);
            double *lv_ptr = const_cast<double *>(lv_pool + lv_off[lg]);
            solver.solve(CUBLAS_FILL_MODE_LOWER, ng, pg, lq_ptr, buf_a.data);
            if (cublasDgeam(
                    blas, CUBLAS_OP_T, CUBLAS_OP_N, pg, ng, &one, buf_a.data, ng, &zero, buf_b.data, pg, buf_b.data,
                    pg) != CUBLAS_STATUS_SUCCESS)
            {
                throw std::runtime_error("RI-RS linear precond transpose 1");
            }
            solver.solve(CUBLAS_FILL_MODE_LOWER, pg, ng, lv_ptr, buf_b.data);
            if (cublasDgeam(
                    blas, CUBLAS_OP_T, CUBLAS_OP_N, ng, pg, &one, buf_b.data, pg, &zero, buf_a.data, ng, buf_a.data,
                    ng) != CUBLAS_STATUS_SUCCESS)
            {
                throw std::runtime_error("RI-RS linear precond transpose 2");
            }
            distributed::download(z_local.data() + pos, buf_a.data, area);
            pos += area;
        }
    }
};
} // namespace linear
} // namespace rirs
#endif
