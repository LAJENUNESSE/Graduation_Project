#include "EditorPanelCoordinator.h"

#include "Debug/PerformanceMonitor.h"
#include "Platform/CUDA/CudaPoisonState.h"
#include "Panels/AssetBrowserPanel.h"
#include "Panels/ConsolePanel.h"
#include "Panels/MemoryStatsPanel.h"
#include "Panels/PropertiesPanel.h"
#include "Panels/RenderSettingsPanel.h"
#include "Panels/SceneHierarchyPanel.h"
#include "Panels/ScriptEditorPanel.h"
#include "Renderer/Framebuffer.h"
#include "Renderer/ParticleSystemGPU.h"
#include "Renderer/SceneRenderer.h"
#include "Scene/Entity.h"
#include "UndoSystem.h"

#include <imgui.h>

namespace Engine
{
    namespace
    {
        const char* ABSourceLabel(ParticleSystemGPU::ABConfigSource source)
        {
            return ParticleSystemGPU::ABConfigSourceLabel(source);
        }
    } // namespace

    EditorPanelCoordinator::EditorPanelCoordinator()  = default;
    EditorPanelCoordinator::~EditorPanelCoordinator() = default;

    void EditorPanelCoordinator::Initialize(SceneHierarchyPanel* hierarchyPanel,
                                            PropertiesPanel*     propertiesPanel,
                                            ConsolePanel*        consolePanel,
                                            AssetBrowserPanel*   assetBrowserPanel,
                                            RenderSettingsPanel* renderSettingsPanel,
                                            ScriptEditorPanel*   scriptEditorPanel,
                                            CommandHistory*      commandHistory)
    {
        m_HierarchyPanel      = hierarchyPanel;
        m_PropertiesPanel     = propertiesPanel;
        m_ConsolePanel        = consolePanel;
        m_AssetBrowserPanel   = assetBrowserPanel;
        m_RenderSettingsPanel = renderSettingsPanel;
        m_ScriptEditorPanel   = scriptEditorPanel;
        m_CommandHistory      = commandHistory;

        if (m_PropertiesPanel)
            m_PropertiesPanel->SetCommandHistory(commandHistory);
    }

    void EditorPanelCoordinator::ApplyScene(const Ref<Scene>& scene, bool clearCommandHistory)
    {
        if (m_HierarchyPanel)
            m_HierarchyPanel->SetContext(scene, /*preserveSelection=*/!clearCommandHistory);
        if (m_AssetBrowserPanel)
            m_AssetBrowserPanel->SetContext(scene);
        if (m_RenderSettingsPanel)
            m_RenderSettingsPanel->SetScene(scene);
        if (m_PropertiesPanel)
            m_PropertiesPanel->SetScene(scene);

        if (clearCommandHistory && m_CommandHistory)
            m_CommandHistory->Clear();
    }

    void EditorPanelCoordinator::RenderPanels()
    {
        if (m_HierarchyPanel)
            m_HierarchyPanel->OnImGuiRender();
        if (m_PropertiesPanel)
            m_PropertiesPanel->OnImGuiRender(GetPrimarySelection());
        if (m_ConsolePanel)
            m_ConsolePanel->OnImGuiRender();
        if (m_AssetBrowserPanel)
            m_AssetBrowserPanel->OnImGuiRender();
        if (m_RenderSettingsPanel)
            m_RenderSettingsPanel->OnImGuiRender();
        if (m_ScriptEditorPanel)
            m_ScriptEditorPanel->OnImGuiRender();

        if (!m_MemoryStatsPanel)
            m_MemoryStatsPanel = CreateScope<MemoryStatsPanel>();
        m_MemoryStatsPanel->OnImGuiRender(&m_ShowMemoryPanel);

        RenderStatsPanel();
    }

    bool EditorPanelCoordinator::IsScriptEditorVisible() const
    {
        return m_ScriptEditorPanel ? m_ScriptEditorPanel->IsVisible() : false;
    }

    void EditorPanelCoordinator::SetScriptEditorVisible(bool visible)
    {
        if (m_ScriptEditorPanel)
            m_ScriptEditorPanel->SetVisible(visible);
    }

