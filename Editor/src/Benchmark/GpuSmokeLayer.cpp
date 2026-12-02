#include "Benchmark/GpuSmokeLayer.h"

#include "Core/Application.h"
#include "Core/Log.h"
#include "Debug/PerformanceMonitor.h"
#include "Renderer/FluidSystemGPU.h"
#include "Renderer/ParticleSystemGPU.h"
#include "Scene/Components.h"

#include <string_view>

namespace Engine
{
    namespace
    {
        enum class SmokeCase
        {
            None,
            ParticleEquivalence,
            FluidStrictCuda
        };

        SmokeCase s_SmokeCase = SmokeCase::None;

        int RunFluidStrictCudaSmoke()
        {
            FluidSystemGPU fluid(64, FluidComputeBackend::CUDA);
            fluid.Init();
            if (!fluid.IsBackendReady() || fluid.GetActiveBackend() != FluidComputeBackend::CUDA)
            {
                ENGINE_CORE_ERROR("[GPU Smoke] CUDA/OpenGL 流体互操作不可用：{}", fluid.GetBackendFailureReason());
                return 2;
            }

            ENGINE_CORE_INFO("[GPU Smoke] 流体已使用 CUDA 初始化，开始验证运行期严格失败");
            entt::registry registry;
            const auto     collider = registry.create();
            registry.emplace<TransformComponent>(collider);
            registry.emplace<MeshColliderComponent>(collider);

            FluidEmitterComponent emitter{};
            emitter.RigidBodyCoupling = true;
            emitter.MeshSDFCoupling   = true;
            auto& monitor             = PerformanceMonitor::Get();
            monitor.SetFluidActive(false);
            fluid.Update(1.0f / 60.0f, glm::vec3(0.0f), emitter, &registry);
            const bool passed =
                !fluid.IsBackendReady() && fluid.GetActiveBackend() == FluidComputeBackend::CUDA &&
                fluid.GetBackendFailureReason() == "CUDA fluid path does not implement Mesh SDF coupling" &&
                !monitor.IsFluidActive();
            ENGINE_CORE_INFO("[GPU Smoke] 流体严格 CUDA {}，后端={}，原因={}", passed ? "通过" : "失败",
                             FluidSystemGPU::BackendLabel(fluid.GetActiveBackend()), fluid.GetBackendFailureReason());
            return passed ? 0 : 1;
        }
    } // namespace

    bool GpuSmokeLayer::ParseArguments(int argc, char** argv)
    {
        bool incompatible = false;
        for (int i = 1; i < argc; ++i)
        {
            const std::string_view arg = argv[i];
            if (arg == "--scene")
            {
                incompatible = true;
                if (i + 1 < argc && !std::string_view(argv[i + 1]).starts_with("--"))
                    ++i;
            }
            else if (arg == "--vulkan" || arg == "--benchmark-fluid")
                incompatible = true;
            else if (arg == "--gpu-smoke")
            {
                const std::string_view value = i + 1 < argc ? argv[++i] : "";
                if (s_SmokeCase == SmokeCase::None && value == "particle-equivalence")
                    s_SmokeCase = SmokeCase::ParticleEquivalence;
                else if (s_SmokeCase == SmokeCase::None && value == "fluid-strict-cuda")
                    s_SmokeCase = SmokeCase::FluidStrictCuda;
                else
                {
                    ENGINE_CORE_ERROR("用法：--gpu-smoke <particle-equivalence|fluid-strict-cuda>");
                    return false;
                }
            }
        }
        if (IsRequested() && incompatible)
        {
            ENGINE_CORE_ERROR("--gpu-smoke 与 --scene、--vulkan、--benchmark-fluid 互斥");
            return false;
        }
#ifndef ENGINE_ENABLE_CUDA
        if (IsRequested())
        {
            ENGINE_CORE_ERROR("[GPU Smoke] 当前构建未启用 CUDA");
            return false;
        }
#endif
        return true;
    }

    bool GpuSmokeLayer::IsRequested()
    {
        return s_SmokeCase != SmokeCase::None;
    }

    void GpuSmokeLayer::OnUpdate(Timestep)
    {
        const int result = s_SmokeCase == SmokeCase::ParticleEquivalence ? ParticleSystemGPU::RunEquivalenceSmoke()
                                                                         : RunFluidStrictCudaSmoke();
        Application::Get().Close(result);
    }
} // namespace Engine
