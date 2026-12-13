#pragma once

#include "Core/Base.h"
#include "Renderer/Framebuffer.h"
#include "Renderer/PostProcessing.h"

#include <functional>

namespace Engine
{

    class SceneRenderer;
    class EditorViewportController;
    class Scene;

    class RenderSettingsPanel
    {
    public:
        RenderSettingsPanel() = default;

        void SetContext(SceneRenderer*          sceneRenderer,
                        PostProcessingSettings* postProcessingSettings,
                        Ref<Framebuffer>        hdrFramebuffer,
                        Ref<Scene>              scene,
                        bool*                   showPhysicsColliders,
                        bool*                   showMeshSDFBounds);

        void SetScene(const Ref<Scene>& scene) { m_Scene = scene; }
        void SetViewport(EditorViewportController& viewport) { m_Viewport = &viewport; }
        void SetHDRFramebuffer(const Ref<Framebuffer>& fb) { m_HDRFramebuffer = fb; }
        void SetReadOnly(bool readOnly) { m_ReadOnly = readOnly; }

        using MSAAChangedCallback = std::function<void(uint32_t samples)>;
        void SetMSAAChangedCallback(MSAAChangedCallback callback) { m_OnMSAAChanged = std::move(callback); }

        void OnImGuiRender();

    private:
        SceneRenderer*            m_SceneRenderer          = nullptr;
        EditorViewportController* m_Viewport               = nullptr;
        bool                      m_Uncapped               = false;
        bool                      m_PreviousVSync          = false;
        bool                      m_PreviousLimit          = false;
        PostProcessingSettings*   m_PostProcessingSettings = nullptr;
        Ref<Framebuffer>          m_HDRFramebuffer;
        Ref<Scene>                m_Scene;
        bool*                     m_ShowPhysicsColliders = nullptr;
        bool*                     m_ShowMeshSDFBounds    = nullptr;
        MSAAChangedCallback       m_OnMSAAChanged;
        bool                      m_ReadOnly = false;
    };

} // namespace Engine
