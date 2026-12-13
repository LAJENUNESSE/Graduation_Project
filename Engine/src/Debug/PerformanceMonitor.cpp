#include "engpch.h"
#include "Debug/PerformanceMonitor.h"
#include "Core/FluidBenchmarkConfig.h"
#include "Core/Log.h"

#include <chrono>
#include <ctime>
#include <filesystem>
#include <iomanip>

namespace Engine
{

    PerformanceMonitor::PerformanceMonitor()
    {
        // 按当前 RendererAPI 分派后端实现——首次 Get() 发生在渲染器 API 设定之后
        // （Init/CSV 由上层在窗口创建后触发），分派正确性由 Vulkan 下 GPU 计时非 0 验证
        m_FrameGPU           = GPUTimerQuery::Create(true);
        m_ShadowPassGPU      = GPUTimerQuery::Create();
        m_SceneRenderGPU     = GPUTimerQuery::Create();
        m_ParticleComputeGPU = GPUTimerQuery::Create();
        m_FluidComputeGPU    = GPUTimerQuery::Create();
    }

    void PerformanceMonitor::Init()
    {
        m_FrameNumber  = 0;
        m_FlushCounter = 0;
        if (FluidBenchmarkConfig::Get().Enabled)
            return;

        // Create logs directory
        std::filesystem::create_directories("logs");

        // Generate filename: perf_YYYYMMDD_HHMMSS.csv
        auto    now  = std::chrono::system_clock::now();
        auto    time = std::chrono::system_clock::to_time_t(now);
        std::tm tm{};
#ifdef _MSC_VER
        localtime_s(&tm, &time); // MSVC: 参数顺序相反
#else
        localtime_r(&time, &tm); // POSIX
#endif

        std::ostringstream filename;
        filename << "logs/perf_" << std::put_time(&tm, "%Y%m%d_%H%M%S") << ".csv";

        m_CsvFile.open(filename.str());
        if (m_CsvFile.is_open())
        {
            m_CsvFile << "Frame,Timestamp_s,FrameTime_ms,FPS,"
                      << "ShadowPass_CPU_ms,SceneRender_CPU_ms,ImGui_CPU_ms,"
                      << "PollEvents_CPU_ms,SwapBuffers_CPU_ms,"
                      << "ShadowPass_GPU_ms,SceneRender_GPU_ms,ParticleCompute_GPU_ms,FluidCompute_GPU_ms,"
                      << "DrawCalls,Vertices,Triangles,"
                      << "FrameDominantStage,RefreshHz,RefreshPeriod_ms,Swap_MissedVBlank,Swap_BurstId,Swap_BurstLen,"
                      << "Swap_BurstActive,RenderWidth,RenderHeight,Frame_GPU_ms,Low1_FPS,P95_ms,P99_ms\n";
            ENGINE_CORE_INFO("Performance CSV: {}", filename.str());
        }
        else
        {
            ENGINE_CORE_WARN("Failed to open performance CSV: {}", filename.str());
        }
    }

    void PerformanceMonitor::Shutdown()
    {
        // Release GPU queries while GL context is still alive
        m_FrameGPU->Destroy();
        if (m_ShadowPassGPU)
            m_ShadowPassGPU->Destroy();
        if (m_SceneRenderGPU)
            m_SceneRenderGPU->Destroy();
        if (m_ParticleComputeGPU)
            m_ParticleComputeGPU->Destroy();
        if (m_FluidComputeGPU)
            m_FluidComputeGPU->Destroy();

        if (m_CsvFile.is_open())
        {
            m_CsvFile.flush();
            m_CsvFile.close();
            ENGINE_CORE_INFO("Performance CSV closed. Total frames: {}", m_FrameNumber);
        }
    }

    void PerformanceMonitor::SetRenderSize(uint32_t width, uint32_t height)
    {
        if (width != m_RenderWidth || height != m_RenderHeight)
        {
            m_Distribution = {};
            m_RenderWidth  = width;
            m_RenderHeight = height;
        }
    }

