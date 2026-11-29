#include "rirs_gpu.h"

#include <cublas_v2.h>
#include <cuda_runtime.h>

#include <stdexcept>
#include <string>

namespace RI_RS
{
namespace
{
void check_cuda(cudaError_t status)
{
    if (status != cudaSuccess)
    {
        throw std::runtime_error(std::string("RI-RS CUDA: ") + cudaGetErrorString(status));
    }
}

void check_blas(cublasStatus_t status)
{
    if (status != CUBLAS_STATUS_SUCCESS)
    {
        throw std::runtime_error("RI-RS cuBLAS failure: " + std::to_string(static_cast<int>(status)));
    }
}

class DeviceBuffer
{
  public:
    explicit DeviceBuffer(std::size_t count)
    {
        const std::size_t bytes = sizeof(double) * count;
        check_cuda(cudaMalloc(&data_, bytes));
    }
    ~DeviceBuffer() { cudaFree(data_); }
    DeviceBuffer(const DeviceBuffer &) = delete;
    DeviceBuffer &operator=(const DeviceBuffer &) = delete;
    double *data() const { return data_; }

  private:
    double *data_ = nullptr;
};

class BlasHandle
{
  public:
    BlasHandle() { check_blas(cublasCreate(&handle_)); }
    ~BlasHandle() { cublasDestroy(handle_); }
    BlasHandle(const BlasHandle &) = delete;
    BlasHandle &operator=(const BlasHandle &) = delete;
    cublasHandle_t get() const { return handle_; }

  private:
    cublasHandle_t handle_ = nullptr;
};

__global__ void multiply_interaction(double *product, const double *interaction, std::size_t size)
{
    const std::size_t index = static_cast<std::size_t>(blockIdx.x) * blockDim.x + threadIdx.x;
    if (index < size)
    {
        product[index] *= interaction[index];
    }
}
} // namespace

std::vector<double> exchange_gpu(
    int nao,
    int ngrid,
    int first,
    int count,
    const std::vector<double> &orbitals,
    const std::vector<double> &interaction,
    const std::vector<double> &density)
{
    if (nao <= 0 || ngrid <= 0 || first < 0 || count < 0 || first > ngrid || count > ngrid - first ||
        orbitals.size() != static_cast<std::size_t>(nao) * ngrid ||
        interaction.size() != static_cast<std::size_t>(count) * ngrid ||
        density.size() != static_cast<std::size_t>(nao) * nao)
    {
        throw std::invalid_argument("RI-RS: invalid GPU contraction dimensions");
    }
    std::vector<double> exchange(density.size(), 0.0);
    if (count == 0)
    {
        return exchange;
    }
    // RAII also releases partially allocated workspaces if a CUDA call fails.
    DeviceBuffer x(orbitals.size());
    DeviceBuffer w(interaction.size());
    DeviceBuffer d(density.size());
    const std::size_t local_orbital_size = static_cast<std::size_t>(nao) * count;
    DeviceBuffer dx(local_orbital_size);
    DeviceBuffer product(interaction.size());
    DeviceBuffer intermediate(local_orbital_size);
    DeviceBuffer k(exchange.size());
    BlasHandle handle;
    const std::size_t orbital_bytes = orbitals.size() * sizeof(double);
    const std::size_t interaction_bytes = interaction.size() * sizeof(double);
    const std::size_t density_bytes = density.size() * sizeof(double);
    check_cuda(cudaMemcpy(x.data(), orbitals.data(), orbital_bytes, cudaMemcpyHostToDevice));
    check_cuda(cudaMemcpy(w.data(), interaction.data(), interaction_bytes, cudaMemcpyHostToDevice));
    check_cuda(cudaMemcpy(d.data(), density.data(), density_bytes, cudaMemcpyHostToDevice));

    const double one = 1.0;
    const double zero = 0.0;
    const double *selected = x.data() + static_cast<std::size_t>(nao) * first;
    // Contract only this rank's grid rows; no replicated D*X or final dense GEMM.
    check_blas(cublasDgemm(
        handle.get(), CUBLAS_OP_T, CUBLAS_OP_N, nao, count, nao, &one, d.data(), nao, selected, nao, &zero, dx.data(),
        nao));
    check_blas(cublasDgemm(
        handle.get(), CUBLAS_OP_T, CUBLAS_OP_N, count, ngrid, nao, &one, dx.data(), nao, x.data(), nao, &zero,
        product.data(), count));
    const int threads = 256;
    const int blocks = (interaction.size() + threads - 1) / threads;
    multiply_interaction<<<blocks, threads>>>(product.data(), w.data(), interaction.size());
    check_cuda(cudaGetLastError());
    check_blas(cublasDgemm(
        handle.get(), CUBLAS_OP_N, CUBLAS_OP_T, count, nao, ngrid, &one, product.data(), count, x.data(), nao, &zero,
        intermediate.data(), count));
    check_blas(cublasDgemm(
        handle.get(), CUBLAS_OP_N, CUBLAS_OP_N, nao, nao, count, &one, selected, nao, intermediate.data(), count, &zero,
        k.data(), nao));
    check_cuda(cudaDeviceSynchronize());
    check_cuda(cudaMemcpy(exchange.data(), k.data(), density_bytes, cudaMemcpyDeviceToHost));
    return exchange;
}
} // namespace RI_RS
