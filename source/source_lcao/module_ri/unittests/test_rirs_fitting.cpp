#include "../rirs_fitting.h"

#include <gtest/gtest.h>

#include <cmath>
#include <stdexcept>
#include <vector>

TEST(RirsFitting, ReconstructsIndependentSymmetricProducts)
{
    const std::vector<double> candidates{1.0, 0.0, 0.0, 1.0, 1.0, 1.0, 2.0, 2.0, 0.0, 0.0};
    const RI_RS::ProductGrid grid = RI_RS::select_product_grid(2, candidates, 5, 1.0e-12);
    ASSERT_EQ(grid.selected.size(), 3u);
    const int ngrid = grid.selected.size();
    const int naux = 2;
    const double target[2][2][2] = {{{1.0, 0.2}, {0.2, 0.6}}, {{0.4, -0.3}, {-0.3, 1.1}}};
    std::vector<double> projection(naux * ngrid, 0.0);
    for (int l = 0; l < ngrid; ++l)
    {
        for (int p = 0; p < naux; ++p)
        {
            for (int mu = 0; mu < 2; ++mu)
            {
                for (int nu = 0; nu < 2; ++nu)
                {
                    projection[p + naux * l] +=
                        target[p][mu][nu] * grid.orbitals[mu + 2 * l] * grid.orbitals[nu + 2 * l];
                }
            }
        }
    }
    int rank = 0;
    const std::vector<double> fit = RI_RS::fit_coefficients(grid, naux, projection, 1.0e-12, rank);
    EXPECT_EQ(rank, 3);
    for (int p = 0; p < naux; ++p)
    {
        for (int mu = 0; mu < 2; ++mu)
        {
            for (int nu = 0; nu < 2; ++nu)
            {
                double value = 0.0;
                for (int l = 0; l < ngrid; ++l)
                {
                    value += fit[p + naux * l] * grid.orbitals[mu + 2 * l] * grid.orbitals[nu + 2 * l];
                }
                EXPECT_NEAR(value, target[p][mu][nu], 1.0e-12);
            }
        }
    }
    const std::vector<double> metric{2.0, 0.3, 0.3, 1.4};
    const std::vector<double> whole = RI_RS::interaction_rows(naux, ngrid, 0, ngrid, fit, metric);
    for (int first = 0; first < ngrid; ++first)
    {
        const std::vector<double> row = RI_RS::interaction_rows(naux, ngrid, first, 1, fit, metric);
        for (int column = 0; column < ngrid; ++column)
        {
            EXPECT_NEAR(row[column], whole[first + ngrid * column], 1.0e-12);
        }
    }
    const std::vector<double> empty = RI_RS::interaction_rows(naux, ngrid, ngrid, 0, fit, metric);
    EXPECT_TRUE(empty.empty());
}

TEST(RirsFitting, RejectsZeroAndMalformedSamples)
{
    const std::vector<double> empty;
    EXPECT_THROW(RI_RS::select_product_grid(2, empty, 4, 1.0e-12), std::invalid_argument);
    const std::vector<double> zeros(8, 0.0);
    EXPECT_THROW(RI_RS::select_product_grid(2, zeros, 4, 1.0e-12), std::invalid_argument);
    const std::vector<double> malformed(3, 1.0);
    EXPECT_THROW(RI_RS::select_product_grid(2, malformed, 4, 1.0e-12), std::invalid_argument);
}

TEST(RirsFitting, PseudoinverseHandlesDependentProductColumns)
{
    RI_RS::ProductGrid grid;
    grid.nao = 2;
    grid.selected = {0, 1, 2};
    grid.orbitals = {1.0, 0.0, 0.0, 1.0, 1.0, 0.0};
    const std::vector<double> projection{2.0, 3.0, 2.0};
    int rank = 0;
    const std::vector<double> fit = RI_RS::fit_coefficients(grid, 1, projection, 1.0e-12, rank);
    EXPECT_EQ(rank, 2);
    EXPECT_NEAR(fit[0] + fit[2], 2.0, 1.0e-12);
    EXPECT_NEAR(fit[1], 3.0, 1.0e-12);
}