    void PerformanceMonitor::BeginFrame(double timestampSeconds)
    {
        m_TimestampSeconds = timestampSeconds;

        // Reset render stats
        m_Stats.DrawCalls = 0;
        m_Stats.Vertices  = 0;
        m_Stats.Triangles = 0;

        // Reset per-frame flags (set to true by subsystems that run this frame)
        m_FluidActive = false;

        // Reset per-frame present diagnostics (窗口层会在 OnUpdate 重新写入)
        m_SwapMissedVBlank = 0;
    }

    void PerformanceMonitor::EndFrame(double nextTimestamp)
    {
        // 同一时钟的帧起点差，包含交换、限帧和调度等待。
        m_FrameTimeMs = static_cast<float>((nextTimestamp - m_TimestampSeconds) * 1000.0);
        m_FPS         = (m_FrameTimeMs > 0.0f) ? (1000.0f / m_FrameTimeMs) : 0.0f;
        m_Distribution.Push(m_FrameTimeMs);

        // Update frame time history ring buffer
        m_FrameTimeHistory[m_FrameTimeHistoryOffset] = m_FrameTimeMs;
        m_FrameTimeHistoryOffset                     = (m_FrameTimeHistoryOffset + 1) % FrameHistorySize;

        // Frame dominant CPU stage（用于快速归因长帧来源）
        m_FrameDominantStage = FrameDominantStage::Other;
        float dominantMs     = 0.0f;
        if (m_SwapBuffersCpuMs > dominantMs)
        {
            dominantMs           = m_SwapBuffersCpuMs;
            m_FrameDominantStage = FrameDominantStage::Swap;
        }
        if (m_SceneRenderCpuMs > dominantMs)
        {
            dominantMs           = m_SceneRenderCpuMs;
            m_FrameDominantStage = FrameDominantStage::Scene;
        }
        if (m_ImGuiCpuMs > dominantMs)
        {
            dominantMs           = m_ImGuiCpuMs;
            m_FrameDominantStage = FrameDominantStage::ImGui;
        }
        if (m_PollEventsCpuMs > dominantMs)
        {
            dominantMs           = m_PollEventsCpuMs;
            m_FrameDominantStage = FrameDominantStage::PollEvents;
        }

        m_FrameNumber++;

        // Write CSV row
        if (m_CsvFile.is_open())
        {
            m_CsvFile << m_FrameNumber << "," << std::fixed << std::setprecision(9) << m_TimestampSeconds << ","
                      << std::setprecision(3) << m_FrameTimeMs << "," << std::setprecision(1) << m_FPS << ","
                      << std::setprecision(3) << m_ShadowPassCpuMs << "," << std::setprecision(3) << m_SceneRenderCpuMs
                      << "," << std::setprecision(3) << m_ImGuiCpuMs << "," << std::setprecision(3) << m_PollEventsCpuMs
                      << "," << std::setprecision(3) << m_SwapBuffersCpuMs << "," << std::setprecision(3)
                      << m_ShadowPassGPU->GetElapsedMs() << "," << std::setprecision(3)
                      << m_SceneRenderGPU->GetElapsedMs() << "," << std::setprecision(3) << GetParticleComputeGpuMs()
                      << "," << std::setprecision(3) << GetFluidComputeGpuMs() << "," << std::defaultfloat
                      << m_Stats.DrawCalls << "," << m_Stats.Vertices << "," << m_Stats.Triangles << ","
                      << GetFrameDominantStageLabel() << "," << std::setprecision(3) << m_RefreshHz << ","
                      << std::setprecision(3) << m_RefreshPeriodMs << "," << m_SwapMissedVBlank << "," << m_SwapBurstId
                      << "," << m_SwapBurstLen << "," << (m_SwapBurstActive ? 1 : 0) << "," << m_RenderWidth << ","
                      << m_RenderHeight << "," << std::fixed << std::setprecision(4);
            if (m_FrameGPU->HasValidResult())
                m_CsvFile << m_FrameGPU->GetElapsedMs();
            m_CsvFile << "," << m_Distribution.LowFPS << "," << m_Distribution.P95 << "," << m_Distribution.P99 << "\n";

            // Flush every 60 frames (~1 second at 60fps)
            m_FlushCounter++;
            if (m_FlushCounter >= 60)
            {
                m_CsvFile.flush();
                m_FlushCounter = 0;
            }
        }
    }

} // namespace Engine
