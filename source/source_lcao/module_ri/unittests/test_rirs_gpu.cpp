#include "../rirs_gpu.h"

#include <cuda_runtime.h>
#include <gtest/gtest.h>

#include <vector>

TEST(RirsGpu, FractionalDensityAndUnevenPartitionMatchFourIndexReference)
{
    int devices = 0;
    ASSERT_EQ(cudaGetDeviceCount(&devices), cudaSuccess);
    ASSERT_GT(devices, 0);
    const int nao = 2;
    const int ngrid = 3;
    const std::vector<double> orbitals{0.8, 0.1, -0.2, 0.7, 0.4, 0.3};
    const std::vector<double> interaction{1.0, 0.2, -0.1, 0.2, 1.4, 0.3, -0.1, 0.3, 0.9};
    const std::vector<double> density{0.37, 0.09, 0.09, 0.61};
    std::vector<double> reference(nao * nao, 0.0);
    for (int mu = 0; mu < nao; ++mu)
    {
        for (int nu = 0; nu < nao; ++nu)
        {
            for (int lambda = 0; lambda < nao; ++lambda)
            {
                for (int sigma = 0; sigma < nao; ++sigma)
                {
                    double integral = 0.0;
                    for (int l = 0; l < ngrid; ++l)
                    {
                        for (int m = 0; m < ngrid; ++m)
                        {
                            integral += orbitals[mu + nao * l] * orbitals[lambda + nao * l] *
                                        interaction[l + ngrid * m] * orbitals[nu + nao * m] * orbitals[sigma + nao * m];
                        }
                    }
                    reference[mu + nao * nu] += integral * density[lambda + nao * sigma];
                }
            }
        }
    }
    const std::vector<double> whole = RI_RS::exchange_gpu(nao, ngrid, 0, ngrid, orbitals, interaction, density);
    std::vector<double> sum(nao * nao, 0.0);
    for (int rank = 0; rank < 4; ++rank)
    {
        const int first = ngrid * rank / 4;
        const int count = ngrid * (rank + 1) / 4 - first;
        std::vector<double> rows(count * ngrid);
        for (int column = 0; column < ngrid; ++column)
        {
            for (int row = 0; row < count; ++row)
            {
                rows[row + count * column] = interaction[first + row + ngrid * column];
            }
        }
        const std::vector<double> partial = RI_RS::exchange_gpu(nao, ngrid, first, count, orbitals, rows, density);
        for (int i = 0; i < nao * nao; ++i)
        {
            sum[i] += partial[i];
        }
    }
    for (int i = 0; i < nao * nao; ++i)
    {
        EXPECT_NEAR(whole[i], reference[i], 1.0e-13);
        EXPECT_NEAR(sum[i], reference[i], 1.0e-13);
    }
}
