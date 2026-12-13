#include "engpch.h"
#include "Core/Log.h"
#include "Platform/OpenGL/OpenGLGPUTimerQuery.h"
#include "Renderer/RendererAPI.h"

#include <glad/gl.h>

#include <cstdlib>
#include <cstring>

namespace Engine
{

    namespace
    {
        bool ContainsToken(const char* str, const char* token)
        {
            return str && token && std::strstr(str, token) != nullptr;
        }
    } // namespace

    OpenGLGPUTimerQuery::OpenGLGPUTimerQuery(bool wholeFrame) : m_WholeFrame(wholeFrame)
    {
        if (RendererAPI::GetAPI() != RendererAPI::API::OpenGL)
        {
            m_Disabled = true;
            return;
        }

        const char* disableEnv = std::getenv("ENGINE_DISABLE_GPU_TIMER");
        bool        envDisable = disableEnv && disableEnv[0] == '1';

        const char* vendor       = reinterpret_cast<const char*>(glGetString(GL_VENDOR));
        const char* renderer     = reinterpret_cast<const char*>(glGetString(GL_RENDERER));
        bool        vmwareDriver = ContainsToken(vendor, "VMware") || ContainsToken(renderer, "SVGA3D");

        m_Disabled = envDisable || vmwareDriver;
        if (m_Disabled)
        {
            ENGINE_WARN("[Perf] GPU timer query disabled (driver compatibility mode).");
            return;
        }

        if (m_WholeFrame)
        {
            for (auto& pair : m_Stamps)
                glGenQueries(2, pair);
        }
        else
            glGenQueries(2, m_QueryIDs);
    }

    OpenGLGPUTimerQuery::~OpenGLGPUTimerQuery()
    {
        // Resources should already be freed by Destroy().
        // Do NOT call glDeleteQueries here — the GL context may be gone.
    }

    void OpenGLGPUTimerQuery::Destroy()
    {
        if (m_Disabled)
            return;

        if (m_WholeFrame)
        {
            for (auto& pair : m_Stamps)
                glDeleteQueries(2, pair);
            m_Disabled = true;
        }
        else if (m_QueryIDs[0] != 0)
        {
            glDeleteQueries(2, m_QueryIDs);
            m_QueryIDs[0] = 0;
            m_QueryIDs[1] = 0;
        }
    }

    void OpenGLGPUTimerQuery::Begin()
    {
        m_HasValidResult = false;

        if (m_Disabled)
            return;

        if (m_WholeFrame)
        {
            const auto& pair = m_Stamps[m_Slot];
            if (m_Filled)
            {
                GLuint ready = GL_FALSE;
                glGetQueryObjectuiv(pair[1], GL_QUERY_RESULT_AVAILABLE, &ready);
                if (ready)
                {
                    GLuint64 start = 0, end = 0;
                    glGetQueryObjectui64v(pair[0], GL_QUERY_RESULT, &start);
                    glGetQueryObjectui64v(pair[1], GL_QUERY_RESULT, &end);
                    if (end > start)
                    {
                        m_ElapsedMs      = static_cast<float>(end - start) * 1e-6f;
                        m_HasValidResult = true;
                    }
                }
            }
            glQueryCounter(pair[0], GL_TIMESTAMP);
            return;
        }

        // Read previous frame's result (if available)
        if (m_FrameCount >= 2)
        {
            int    previousIndex = 1 - m_CurrentIndex;
            GLuint available     = m_BlockingReadback ? GL_TRUE : GL_FALSE;
            if (!m_BlockingReadback)
                glGetQueryObjectuiv(m_QueryIDs[previousIndex], GL_QUERY_RESULT_AVAILABLE, &available);
            if (available == GL_TRUE)
            {
                GLuint64 elapsed = 0;
                glGetQueryObjectui64v(m_QueryIDs[previousIndex], GL_QUERY_RESULT, &elapsed);
                m_ElapsedMs      = static_cast<float>(elapsed) / 1000000.0f; // ns -> ms
                m_HasValidResult = true;
            }
        }

        glBeginQuery(GL_TIME_ELAPSED, m_QueryIDs[m_CurrentIndex]);
        m_QueryActive = true;
    }

    void OpenGLGPUTimerQuery::End()
    {
        if (m_Disabled)
            return;

        if (m_WholeFrame)
        {
            glQueryCounter(m_Stamps[m_Slot][1], GL_TIMESTAMP);
            m_Slot = (m_Slot + 1) % FrameSlots;
            if (m_Slot == 0)
                m_Filled = true;
            return;
        }
        if (m_QueryActive)
        {
            glEndQuery(GL_TIME_ELAPSED);
            m_CurrentIndex = 1 - m_CurrentIndex; // Swap buffer
            m_QueryActive  = false;
            m_FrameCount++;
        }
    }

} // namespace Engine