    void EditorPanelCoordinator::ToggleScriptEditorVisible()
    {
        if (m_ScriptEditorPanel)
            m_ScriptEditorPanel->ToggleVisible();
    }

    void EditorPanelCoordinator::OpenScript(const std::string& path)
    {
        if (!m_ScriptEditorPanel)
            return;
        m_ScriptEditorPanel->SetVisible(true);
        m_ScriptEditorPanel->OpenFile(path);
    }

    void EditorPanelCoordinator::SetHDRFramebuffer(const Ref<Framebuffer>& framebuffer)
    {
        if (m_RenderSettingsPanel)
            m_RenderSettingsPanel->SetHDRFramebuffer(framebuffer);
    }

    void EditorPanelCoordinator::SetPanelsReadOnly(bool readOnly)
    {
        if (m_HierarchyPanel)
            m_HierarchyPanel->SetReadOnly(readOnly);
        if (m_PropertiesPanel)
            m_PropertiesPanel->SetReadOnly(readOnly);
        if (m_RenderSettingsPanel)
            m_RenderSettingsPanel->SetReadOnly(readOnly);
    }

    void EditorPanelCoordinator::SetSceneModifiedCallback(std::function<void()> cb)
    {
        if (m_PropertiesPanel)
            m_PropertiesPanel->SetSceneModifiedCallback(std::move(cb));
    }
    Entity EditorPanelCoordinator::GetPrimarySelection() const
    {
        return m_HierarchyPanel ? m_HierarchyPanel->GetSelectedEntity() : Entity{};
    }

    const std::vector<Entity>& EditorPanelCoordinator::GetSelectedEntities() const
    {
        static const std::vector<Entity> empty;
        return m_HierarchyPanel ? m_HierarchyPanel->GetSelectedEntities() : empty;
    }

    void EditorPanelCoordinator::SetPrimarySelection(Entity entity)
    {
        if (m_HierarchyPanel)
            m_HierarchyPanel->SetSelectedEntity(entity);
    }

    void EditorPanelCoordinator::ClearSelection()
    {
        if (m_HierarchyPanel)
            m_HierarchyPanel->ClearSelection();
    }

