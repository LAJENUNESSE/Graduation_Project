#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <numeric>

namespace Engine
{
    // 滚动帧时间统计。百分位取最近秩，低帧采用最慢 1% 帧的平均耗时换算。
    struct FrameDistribution
    {
        static constexpr size_t Capacity = 300;
        float                   LowFPS = 0, P95 = 0, P99 = 0;
        size_t                  Count = 0;

        void Push(float ms)
        {
            if (ms <= 0)
                return;
            m_Samples[m_Next] = ms;
            m_Next            = (m_Next + 1) % Capacity;
            Count             = std::min(Count + 1, Capacity);
            auto sorted       = m_Samples;
            auto end          = sorted.begin() + Count;
            std::sort(sorted.begin(), end);
            P95             = sorted[(Count * 95 - 1) / 100];
            P99             = sorted[(Count * 99 - 1) / 100];
            const auto slow = (Count + 99) / 100;
            LowFPS          = 1000.0f * static_cast<float>(slow) / std::accumulate(end - slow, end, 0.0f);
        }

    private:
        std::array<float, Capacity> m_Samples{};
        size_t                      m_Next = 0;
    };
} // namespace Engine
