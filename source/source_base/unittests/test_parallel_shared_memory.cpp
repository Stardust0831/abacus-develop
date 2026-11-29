#include "source_base/parallel_shared_memory.h"
#include "source_base/parallel_common.h"
#include "source_base/parallel_global.h"
#include "source_base/global_variable.h"
#include <gtest/gtest.h>

TEST(SharedDoubleBuffer, PrivateContext)
{
    const Parallel_Common::SharedMemoryContext context;
    EXPECT_FALSE(context.allocate(16, 1));
}

#ifdef __MPI
TEST(SharedDoubleBuffer, EmptySelfAndIncompatibleLayouts)
{
    const Parallel_Common::SharedMemoryContext self(MPI_COMM_SELF);
    EXPECT_FALSE(self.allocate(8, 1));
    const Parallel_Common::SharedMemoryContext world(MPI_COMM_WORLD);
    EXPECT_FALSE(world.allocate(0, 1));
    const int rank = Parallel_Common::comm_rank(MPI_COMM_WORLD);
    const std::size_t count = 8 + rank % 2;
    EXPECT_FALSE(world.allocate(count, 1));
    const std::uint64_t signature = 1 + rank % 2;
    EXPECT_FALSE(world.allocate(8, signature));
}

TEST(SharedDoubleBuffer, PublicationDetachAndRepeatedRelease)
{
    const Parallel_Common::SharedMemoryContext world(MPI_COMM_WORLD);
    const int ranks = Parallel_Common::comm_size(MPI_COMM_WORLD);
    for (int cycle = 0; cycle < 3; ++cycle)
    {
        const std::size_t count = 64 + cycle;
        const std::uint64_t layout = cycle;
        const std::shared_ptr<Parallel_Common::SharedDoubleBuffer> storage = world.allocate(count, layout);
        if (ranks == 1)
        {
            EXPECT_FALSE(storage);
            continue;
        }
        ASSERT_TRUE(storage);
        if (storage->is_writer())
        {
            for (std::size_t i = 0; i < count; ++i)
            {
                storage->data()[i] = static_cast<double>(i + cycle);
            }
        }
        storage->publish();
        EXPECT_DOUBLE_EQ(storage->data()[2], 2.0 + cycle);
        EXPECT_DOUBLE_EQ(storage->data()[count - 1], static_cast<double>(count - 1 + cycle));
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
