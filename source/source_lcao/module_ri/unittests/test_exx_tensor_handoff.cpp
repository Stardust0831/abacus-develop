#include "../exx_tensor_handoff.h"
#include "source_base/parallel_global.h"

#include <RI/global/MPI_Wrapper.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <complex>
#include <memory>
#include <valarray>

namespace
{
template<typename T>
void check_handoff(const T& phase, const bool sparse)
{
    using Cell = std::array<int, 3>;
    using Pair = std::pair<int, Cell>;
    using TensorMap = std::map<int, std::map<Pair, RI::Tensor<T>>>;
    RI::Exx<int, int, 3, T> reference;
    RI::Exx<int, int, 3, T> consuming;
    const int rank = RI::MPI_Wrapper::mpi_get_rank(MPI_COMM_WORLD);
    const std::map<int, std::array<double, 3>> positions{{0, {0.0, 0.0, 0.0}},
                                                       {1, {0.5, 0.5, 0.5}}};
    const std::array<std::array<double, 3>, 3> lattice{{{1.0, 0.0, 0.0},
                                                      {0.0, 1.0, 0.0},
                                                      {0.0, 0.0, 1.0}}};
    const Cell period{{1, 1, 1}};
    reference.set_parallel(MPI_COMM_WORLD, positions, lattice, period);
    consuming.set_parallel(MPI_COMM_WORLD, positions, lattice, period);

    // A second handoff must replace the preceding ionic step's packs too.
    for (int generation = 1; generation <= 2; ++generation)
    {
        std::array<TensorMap, 3> input;
        std::array<std::weak_ptr<std::valarray<T>>, 3> filtered;
        RI::Tensor<T> shared({2, 2, 2});
        shared.ptr()[0] = phase * static_cast<double>(generation);
        for (int axis = 0; axis < 3; ++axis)
        {
            if (sparse && (rank % 2 != 0 || axis == 1))
            {
                continue;
            }
            RI::Tensor<T> value({2, 2, 2});
            for (std::size_t i = 0; i < value.get_shape_all(); ++i)
            {
                value.ptr()[i] = phase * static_cast<double>(generation + rank + axis + i);
            }
            // Different ranks/images fold onto the same periodic key.
            const Pair image{0, {rank + 1, 0, 0}};
            input[axis][0][image] = value;
            input[axis][1][image] = shared;
            RI::Tensor<T> small({2, 2, 2});
            small.ptr()[0] = phase * 1e-10;
            filtered[axis] = small.data;
            const Pair filtered_pair{1, {rank + 1, 0, 0}};
            input[axis][0][filtered_pair] = small;
        }
        const double threshold = 1e-4;
        reference.set_dCs(input, threshold);
        for (int axis = 0; axis < 3; ++axis)
        {
            if (!input[axis].empty())
            {
                EXPECT_FALSE(filtered[axis].expired());
            }
        }
        set_exx_dCs_and_release(consuming, input, threshold);
        EXPECT_TRUE(consuming.flag_finish.dCs);
        const T shared_expected = phase * static_cast<double>(generation);
        EXPECT_EQ(shared.ptr()[0], shared_expected);
        for (int axis = 0; axis < 3; ++axis)
        {
            EXPECT_TRUE(input[axis].empty());
            EXPECT_TRUE(filtered[axis].expired());
            const std::string name = "dCs_" + std::to_string(axis) + "_";
            const TensorMap& expected = reference.lri.data_pool.at(name).Ds_ab;
            const TensorMap& actual = consuming.lri.data_pool.at(name).Ds_ab;
            ASSERT_EQ(actual.size(), expected.size());
            for (const auto& atom : expected)
            {
                ASSERT_EQ(actual.at(atom.first).size(), atom.second.size());
                for (const auto& entry : atom.second)
                {
                    const RI::Tensor<T>& value = actual.at(atom.first).at(entry.first);
                    const RI::Tensor<T>& wanted = entry.second;
                    ASSERT_EQ(value.shape.size(), wanted.shape.size());
                    const bool same_shape = std::equal(value.shape.begin(), value.shape.end(), wanted.shape.begin());
                    ASSERT_TRUE(same_shape);
                    for (std::size_t i = 0; i < value.get_shape_all(); ++i)
                    {
                        const double error = std::abs(value.ptr()[i] - wanted.ptr()[i]);
                        const double tolerance = 1e-12 * (1.0 + std::abs(wanted.ptr()[i]));
                        EXPECT_LE(error, tolerance);
                    }
                }
            }
        }
    }
}
}

TEST(ExxTensorHandoff, RealPeriodicAndAliasedInputs)
{
    check_handoff(1.0, false);
}

TEST(ExxTensorHandoff, ComplexPeriodicAndAliasedInputs)
{
    const std::complex<double> phase(1.0, 0.5);
    check_handoff(phase, false);
}

TEST(ExxTensorHandoff, EmptyComponentsAndRanks)
{
    const std::complex<double> phase(1.0, 0.5);
    check_handoff(phase, true);
}

int main(int argc, char** argv)
{
    int processes = 1;
    int threads = 1;
    int rank = 0;
    Parallel_Global::read_pal_param(argc, argv, processes, threads, rank);
    POOL_WORLD = MPI_COMM_NULL;
    KP_WORLD = MPI_COMM_NULL;
    INT_BGROUP = MPI_COMM_NULL;
    BP_WORLD = MPI_COMM_NULL;
    GRID_WORLD = MPI_COMM_NULL;
    DIAG_WORLD = MPI_COMM_NULL;
    ::testing::InitGoogleTest(&argc, argv);
    const int result = RUN_ALL_TESTS();
    Parallel_Global::finalize_mpi();
    return result;
}
