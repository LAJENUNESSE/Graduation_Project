#include "Debug/FrameDistribution.h"
#include <gtest/gtest.h>

TEST(FrameDistribution, WarmupAndInvalidIntervals)
{
    Engine::FrameDistribution stats;
    stats.Push(0);
    stats.Push(-1);
    stats.Push(8);
    EXPECT_EQ(stats.Count, 1u);
    EXPECT_FLOAT_EQ(stats.P95, 8);
    EXPECT_FLOAT_EQ(stats.P99, 8);
    EXPECT_FLOAT_EQ(stats.LowFPS, 125);
}

TEST(FrameDistribution, NearestRankAndSlowestPercent)
{
    Engine::FrameDistribution stats;
    for (int i = 1; i <= 300; ++i)
        stats.Push(static_cast<float>(i));
    EXPECT_FLOAT_EQ(stats.P95, 285);
    EXPECT_FLOAT_EQ(stats.P99, 297);
    EXPECT_FLOAT_EQ(stats.LowFPS, 1000.0f / 299);
    for (int i = 0; i < 300; ++i)
        stats.Push(10);
    EXPECT_EQ(stats.Count, 300u);
    EXPECT_FLOAT_EQ(stats.LowFPS, 100);
    EXPECT_FLOAT_EQ(stats.P99, 10);
}
