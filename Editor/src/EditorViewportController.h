#pragma once

#include "Core/Base.h"
#include "Core/Timestep.h"
#include "Events/Event.h"
#include "Renderer/EditorCamera.h"
#include "Renderer/Framebuffer.h"

#include <functional>
#include <glm/glm.hpp>

namespace Engine
{

    class Scene;

    struct EditorViewportContext
    {
        glm::vec2 Size       = {1280.0f, 720.0f};
        glm::vec2 RenderSize = {1280.0f, 720.0f};
        glm::vec2 Bounds[2]  = {};
        bool      Focused    = false;
        bool      Hovered    = false;
    };

    class EditorViewportController
    {
    public:
        using ResizeCallback = std::function<void(uint32_t, uint32_t)>;

        void Initialize(uint32_t width = 1280, uint32_t height = 720);
        void OnUpdate(Timestep ts, Scene& activeScene);
        void OnEvent(Event& event);

        EditorViewportContext BeginViewportWindow();
        void                  EndViewportWindow();

        void SetResizeCallback(ResizeCallback callback) { m_OnResize = std::move(callback); }

        const Ref<Framebuffer>& GetFramebuffer() const { return m_Framebuffer; }
        const Ref<Framebuffer>& GetHDRFramebuffer() const { return m_HDRFramebuffer; }
        const Ref<Framebuffer>& GetPickingFramebuffer() const
        {
            return m_PickFromHDR ? m_HDRFramebuffer : m_PickingFramebuffer;
        }
        void          SetPickFromHDR(bool enabled) { m_PickFromHDR = enabled; }
        void          SetHDRFramebuffer(const Ref<Framebuffer>& framebuffer) { m_HDRFramebuffer = framebuffer; }
        EditorCamera& GetCamera() { return m_EditorCamera; }
        const EditorViewportContext& GetContext() const { return m_Context; }
        glm::vec2                    GetRenderSize() const { return m_Context.RenderSize; }
        void                         ApplyMSAASamples(uint32_t samples);
        enum class Resolution
        {
            Auto,
            HD,
            FullHD,
            QHD,
            UHD
        };
        void       SetResolution(Resolution preset) { m_Resolution = preset; }
        Resolution GetResolution() const { return m_Resolution; }

        bool IsShowFpsOverlay() const { return m_ShowFpsOverlay; }
        void ToggleFpsOverlay() { m_ShowFpsOverlay = !m_ShowFpsOverlay; }

    private:
        Ref<Framebuffer>      m_Framebuffer;
        Ref<Framebuffer>      m_HDRFramebuffer;
        Ref<Framebuffer>      m_PickingFramebuffer;
        bool                  m_PickFromHDR = false;
        EditorCamera          m_EditorCamera;
        EditorViewportContext m_Context;
        glm::vec2             m_TargetSize     = {1280.0f, 720.0f};
        Resolution            m_Resolution     = Resolution::Auto;
        bool                  m_ShowFpsOverlay = true;
        ResizeCallback        m_OnResize;
    };

} // namespace Engine
