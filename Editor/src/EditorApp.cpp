#include "Benchmark/GpuSmokeLayer.h"
#include "Benchmark/FluidBenchmarkLayer.h"
#include "EditorLayer.h"
#include "Engine.h"

#include "Core/FluidBenchmarkConfig.h"

#define ENGINE_VALIDATE_STARTUP_ARGUMENTS Engine::GpuSmokeLayer::ParseArguments
#include "Core/EntryPoint.h"
#undef ENGINE_VALIDATE_STARTUP_ARGUMENTS

#if defined(_WIN32) && defined(ENGINE_ENABLE_CUDA)
// 在混合显卡笔记本上请求由 NVIDIA 独显创建 GL 上下文，系统显卡偏好仍由用户控制。
extern "C"
{
    __declspec(dllexport) unsigned long NvOptimusEnablement = 1;
}
#endif

namespace Engine
{

    class EditorApplication : public Application
    {
    public:
        EditorApplication()
        {
            if (GpuSmokeLayer::IsRequested())
            {
                PushLayer(CreateScope<GpuSmokeLayer>());
                return;
            }

            if (FluidBenchmarkConfig::Get().Enabled)
            {
                PushLayer(CreateScope<FluidBenchmarkLayer>());
                return;
            }

            // Phase 8: EditorLayer 主路径在 OpenGL/Vulkan 双后端下都接通。
            // Vulkan 路径下 SceneRenderer + IBL view 分派 + DrawIndexed 在
            // commit 3 实装完成；不再需要 VulkanSmokeLayer 兜底。
            PushLayer(CreateScope<EditorLayer>());
        }

        ~EditorApplication() override = default;
    };

    Scope<Application> CreateApplication()
    {
        return CreateScope<EditorApplication>();
    }

} // namespace Engine
