#include "VulkanSceneUboPacking.h"

#include <algorithm>
#include <cmath>

namespace Engine::VulkanSceneUboPacking
{
    namespace
    {
        bool IsFiniteMat4(const glm::mat4& matrix)
        {
            for (int column = 0; column < 4; ++column)
                for (int row = 0; row < 4; ++row)
                    if (!std::isfinite(matrix[column][row]))
                        return false;
            return true;
        }

        float MaxAbsMat4(const glm::mat4& matrix)
        {
            float maxAbs = 0.0f;
            for (int column = 0; column < 4; ++column)
                for (int row = 0; row < 4; ++row)
                    maxAbs = std::max(maxAbs, std::abs(matrix[column][row]));
            return maxAbs;
        }
    } // namespace

    PackedGlobals PackGlobals(const std::unordered_map<std::string, glm::mat4>& mat4s,
                              const std::unordered_map<std::string, glm::vec3>& vec3s,
                              const std::unordered_map<std::string, int>&       ints,
                              const std::unordered_map<std::string, float>&     flts,
                              bool                                              hasGlobalUbo)
    {
        PackedGlobals packed{};
        auto&         globalData = packed.Global;
        auto&         lightsData = packed.Lights;

        auto readMat4 = [&](const char* name, glm::mat4& out)
        {
            auto it = mat4s.find(name);
            if (it != mat4s.end())
                out = it->second;
        };
        auto readVec3 = [&](const char* name, glm::vec3& out)
        {
            auto it = vec3s.find(name);
            if (it != vec3s.end())
                out = it->second;
        };
        auto readInt = [&](const char* name, int32_t& out)
        {
            auto it = ints.find(name);
            if (it != ints.end())
                out = it->second;
        };
        auto readFloat = [&](const char* name, float& out)
        {
            auto it = flts.find(name);
            if (it != flts.end())
                out = it->second;
        };

        // ---- globals ----
        readMat4("u_ViewProjection", globalData.ViewProjection);
        readMat4("u_LightSpaceMatrix", globalData.LightSpaceMatrix);
        readMat4("u_ViewMatrix", globalData.ViewMatrix);
        readVec3("u_ViewPos", globalData.ViewPos);

        const auto vpIt = mat4s.find("u_ViewProjection");
        packed.InvalidViewProjection =
            hasGlobalUbo && (vpIt == mat4s.end() || !IsFiniteMat4(globalData.ViewProjection) ||
                             MaxAbsMat4(globalData.ViewProjection) < 1.0e-6f);

        // GL 惯例投影的 clip z∈[-1,1]，Vulkan 裁剪体积 z∈[0,1]——对 z 行做
        // z' = 0.5*z + 0.5*w 重映射（列主序：每列的 row2 与 row3 线性组合）。
        // 只影响 Vulkan 路径；GL 后端读的是同一份 CPU uniform 不经过这里。
        const auto remapDepthToVulkan = [](glm::mat4& m)
        {
            for (int c = 0; c < 4; ++c)
                m[c][2] = 0.5f * m[c][2] + 0.5f * m[c][3];
        };
        remapDepthToVulkan(globalData.ViewProjection);
        remapDepthToVulkan(globalData.LightSpaceMatrix);
        for (int i = 0; i < 4; ++i)
        {
            readMat4(("u_CascadeLightSpaceMatrices[" + std::to_string(i) + "]").c_str(),
                     globalData.CascadeLightSpaceMatrices[i]);
            remapDepthToVulkan(globalData.CascadeLightSpaceMatrices[i]);
            readFloat(("u_CascadeSplitDepths[" + std::to_string(i) + "]").c_str(),
                      globalData.CascadeSplitDepths[i].Value);
            readFloat(("u_CascadeTexelWorldSize[" + std::to_string(i) + "]").c_str(),
                      globalData.CascadeTexelWorldSize[i].Value);
        }
        readInt("u_NumDirLights", globalData.NumDirLights);
        readInt("u_NumPointLights", globalData.NumPointLights);
        readInt("u_NumSpotLights", globalData.NumSpotLights);
        readInt("u_CascadeCount", globalData.CascadeCount);
        readInt("u_ShadowEnabled", globalData.ShadowEnabled);
        readInt("u_CSMEnabled", globalData.CSMEnabled);
        readInt("u_IBLEnabled", globalData.IBLEnabled);
        readInt("u_IBLDebugMode", globalData.IBLDebugMode);
        readInt("u_SSAOEnabled", globalData.SSAOEnabled);
        readFloat("u_AmbientStrength", globalData.AmbientStrength);
        readFloat("u_IBLIntensity", globalData.IBLIntensity);
        readFloat("u_ShadowBias", globalData.ShadowBias);

        if (hasGlobalUbo)
        {
            const int32_t originalDirCount   = globalData.NumDirLights;
            const int32_t originalPointCount = globalData.NumPointLights;
            const int32_t originalSpotCount  = globalData.NumSpotLights;
            globalData.NumDirLights          = std::clamp(globalData.NumDirLights, 0, 2);
            globalData.NumPointLights        = std::clamp(globalData.NumPointLights, 0, 8);
            globalData.NumSpotLights         = std::clamp(globalData.NumSpotLights, 0, 4);
            packed.LightCountsClamped        = originalDirCount != globalData.NumDirLights ||
                                        originalPointCount != globalData.NumPointLights ||
                                        originalSpotCount != globalData.NumSpotLights;
        }

        // ---- lights（std140 结构体数组逐字段提取）----
        for (int i = 0; i < 2; ++i)
        {
            const std::string idx = "[" + std::to_string(i) + "]";
            auto&             dl  = lightsData.DirLights[i];
            readVec3(("u_DirLights" + idx + ".direction").c_str(), dl.Direction);
            readVec3(("u_DirLights" + idx + ".color").c_str(), dl.Color);
            readFloat(("u_DirLights" + idx + ".intensity").c_str(), dl.Intensity);
        }
        for (int i = 0; i < 8; ++i)
        {
            const std::string idx = "[" + std::to_string(i) + "]";
            auto&             pl  = lightsData.PointLights[i];
            readVec3(("u_PointLights" + idx + ".position").c_str(), pl.Position);
            readVec3(("u_PointLights" + idx + ".color").c_str(), pl.Color);
            readFloat(("u_PointLights" + idx + ".intensity").c_str(), pl.Intensity);
            readFloat(("u_PointLights" + idx + ".constant").c_str(), pl.Constant);
            readFloat(("u_PointLights" + idx + ".linear").c_str(), pl.Linear);
            readFloat(("u_PointLights" + idx + ".quadratic").c_str(), pl.Quadratic);
        }
        for (int i = 0; i < 4; ++i)
        {
            const std::string idx = "[" + std::to_string(i) + "]";
            auto&             sl  = lightsData.SpotLights[i];
            readVec3(("u_SpotLights" + idx + ".position").c_str(), sl.Position);
            readVec3(("u_SpotLights" + idx + ".direction").c_str(), sl.Direction);
            readVec3(("u_SpotLights" + idx + ".color").c_str(), sl.Color);
            readFloat(("u_SpotLights" + idx + ".intensity").c_str(), sl.Intensity);
            readFloat(("u_SpotLights" + idx + ".constant").c_str(), sl.Constant);
            readFloat(("u_SpotLights" + idx + ".linear").c_str(), sl.Linear);
            readFloat(("u_SpotLights" + idx + ".quadratic").c_str(), sl.Quadratic);
            readFloat(("u_SpotLights" + idx + ".innerCutoff").c_str(), sl.InnerCutoff);
            readFloat(("u_SpotLights" + idx + ".outerCutoff").c_str(), sl.OuterCutoff);
        }

        return packed;
    }

