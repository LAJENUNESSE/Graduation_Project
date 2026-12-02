#include "Vulkan/VulkanSceneUboPacking.h"

#include <gtest/gtest.h>

#include <array>
#include <cstring>

using namespace Engine::VulkanSceneUboPacking;

TEST(VulkanSceneUboPacking, PacksEachCascadeScalarAtItsStd140Offset)
{
    std::unordered_map<std::string, float> uniforms;
    for (int i = 0; i < 4; ++i)
    {
        const auto index = "[" + std::to_string(i) + "]";
        uniforms.emplace("u_CascadeSplitDepths" + index, static_cast<float>(i + 1));
        uniforms.emplace("u_CascadeTexelWorldSize" + index, static_cast<float>(i + 5));
    }
    const auto             packed = PackGlobals({}, {}, {}, uniforms, true);
    std::array<float, 160> words{};
    std::memcpy(words.data(), &packed.Global, sizeof(packed.Global));
    for (int i = 0; i < 4; ++i)
    {
        EXPECT_FLOAT_EQ(words[(464 + 16 * i) / 4], static_cast<float>(i + 1));
        EXPECT_FLOAT_EQ(words[(528 + 16 * i) / 4], static_cast<float>(i + 5));
        EXPECT_FLOAT_EQ(words[(464 + 16 * i) / 4 + 1], 0.0f);
        EXPECT_FLOAT_EQ(words[(528 + 16 * i) / 4 + 1], 0.0f);
    }
}

TEST(VulkanSceneUboPacking, RemapsProjectionDepthAndReportsMissingProjection)
{
    glm::mat4 transform(1.0f);
    transform[3][2]   = 0.25f;
    const auto packed = PackGlobals({{"u_ViewProjection", transform},
                                     {"u_LightSpaceMatrix", transform},
                                     {"u_CascadeLightSpaceMatrices[2]", transform},
                                     {"u_ViewMatrix", transform}},
                                    {}, {}, {}, true);
    EXPECT_FALSE(packed.InvalidViewProjection);
    EXPECT_FLOAT_EQ(packed.Global.ViewProjection[2][2], 0.5f);
    EXPECT_FLOAT_EQ(packed.Global.ViewProjection[3][2], 0.625f);
    EXPECT_FLOAT_EQ(packed.Global.LightSpaceMatrix[3][2], 0.625f);
    EXPECT_FLOAT_EQ(packed.Global.CascadeLightSpaceMatrices[2][3][2], 0.625f);
    EXPECT_FLOAT_EQ(packed.Global.ViewMatrix[3][2], 0.25f);
    EXPECT_TRUE(PackGlobals({}, {}, {}, {}, true).InvalidViewProjection);
    EXPECT_FALSE(PackGlobals({}, {}, {}, {}, false).InvalidViewProjection);
}

TEST(VulkanSceneUboPacking, ClampsLightCountsForGlobalUbo)
{
    const std::unordered_map<std::string, int> counts{
        {"u_NumDirLights", -1}, {"u_NumPointLights", 9}, {"u_NumSpotLights", 5}};
    const auto packed = PackGlobals({}, {}, counts, {}, true);
    EXPECT_TRUE(packed.LightCountsClamped);
    EXPECT_EQ(packed.Global.NumDirLights, 0);
    EXPECT_EQ(packed.Global.NumPointLights, 8);
    EXPECT_EQ(packed.Global.NumSpotLights, 4);

    const auto withoutGlobalUbo = PackGlobals({}, {}, counts, {}, false);
    EXPECT_FALSE(withoutGlobalUbo.LightCountsClamped);
    EXPECT_EQ(withoutGlobalUbo.Global.NumPointLights, 9);
}

TEST(VulkanSceneUboPacking, PreservesMaterialDefaultsAndEntityId)
{
    const auto defaults = PackMaterial({}, {}, {}, {});
    EXPECT_EQ(defaults.Color, glm::vec4(0.0f));
    EXPECT_EQ(defaults.Tiling, glm::vec2(0.0f));
    EXPECT_FLOAT_EQ(defaults.Roughness, 0.0f);
    EXPECT_EQ(defaults.HasTexture, 0);
    EXPECT_EQ(defaults.EntityID, 0);

    const auto material = PackMaterial({}, {}, {{"u_Roughness", 0.75f}}, {{"u_EntityID", 42}, {"u_HasTexture", 1}});
    EXPECT_FLOAT_EQ(material.Roughness, 0.75f);
    EXPECT_EQ(material.EntityID, 42);
    EXPECT_EQ(material.HasTexture, 1);
}

TEST(VulkanSceneUboPacking, LastMaterialSlotFitsAllocatedBuffer)
{
    const uint32_t lastOffset = (MaterialRingSlots - 1) * MaterialRingStride;
    EXPECT_TRUE(MaterialRingHasSpace(lastOffset));
    EXPECT_LE(lastOffset + MaterialPayloadSize, MaterialRingSize);
    EXPECT_FALSE(MaterialRingHasSpace(lastOffset + MaterialRingStride));
}
