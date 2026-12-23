#include "../rirs.h"

#include <gtest/gtest.h>
#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <stdexcept>

namespace
{
using ModuleBase::matrix;

matrix values(int rows, int cols, std::initializer_list<double> data)
{
    matrix m(rows, cols);
    std::copy(data.begin(), data.end(), m.c);
    return m;
}

TEST(Rirs, NestedMovingShells)
{
    const RIRS::Point center(1, 2, -3);
    const RIRS::Point delta(-0.3, 0.2, 1.7);
    const RIRS::Point shifted = center + delta;
    const RIRS::Shell inner{0.5, 5, 3};
    const RIRS::Shell outer{2, 7, 4};
    const std::vector<RIRS::Shell> shells{inner, outer};
    const RIRS::Grid fine = RIRS::sample(center, shells);
    const RIRS::Grid moved = RIRS::sample(shifted, shells);
    const RIRS::Grid coarse = RIRS::sample(center, {{inner.radius, inner.coarse, 0}, {outer.radius, outer.coarse, 0}});
    const std::size_t inner_coarse = inner.coarse;
    const std::size_t coarse_size = inner_coarse + outer.coarse;
    ASSERT_EQ(fine.coarse_size, coarse_size);
    ASSERT_EQ(coarse.points.size(), fine.coarse_size);
    ASSERT_EQ(fine.points.size(), coarse_size + inner.extra + outer.extra);
    ASSERT_EQ(moved.points.size(), fine.points.size());
    for (std::size_t i = 0; i < fine.points.size(); ++i)
    {
        const bool on_inner = i < inner_coarse || (i >= coarse_size && i < coarse_size + inner.extra);
        const double radius = on_inner ? inner.radius : outer.radius;
        EXPECT_NEAR((fine.points[i] - center).norm(), radius, 1e-14);
        EXPECT_LT((moved.points[i] - fine.points[i] - delta).norm(), 1e-14);
        if (i < fine.coarse_size)
        {
            EXPECT_EQ((coarse.points[i] - fine.points[i]).norm(), 0);
        }
        for (std::size_t j = 0; j < i; ++j)
        {
            EXPECT_GT((fine.points[i] - fine.points[j]).norm(), 1e-6);
        }
    }
}

TEST(Rirs, RegularizedNormalEquations)
{
    const matrix x = values(2, 2, {1, 2, -1, 0});
    const matrix f = values(3, 2, {1, 2, -1, 0, 2, -3});
    const matrix z = RIRS::fit(f, x, 0.25);
    ASSERT_EQ(z.nr, f.nr);
    ASSERT_EQ(z.nc, x.nr);
    const matrix gram = values(2, 2, {25.25, 1, 1, 1.25});
    const matrix y = values(3, 2, {25, 1, 1, 1, 16, 4});
    const matrix residual = z * gram - y;
    const std::size_t residual_size = ModuleBase::matrix_size(residual.nr, residual.nc);
    for (std::size_t i = 0; i < residual_size; ++i)
    {
        EXPECT_LT(std::abs(residual.c[i]), 1e-12);
    }
}

TEST(Rirs, DuplicatePointsRequireShift)
{
    const matrix x = values(2, 1, {1, 1});
    EXPECT_THROW(RIRS::fit(x, x, 0), std::runtime_error);
    const matrix z = RIRS::fit(x, x, 0.5);
    ASSERT_EQ(z.nr, x.nr);
    ASSERT_EQ(z.nc, x.nr);
    const std::size_t fit_size = ModuleBase::matrix_size(z.nr, z.nc);
    for (std::size_t i = 0; i < fit_size; ++i)
    {
        EXPECT_NEAR(z.c[i], 0.4, 1e-14);
    }
}

TEST(Rirs, DunlapCancelsLinearError)
{
    const matrix v = values(2, 2, {2, 0.5, 0.5, 1});
    const matrix b = values(2, 3, {1, -2, 0, 1, 1, 2});
    const matrix e = values(2, 3, {1, 0, 1, 0, -1, 2});
    const matrix exact = transpose(b) * v * b;
    const matrix quadratic = transpose(e) * v * e;
    const matrix mixed = transpose(b) * v * e;
    const matrix linear = 0.5 * (mixed + transpose(mixed));
    const std::size_t kernel_size = ModuleBase::matrix_size(exact.nr, exact.nc);
    for (double eps : {0.01, 0.005})
    {
        const matrix a = b + eps * e;
        const matrix cross = transpose(b) * v * a;
        const matrix first = RIRS::one_sided(cross) - exact;
        const matrix second = RIRS::dunlap(cross, a, v) - exact;
        for (std::size_t i = 0; i < kernel_size; ++i)
        {
            EXPECT_NEAR(first.c[i], eps * linear.c[i], 1e-13);
            EXPECT_NEAR(second.c[i], -eps * eps * quadratic.c[i], 1e-13);
        }
        EXPECT_LT(std::abs(second(0, 0)), std::abs(first(0, 0)));
    }
}

double integral(const matrix& x, const matrix& w, int i, int k, int l, int j)
{
    double value = 0;
    for (int p = 0; p < x.nc; ++p)
    {
        for (int q = 0; q < x.nc; ++q)
        {
            value += x(i, p) * x(k, p) * w(p, q) * x(l, q) * x(j, q);
        }
    }
    return value;
}

TEST(Rirs, ExchangeMatchesFourIndexContraction)
{
    const matrix x = values(3, 2, {0.5, -1, 2, 0.1, 0.7, -0.4});
    // Asymmetric data expose accidental transposes.
    const matrix d = values(3, 3, {1, 0.2, 0.3, -0.4, 1, 0.7, 0.8, 0.1, 2});
    const matrix w = values(2, 2, {1, -0.3, 0.2, 1.4});
    const matrix result = RIRS::exchange(x, d, w);
    ASSERT_EQ(result.nr, x.nr);
    ASSERT_EQ(result.nc, x.nr);
    for (int i = 0; i < x.nr; ++i)
    {
        for (int j = 0; j < x.nr; ++j)
        {
            double reference = 0;
            for (int k = 0; k < x.nr; ++k)
            {
                for (int l = 0; l < x.nr; ++l)
                {
                    reference -= d(k, l) * integral(x, w, i, k, l, j);
                }
            }
            EXPECT_LT(std::abs(result(i, j) - reference), 1e-12);
        }
    }
}
} // namespace
