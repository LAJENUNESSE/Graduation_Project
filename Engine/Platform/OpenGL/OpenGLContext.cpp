#include "engpch.h"
#include "Platform/OpenGL/OpenGLContext.h"

// clang-format off
#include <glad/gl.h>
#include <GLFW/glfw3.h>
// clang-format on

#include "Core/Assert.h"
#include "Core/Log.h"
#include "Debug/PerformanceMonitor.h"

namespace Engine
{

    OpenGLContext::OpenGLContext(GLFWwindow* windowHandle) : m_WindowHandle(windowHandle)
    {
        ENGINE_CORE_RELEASE_ASSERT(windowHandle, "Window handle is null!");
    }

    void OpenGLContext::Init()
    {
        glfwMakeContextCurrent(m_WindowHandle);
        int version = gladLoadGL(glfwGetProcAddress);
        ENGINE_CORE_RELEASE_ASSERT(version, "Failed to initialize Glad!");

        ENGINE_CORE_INFO("OpenGL Info:");
        ENGINE_CORE_INFO("  Vendor:   {0}", reinterpret_cast<const char*>(glGetString(GL_VENDOR)));
        ENGINE_CORE_INFO("  Renderer: {0}", reinterpret_cast<const char*>(glGetString(GL_RENDERER)));
        ENGINE_CORE_INFO("  Version:  {0}", reinterpret_cast<const char*>(glGetString(GL_VERSION)));
    }

    void OpenGLContext::BeginRenderFrame()
    {
        PerformanceMonitor::Get().GetFrameGPUTimer().Begin();
    }

    void OpenGLContext::EndRenderFrame()
    {
        PerformanceMonitor::Get().GetFrameGPUTimer().End();
    }

    void OpenGLContext::SwapBuffers()
    {
        glfwSwapBuffers(m_WindowHandle);
    }

} // namespace Engine
