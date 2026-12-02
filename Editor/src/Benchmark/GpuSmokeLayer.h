#pragma once

#include "Core/Layer.h"

namespace Engine
{
    class GpuSmokeLayer final : public Layer
    {
    public:
        GpuSmokeLayer() : Layer("GpuSmoke") {}

        static bool ParseArguments(int argc, char** argv);
        static bool IsRequested();
        void        OnUpdate(Timestep timestep) override;
    };
} // namespace Engine
