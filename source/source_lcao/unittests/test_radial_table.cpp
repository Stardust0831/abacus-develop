#include "source_base/parallel_comm.h"
#include "source_base/parallel_global.h"
#include <gtest/gtest.h>

#include "source_lcao/radial_table.h"
#include <type_traits>
#include <utility>

static_assert(std::is_same<decltype(std::declval<RadialTable&>().data()), const double*>::value,
              "A shared radial view must expose only const data");

TEST(SharedRadialTable, PrivateStorageAndBounds)
{
    const Parallel_Common::SharedMemoryContext local;
    const std::function<void(double*)> initialize = [](double* values) { EXPECT_EQ(values, nullptr); };
    const std::shared_ptr<const Parallel_Common::SharedDoubleBuffer> empty = local.build(16, 1, initialize);
    EXPECT_FALSE(empty);
    RadialTable table;
    table.resize(8, 3.0);
    RadialTable copy = table;
    copy.local_values()[0] = 9.0;
    EXPECT_DOUBLE_EQ(table[0], 3.0);
    EXPECT_DOUBLE_EQ(copy[0], 9.0);
    EXPECT_THROW(table.at(8), std::out_of_range);
    EXPECT_THROW(table.bind(empty, 0, 1), std::out_of_range);
    table.resize(10, 5.0);
    EXPECT_DOUBLE_EQ(table[7], 3.0);
    EXPECT_DOUBLE_EQ(table[8], 5.0);
}

#ifdef __MPI
TEST(SharedRadialTable, PublicationReadOnlyAndRepeatedRelease)
{
    const Parallel_Common::SharedMemoryContext world(MPI_COMM_WORLD);
    for (int cycle = 0; cycle < 3; ++cycle)
    {
        const std::size_t count = 64 + cycle;
        const std::uint64_t layout = cycle;
        const std::function<void(double*)> initialize = [count, cycle](double* values)
        {
            if (values)
            {
                for (std::size_t i = 0; i < count; ++i)
                {
                    values[i] = static_cast<double>(i + cycle);
                }
            }
        };
        const std::shared_ptr<const Parallel_Common::SharedDoubleBuffer> storage =
            world.build(count, layout, initialize);
        if (!storage)
        {
            continue;
        }
        RadialTable table;
        table.bind(storage, 2, count - 2);
        EXPECT_DOUBLE_EQ(table[0], 2.0 + cycle);
        EXPECT_DOUBLE_EQ(table.at(count - 3), static_cast<double>(count - 1 + cycle));
        RadialTable copy = table;
        EXPECT_EQ(copy.data(), table.data());
        EXPECT_THROW(copy.local_values(), std::logic_error);
        EXPECT_THROW(copy.resize(count), std::logic_error);
        EXPECT_THROW(copy.resize(count, 0.0), std::logic_error);
        EXPECT_EQ(copy.data(), table.data());
        EXPECT_DOUBLE_EQ(copy[0], 2.0 + cycle);
        EXPECT_DOUBLE_EQ(table[0], 2.0 + cycle);
        const std::size_t invalid_offset = count + 1;
        EXPECT_THROW(copy.bind(storage, invalid_offset, 1), std::out_of_range);
    }
}
#endif

int main(int argc, char** argv)
{
    int processes = 1;
    int rank = 0;
    int threads = 1;
    Parallel_Global::read_pal_param(argc, argv, processes, threads, rank);
#ifdef __MPI
    POOL_WORLD = MPI_COMM_NULL;
    KP_WORLD = MPI_COMM_NULL;
    INT_BGROUP = MPI_COMM_NULL;
    BP_WORLD = MPI_COMM_NULL;
    GRID_WORLD = MPI_COMM_NULL;
    DIAG_WORLD = MPI_COMM_NULL;
#endif
    testing::InitGoogleTest(&argc, argv);
    const int result = RUN_ALL_TESTS();
#ifdef __MPI
    Parallel_Global::finalize_mpi();
#endif
    return result;
}
