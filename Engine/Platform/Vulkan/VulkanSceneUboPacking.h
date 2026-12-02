#pragma once

#include <cstddef>
#include <cstdint>
#include <glm/glm.hpp>
#include <string>
#include <unordered_map>

namespace Engine::VulkanSceneUboPacking
{
    // ---- std140 打包结构：与 PBR.glsl Vulkan 分支布局逐字节对齐 ----

    struct CascadeScalarStd140
    {
        float Value;
        float Padding[3];
    };
    static_assert(sizeof(CascadeScalarStd140) == 16);
    static_assert(offsetof(CascadeScalarStd140, Value) == 0);

    struct GlobalUboStd140
    {
        glm::mat4           ViewProjection;               //   0
        glm::mat4           LightSpaceMatrix;             //  64
        glm::mat4           ViewMatrix;                   // 128
        glm::vec3           ViewPos;                      // 192
        float               _Pad0;                        // 204
        glm::mat4           CascadeLightSpaceMatrices[4]; // 208
        CascadeScalarStd140 CascadeSplitDepths[4];        // 464
        CascadeScalarStd140 CascadeTexelWorldSize[4];     // 528
        int32_t             NumDirLights;                 // 592
        int32_t             NumPointLights;
        int32_t             NumSpotLights;
        int32_t             CascadeCount;
        int32_t             ShadowEnabled; // 608
        int32_t             CSMEnabled;
        int32_t             IBLEnabled;
        int32_t             IBLDebugMode;
        int32_t             SSAOEnabled; // 624
        float               AmbientStrength;
        float               IBLIntensity;
        float               ShadowBias; // 636
    };
    static_assert(offsetof(GlobalUboStd140, CascadeSplitDepths) == 464);
    static_assert(offsetof(GlobalUboStd140, CascadeTexelWorldSize) == 528);
    static_assert(offsetof(GlobalUboStd140, NumDirLights) == 592);
    static_assert(sizeof(GlobalUboStd140) == 640, "GlobalUBO std140 layout mismatch");

    struct DirLightStd140
    {
        glm::vec3 Direction;
        float     _Pad0;
        glm::vec3 Color;
        float     Intensity;
    };
    static_assert(sizeof(DirLightStd140) == 32, "DirLight std140 size");
    static_assert(offsetof(DirLightStd140, Direction) == 0 && offsetof(DirLightStd140, Color) == 16 &&
                      offsetof(DirLightStd140, Intensity) == 28,
                  "DirLight std140 offsets");

    struct PointLightStd140
    {
        glm::vec3 Position;
        float     _Pad0;
        glm::vec3 Color;
        float     Intensity, Constant, Linear, Quadratic;
        float     _Pad1;
    };
    static_assert(sizeof(PointLightStd140) == 48, "PointLight std140 size");
    static_assert(offsetof(PointLightStd140, Position) == 0 && offsetof(PointLightStd140, Color) == 16 &&
                      offsetof(PointLightStd140, Intensity) == 28 && offsetof(PointLightStd140, Constant) == 32 &&
                      offsetof(PointLightStd140, Linear) == 36 && offsetof(PointLightStd140, Quadratic) == 40,
                  "PointLight std140 offsets");

    struct SpotLightStd140
    {
        glm::vec3 Position;
        float     _Pad0;
        glm::vec3 Direction;
        float     _Pad1;
        glm::vec3 Color;
        float     Intensity, Constant, Linear, Quadratic, InnerCutoff, OuterCutoff; // @48..72
        float     _Pad2[3];                                                         // struct 向上取整到 16B 倍数 → 80
    };
    static_assert(sizeof(SpotLightStd140) == 80, "SpotLight std140 size");
    static_assert(offsetof(SpotLightStd140, Position) == 0 && offsetof(SpotLightStd140, Direction) == 16 &&
                      offsetof(SpotLightStd140, Color) == 32 && offsetof(SpotLightStd140, Intensity) == 44 &&
                      offsetof(SpotLightStd140, Constant) == 48 && offsetof(SpotLightStd140, Linear) == 52 &&
                      offsetof(SpotLightStd140, Quadratic) == 56 && offsetof(SpotLightStd140, InnerCutoff) == 60 &&
                      offsetof(SpotLightStd140, OuterCutoff) == 64,
                  "SpotLight std140 offsets");

    struct LightsUboStd140
    {
        DirLightStd140   DirLights[2];   //   0
        PointLightStd140 PointLights[8]; //  64
        SpotLightStd140  SpotLights[4];  // 448
    };
    static_assert(sizeof(LightsUboStd140) == 768, "LightsUBO std140 size");

    struct MaterialUboStd140
    {
        glm::vec4 Color;      //  0
        glm::vec2 Tiling;     // 16
        float     Metallic;   // 24
        float     Roughness;  // 28
        int32_t   HasTexture; // 32
        int32_t   HasNormalMap;
        int32_t   HasMetallicMap;
        int32_t   HasRoughnessMap;
        int32_t   HasAOMap;
        int32_t   EntityID; // 52
        int32_t   _Pad[2];  // 56, 60 (std140 block size = 64)
    };
    static_assert(sizeof(MaterialUboStd140) == 64, "MaterialUBO std140 size");

    inline constexpr uint32_t MaterialPayloadSize = sizeof(MaterialUboStd140);
    inline constexpr uint32_t MaterialRingStride  = 256;
    inline constexpr uint32_t MaterialRingSlots   = 2048;
    inline constexpr uint32_t MaterialRingSize    = MaterialRingStride * MaterialRingSlots;
    static_assert(MaterialPayloadSize <= MaterialRingStride);

    constexpr bool MaterialRingHasSpace(uint32_t offset)
    {
        return offset <= MaterialRingSize - MaterialRingStride;
    }

    struct PackedGlobals
    {
        GlobalUboStd140 Global{};
        LightsUboStd140 Lights{};
        bool            InvalidViewProjection = false;
        bool            LightCountsClamped    = false;
    };

    PackedGlobals PackGlobals(const std::unordered_map<std::string, glm::mat4>& mat4s,
                              const std::unordered_map<std::string, glm::vec3>& vec3s,
                              const std::unordered_map<std::string, int>&       ints,
                              const std::unordered_map<std::string, float>&     flts,
                              bool                                              hasGlobalUbo);

    MaterialUboStd140 PackMaterial(const std::unordered_map<std::string, glm::vec4>& vec4s,
                                   const std::unordered_map<std::string, glm::vec2>& vec2s,
                                   const std::unordered_map<std::string, float>&     flts,
                                   const std::unordered_map<std::string, int>&       ints);
} // namespace Engine::VulkanSceneUboPacking
