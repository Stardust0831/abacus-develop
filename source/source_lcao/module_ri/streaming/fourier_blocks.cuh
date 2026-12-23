#ifndef RIRS_FOURIER_BLOCKS_CUH
#define RIRS_FOURIER_BLOCKS_CUH

// Each descriptor maps one block-cyclic auxiliary index to its orbital
// within a species. Translations affect only the complex phase.
__global__ void fourier_sample(int count, int stride, const double* waves,
                               const double* orbitals, double* chi)
{
    const int i = blockIdx.x * blockDim.x + threadIdx.x;
    if (i >= count) return;
    const int k = blockIdx.y;
    const double* q = waves + size_t(stride) * k;
    const double* f = orbitals + 6 * i;
    const double phase = -(q[0] * f[0] + q[1] * f[1] + q[2] * f[2]) - f[3];
    const double amplitude = q[3 + int(f[4])];
    double sine;
    double cosine;
    sincos(phase, &sine, &cosine);
    chi[i + size_t(2 * k) * count] = amplitude * cosine;
    chi[i + size_t(2 * k + 1) * count] = amplitude * sine;
}

__global__ void fourier_response(int rows, int count, int stride, const double* waves,
                                 const double* orbitals, const double* chi,
                                 const double* back, double* gradient)
{
    const int i = blockIdx.x * blockDim.y + threadIdx.y;
    if (i >= rows) return;
    double delta[3] = {};
    for (int k = threadIdx.x; k < count; k += 32)
    {
        const size_t j = i + size_t(2 * k) * rows;
        const double weight = 2 * (back[j] * chi[j + rows] - back[j + rows] * chi[j]);
        for (int axis = 0; axis < 3; ++axis)
        {
            delta[axis] += weight * waves[size_t(k) * stride + axis];
        }
    }
    const int atom = int(orbitals[6 * i + 5]);
    for (int axis = 0; axis < 3; ++axis)
    {
        for (int s = 16; s; s /= 2)
        {
            delta[axis] += __shfl_down_sync(0xffffffff, delta[axis], s);
        }
        if (!threadIdx.x) atomicAdd(gradient + 3 * atom + axis, delta[axis]);
    }
}

extern "C" void fourier_block(cublasHandle_t h, int rows, int cols, int count, int stride,
                              const double* waves, const double* rowmap, const double* colmap,
                              double* left, double* right, double* metric, double* back,
                              double* gradient, bool first)
{
    fourier_sample<<<dim3((rows + 255) / 256, count), 256>>>(rows, stride, waves, rowmap, left);
    fourier_sample<<<dim3((cols + 255) / 256, count), 256>>>(cols, stride, waves, colmap, right);
    const double one = 1.;
    const double beta = first || back ? 0. : 1.;
    if (back)
    {
        if (cublasDgemm(h, CUBLAS_OP_N, CUBLAS_OP_N, rows, 2 * count, cols, &one, metric, rows,
                        right, cols, &beta, back, rows) != CUBLAS_STATUS_SUCCESS)
        {
            throw std::runtime_error("Fourier metric adjoint");
        }
        fourier_response<<<(rows + 7) / 8, dim3(32, 8)>>>(rows, count, stride, waves, rowmap, left,
                                                        back, gradient);
    }
    else if (cublasDgemm(h, CUBLAS_OP_N, CUBLAS_OP_T, rows, cols, 2 * count, &one, left, rows,
                         right, cols, &beta, metric, rows) != CUBLAS_STATUS_SUCCESS)
    {
        throw std::runtime_error("Fourier metric block");
    }
    if (cudaGetLastError() != cudaSuccess) throw std::runtime_error("Fourier sampling");
}
#endif