    MaterialUboStd140 PackMaterial(const std::unordered_map<std::string, glm::vec4>& vec4s,
                                   const std::unordered_map<std::string, glm::vec2>& vec2s,
                                   const std::unordered_map<std::string, float>&     flts,
                                   const std::unordered_map<std::string, int>&       ints)
    {
        MaterialUboStd140 material{};
        if (auto it = vec4s.find("u_Color"); it != vec4s.end())
            material.Color = it->second;
        if (auto it = vec2s.find("u_Tiling"); it != vec2s.end())
            material.Tiling = it->second;
        if (auto it = flts.find("u_Metallic"); it != flts.end())
            material.Metallic = it->second;
        if (auto it = flts.find("u_Roughness"); it != flts.end())
            material.Roughness = it->second;
        if (auto it = ints.find("u_HasTexture"); it != ints.end())
            material.HasTexture = it->second;
        if (auto it = ints.find("u_HasNormalMap"); it != ints.end())
            material.HasNormalMap = it->second;
        if (auto it = ints.find("u_HasMetallicMap"); it != ints.end())
            material.HasMetallicMap = it->second;
        if (auto it = ints.find("u_HasRoughnessMap"); it != ints.end())
            material.HasRoughnessMap = it->second;
        if (auto it = ints.find("u_HasAOMap"); it != ints.end())
            material.HasAOMap = it->second;
        if (auto it = ints.find("u_EntityID"); it != ints.end())
            material.EntityID = it->second;

        return material;
    }
} // namespace Engine::VulkanSceneUboPacking
