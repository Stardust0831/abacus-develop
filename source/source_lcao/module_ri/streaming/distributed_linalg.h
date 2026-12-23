#ifndef RIRS_DISTRIBUTED_LINALG_H
#define RIRS_DISTRIBUTED_LINALG_H

#include "distributed_matrix.h"

namespace rirs
{
namespace distributed
{
struct Workspace
{
    Buffer device;
    Buffer info;
    std::vector<char> host;
    size_t wd = 0;
    size_t wh = 0;

    void allocate()
    {
        device.reserve((wd + 7) / 8);
        host.resize(wh);
    }

    int* status()
    {
        info.reserve(1);
        return reinterpret_cast<int*>(info.data);
    }

    void verify(Grid& grid, const char* operation)
    {
        grid.sync();
        int code = -1;
        check(cudaMemcpy(&code, status(), sizeof(code), cudaMemcpyDeviceToHost), "solver info");
        check(code, operation);
    }
};

inline void product(Matrix& c, const Matrix& a, const Matrix& b,
                    cublasOperation_t ta, cublasOperation_t tb, double alpha, double beta)
{
    const int m = ta == CUBLAS_OP_N ? a.m : a.n;
    const int k = ta == CUBLAS_OP_N ? a.n : a.m;
    const int n = tb == CUBLAS_OP_N ? b.n : b.m;
    const int inner = tb == CUBLAS_OP_N ? b.m : b.n;
    if (m != c.m || n != c.n || k != inner)
    {
        throw std::invalid_argument("RI-RS distributed GEMM shape");
    }
    Workspace w;
    cublasMpHandle_t h = c.grid.handles.cublasmp_handle;
    check(cublasMpGemm_bufferSize(h, ta, tb, m, n, k, &alpha, a.ptr(), 1, 1, a.blas,
                                  b.ptr(), 1, 1, b.blas, &beta, c.ptr(), 1, 1, c.blas,
                                  CUBLAS_COMPUTE_64F, &w.wd, &w.wh), "GEMM size");
    w.allocate();
    check(cublasMpGemm(h, ta, tb, m, n, k, &alpha, a.ptr(), 1, 1, a.blas,
                       b.ptr(), 1, 1, b.blas, &beta, c.ptr(), 1, 1, c.blas,
                       CUBLAS_COMPUTE_64F, w.device.data, w.wd, w.host.data(), w.wh), "GEMM");
    c.grid.sync();
}

inline void factor(Matrix& a, const char* operation)
{
    Workspace w;
    cusolverMpHandle_t h = a.grid.handles.cusolvermp_handle;
    check(cusolverMpPotrf_bufferSize(h, CUBLAS_FILL_MODE_LOWER, a.m, a.ptr(), 1, 1, a.solver,
                                     CUDA_R_64F, &w.wd, &w.wh), "POTRF size");
    w.allocate();
    check(cusolverMpPotrf(h, CUBLAS_FILL_MODE_LOWER, a.m, a.ptr(), 1, 1, a.solver,
                          CUDA_R_64F, w.device.data, w.wd, w.host.data(), w.wh, w.status()), "POTRF");
    w.verify(a.grid, operation);
}

// For V = L L^T, T = L^-T is a full-rank whitening factor (T T^T = V^-1).
// No metric cutoff. V and T are the only large allocations during TRSM.
inline void whiten(Matrix& v, Row& local)
{
    factor(v, "V is not positive definite");
    Matrix t(v.grid, v.m, v.n);
    local.assign(t.elements, 0.);
    for (int j = 0; j < t.cols; ++j)
    {
        const int d = t.col(j);
        if (d / block % t.grid.nr == t.grid.ir)
        {
            const int i = d / block / t.grid.nr * block + d % block;
            local[i + size_t(j) * t.rows] = 1.;
        }
    }
    t.load(local);
    const double alpha = 1.;
    cublasMpHandle_t h = v.grid.handles.cublasmp_handle;
    Workspace w;
    check(cublasMpTrsm_bufferSize(h, CUBLAS_SIDE_LEFT, CUBLAS_FILL_MODE_LOWER, CUBLAS_OP_T,
                                  CUBLAS_DIAG_NON_UNIT, t.m, t.n, &alpha, v.ptr(), 1, 1, v.blas,
                                  t.ptr(), 1, 1, t.blas, CUBLAS_COMPUTE_64F, &w.wd, &w.wh),
          "metric TRSM size");
    if (!v.grid.rank)
    {
        std::printf("V_CHOLESKY,%d,%zu,%zu,%zu\n", v.m, v.elements, w.wd, w.wh);
    }
    w.allocate();
    check(cublasMpTrsm(h, CUBLAS_SIDE_LEFT, CUBLAS_FILL_MODE_LOWER, CUBLAS_OP_T,
                       CUBLAS_DIAG_NON_UNIT, t.m, t.n, &alpha, v.ptr(), 1, 1, v.blas,
                       t.ptr(), 1, 1, t.blas, CUBLAS_COMPUTE_64F, w.device.data, w.wd,
                       w.host.data(), w.wh), "metric TRSM");
    v.grid.sync();
    t.save(local);
}

inline void rescale(Matrix& b, const Row& scale)
{
    b.transform([&](double* panel, int, int width) {
        #pragma omp parallel for
        for (int j = 0; j < width; ++j)
        {
            for (int i = 0; i < b.rows; ++i)
            {
                panel[i + size_t(j) * b.rows] *= scale[i];
            }
        }
    });
}

inline void solve(const Matrix& a, Matrix& b, const Row& scale)
{
    rescale(b, scale);
    cusolverMpHandle_t h = a.grid.handles.cusolvermp_handle;
    Workspace w;
    check(cusolverMpPotrs_bufferSize(h, CUBLAS_FILL_MODE_LOWER, a.m, b.n, a.ptr(), 1, 1, a.solver,
                                     b.ptr(), 1, 1, b.solver, CUDA_R_64F, &w.wd, &w.wh), "full POTRS size");
    const size_t full_bytes = w.wd;
    const bool full = full_bytes <= (size_t(1) << 30) && !std::getenv("RIRS_STRIPE_SOLVE");
    const int width = full ? b.n : stripe;
    const double start = MPI_Wtime();
    for (int j = 0; j < b.n; j += width)
    {
        const int nrhs = std::min(width, b.n - j);
        const int col = j + 1;
        check(cusolverMpPotrs_bufferSize(h, CUBLAS_FILL_MODE_LOWER, a.m, nrhs, a.ptr(), 1, 1, a.solver,
                                         b.ptr(), 1, col, b.solver, CUDA_R_64F, &w.wd, &w.wh), "POTRS size");
        w.allocate();
        check(cusolverMpPotrs(h, CUBLAS_FILL_MODE_LOWER, a.m, nrhs, a.ptr(), 1, 1, a.solver,
                              b.ptr(), 1, col, b.solver, CUDA_R_64F, w.device.data, w.wd,
                              w.host.data(), w.wh, w.status()), "POTRS");
        w.verify(a.grid, "RI-RS triangular solve");
    }
    if (!a.grid.rank)
        std::printf("RI_POTRS,%d,%d,%d,%zu,%.9g\n", a.m, b.n, width, full_bytes, MPI_Wtime() - start);
    rescale(b, scale);
}
}
}
#endif