    void EditorPanelCoordinator::RenderStatsPanel()
    {
        if (!m_ShowStatsPanel)
            return;

        auto& pm = PerformanceMonitor::Get();

        ImGui::Begin("性能监控", &m_ShowStatsPanel);

        const auto& dist = pm.GetDistribution();
        ImGui::Text("渲染分辨率 %u x %u", pm.GetRenderWidth(), pm.GetRenderHeight());
        ImGui::Text("实际帧率 %.1f FPS   %.2f ms", pm.GetFPS(), pm.GetFrameTimeMs());
        ImGui::Text("最近 %d 帧   1%% Low %.1f FPS", static_cast<int>(dist.Count), dist.LowFPS);
        ImGui::Text("P95 %.2f ms   P99 %.2f ms", dist.P95, dist.P99);
        ImGui::Separator();

        ImGui::Text("CPU 耗时:");
        ImGui::Text("  阴影Pass:  %.3f ms", pm.GetShadowPassCpuMs());
        ImGui::Text("  场景渲染:  %.3f ms", pm.GetSceneRenderCpuMs());
        ImGui::Text("  ImGui:     %.3f ms", pm.GetImGuiCpuMs());
        ImGui::Text("  PollEvents:  %.3f ms", pm.GetPollEventsCpuMs());
        ImGui::Text("  SwapBuffers: %.3f ms", pm.GetSwapBuffersCpuMs());
        ImGui::Text("  主导阶段: %s", pm.GetFrameDominantStageLabel());
        ImGui::Text("  刷新率: %.1f Hz (%.3f ms)", pm.GetRefreshHz(), pm.GetRefreshPeriodMs());
        if (pm.GetSwapBurstId() > 0)
        {
            ImGui::Text("  Swap诊断: #%u%s, len=%u, max=%.3f ms, miss=%u", pm.GetSwapBurstId(),
                        pm.IsSwapBurstActive() ? "(活跃)" : "", pm.GetSwapBurstLen(), pm.GetSwapBurstMaxMs(),
                        pm.GetSwapBurstMissedVBlank());
        }
        else
        {
            ImGui::Text("  Swap诊断: 暂无异常段");
        }

        ImGui::Separator();
        ImGui::Text("GPU 耗时 (异步回读)");
        const auto& gpu = pm.GetFrameGPUTimer();
        if (gpu.HasValidResult())
            ImGui::Text("  整帧含界面  %.3f ms", gpu.GetElapsedMs());
        else
            ImGui::TextDisabled("  整帧数据暂不可用");
        ImGui::Text("  阴影Pass:  %.3f ms", pm.GetShadowPassGpuMs());
        ImGui::Text("  场景渲染:  %.3f ms", pm.GetSceneRenderGpuMs());
        ImGui::Text("  粒子Compute: %.3f ms (GL)", pm.GetParticleComputeGpuMs());
        if (pm.IsParticleComputeCudaActive())
            ImGui::Text("  粒子Compute: %.3f ms (CUDA)", pm.GetParticleComputeCudaMs());
        else
            ImGui::TextDisabled("  粒子Compute CUDA 通道未激活");
        {
            const auto ab = ParticleSystemGPU::GetABConfigSnapshot();
            ImGui::Text("  粒子AB: ForceGL=%d (%s), DisableReadback=%d (%s)", ab.ForceGL ? 1 : 0,
                        ABSourceLabel(ab.ForceGLSource), ab.DisableCounterReadback ? 1 : 0,
                        ABSourceLabel(ab.DisableReadbackSource));
        }
        if (pm.IsFluidActive())
        {
            ImGui::Text("  流体Compute: %.3f ms (GL)", pm.GetFluidComputeGpuMs());
            if (pm.IsFluidComputeCudaActive())
                ImGui::Text("  流体Compute: %.3f ms (CUDA)", pm.GetFluidComputeCudaMs());
            else
                ImGui::TextDisabled("  流体Compute CUDA 通道未激活");
        }
        {
            // Compute Backend 状态总览（演示用：观众能一眼看出 CUDA 路径是否启用 / 中毒回退到 GL）
            const char* particleBackend = pm.IsParticleComputeCudaActive() ? "CudaGL" : "GL Compute";
            const char* fluidBackend    = pm.IsFluidComputeCudaActive() ? "CudaGL" : "GL Compute";
            const char* poisonReason    = CudaInterop::IsCudaPoisoned() ? CudaInterop::GetCudaPoisonReason() : nullptr;
            ImGui::Separator();
            ImGui::Text("Compute Backend:");
            ImGui::Text("  粒子: %s", particleBackend);
            ImGui::Text("  流体: %s", fluidBackend);
            if (poisonReason)
            {
                ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(220, 80, 80, 255));
                ImGui::Text("  CUDA中毒: %s", poisonReason);
                ImGui::PopStyleColor();
            }
        }

        if (m_SceneRenderer)
        {
            const auto& mesh = m_SceneRenderer->GetMeshSDFFrameStats();
            ImGui::Separator();
            ImGui::Text("Mesh SDF 统计:");
            ImGui::Text("  活跃发射器: %u", mesh.ActiveEmitters);
            ImGui::Text("  碰撞体数: %u", mesh.BodyCount);
            ImGui::Text("  体素总数: %u", mesh.VoxelCount);
            ImGui::Text("  估算采样: %u", mesh.EstimatedSamples);
            ImGui::Text("  分辨率(最大): %u", mesh.Resolution);
            ImGui::Text("  带宽(最大): %.3f", mesh.Band);
            ImGui::Text("  构建CPU耗时: %.3f ms", mesh.BuildCpuMs);
        }

        ImGui::Separator();
        const auto& stats = pm.GetStats();
        ImGui::Text("渲染统计:");
        ImGui::Text("  Draw Calls: %u", stats.DrawCalls);
        ImGui::Text("  顶点数: %u", stats.Vertices);
        ImGui::Text("  三角形: %u", stats.Triangles);

        ImGui::Separator();
        ImGui::Text("帧时间历史:");
        ImGui::PlotLines("##FrameTime", pm.GetFrameTimeHistory(), PerformanceMonitor::FrameHistorySize,
                         pm.GetFrameTimeHistoryOffset(), nullptr, 0.0f, 33.3f, ImVec2(0, 80));

        ImGui::End();
    }

} // namespace Engine
