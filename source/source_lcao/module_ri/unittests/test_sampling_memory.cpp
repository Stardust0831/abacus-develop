#include "source_lcao/module_ri/streaming/sampling_memory.h"
#include <gtest/gtest.h>

TEST(SamplingMemory, BudgetIncludesTailAndRejectsOverflow)
{
    EXPECT_EQ(rirs::sampling_capacity(130, 3, 2, 100), 63);
    EXPECT_EQ(rirs::sampling_capacity(133, 3, 2, 100), 64);
    EXPECT_EQ(rirs::sampling_capacity(133, 3, 2, 17), 17);
    EXPECT_EQ(rirs::sampling_capacity(5, 3, 2, 17), 1);
    EXPECT_THROW(rirs::sampling_capacity(4, 3, 2, 17), std::bad_alloc);
    EXPECT_THROW(rirs::sampling_capacity(2, 3, 2, 17), std::bad_alloc);
    EXPECT_THROW(rirs::sampling_capacity(4, 3, 1, 0), std::invalid_argument);
    EXPECT_THROW(rirs::sampling_sum({std::numeric_limits<size_t>::max(), 1}), std::overflow_error);
}
