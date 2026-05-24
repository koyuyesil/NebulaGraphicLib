#include "OpenGLBackend.h"

#include <stdexcept>
#include <utility>
// OpenGLBackend.cpp en baþýna
#if defined(_WIN32) && defined(NEBULA_ENABLE_OPENGL)
#pragma comment(lib, "opengl32.lib")
#endif
// OpenGLBackend.cpp içinde, glad.h'den önce:
#if defined(NEBULA_ENABLE_OPENGL)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <glad/glad.h>  // veya #include <GL/glew.h>
#endif

namespace Nebula
{
    namespace
    {
        struct OpenGLMeshResource final : BackendResource
        {
#if defined(NEBULA_ENABLE_OPENGL)
            ~OpenGLMeshResource() override
            {
                if (indexBuffer != 0)
                {
                    glDeleteBuffers(1, &indexBuffer);
                }

                if (vertexBuffer != 0)
                {
                    glDeleteBuffers(1, &vertexBuffer);
                }

                if (vertexArray != 0)
                {
                    glDeleteVertexArrays(1, &vertexArray);
                }
            }
#endif

            uint32_t vertexArray = 0;
            uint32_t vertexBuffer = 0;
            uint32_t indexBuffer = 0;
            uint32_t indexCount = 0;
        };

        struct OpenGLTextureResource final : BackendResource
        {
            uint32_t texture = 0;
        };

        struct OpenGLShaderResource final : BackendResource
        {
            uint32_t program = 0;
        };

#if defined(NEBULA_ENABLE_OPENGL)
        uint32_t CompileStage(uint32_t stage, const std::string& source)
        {
            const char* sourceText = source.c_str();
            const uint32_t shader = glCreateShader(stage);
            glShaderSource(shader, 1, &sourceText, nullptr);
            glCompileShader(shader);
            return shader;
        }
#endif
    }

    BackendType OpenGLBackend::GetType() const
    {
        return BackendType::OpenGL;
    }

    void OpenGLBackend::Initialize(const BackendInitInfo& info)
    {
#if defined(NEBULA_ENABLE_OPENGL)
        // Context oluþtur ve aktif et
        HWND hwnd = (HWND)info.nativeWindow;
        if (!hwnd) return;

        HDC hdc = GetDC(hwnd);

        PIXELFORMATDESCRIPTOR pfd = {};
        pfd.nSize = sizeof(PIXELFORMATDESCRIPTOR);
        pfd.nVersion = 1;
        pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
        pfd.iPixelType = PFD_TYPE_RGBA;
        pfd.cColorBits = 32;
        pfd.cDepthBits = 24;
        pfd.cStencilBits = 8;

        int pixelFormat = ChoosePixelFormat(hdc, &pfd);
        SetPixelFormat(hdc, pixelFormat, &pfd);

        HGLRC glrc = wglCreateContext(hdc);
        wglMakeCurrent(hdc, glrc);

        // ÞÝMDÝ GLAD veya GLEW baþlat
        if (!gladLoadGL()) return;

        glEnable(GL_DEPTH_TEST);
        SetAntiAliasingEnabled(true);

        // Handle'larý sakla (Shutdown'da kullanmak için)
        m_hdc = hdc;
        m_glrc = glrc;
        m_hwnd = hwnd;

        m_initialized = true;
#else
        (void)info;
        m_initialized = true;
#endif
    }

    void OpenGLBackend::BeginFrame(float clearR, float clearG, float clearB, float clearA)
    {
#if defined(NEBULA_ENABLE_OPENGL)
        glClearColor(clearR, clearG, clearB, clearA);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
#else
        (void)clearR;
        (void)clearG;
        (void)clearB;
        (void)clearA;
#endif
    }

    void OpenGLBackend::Execute(const CommandBuffer& commandBuffer)
    {
        for (const DrawCommand& command : commandBuffer.GetCommands())
        {
            const auto meshResource = std::static_pointer_cast<OpenGLMeshResource>(command.mesh->GetNativeResource());
            const auto shaderResource = std::static_pointer_cast<OpenGLShaderResource>(command.material->GetShader()->GetNativeResource());

#if defined(NEBULA_ENABLE_OPENGL)
            glUseProgram(shaderResource->program);
            glBindVertexArray(meshResource->vertexArray);
            GLenum mode = GL_TRIANGLES;
            if (command.mesh->GetDescription().topology == PrimitiveTopology::Lines) mode = GL_LINES;
            else if (command.mesh->GetDescription().topology == PrimitiveTopology::Points) mode = GL_POINTS;
            glDrawElements(mode, static_cast<int>(meshResource->indexCount), GL_UNSIGNED_INT, nullptr);
            glBindVertexArray(0);
#else
            (void)meshResource;
            (void)shaderResource;
#endif
        }
    }

    void OpenGLBackend::EndFrame()
    {
#if defined(NEBULA_ENABLE_OPENGL)
        if (m_hdc)
            SwapBuffers(m_hdc);
#endif
    }

    void OpenGLBackend::Shutdown()
    {
#if defined(NEBULA_ENABLE_OPENGL)
        if (m_glrc)
        {
            wglMakeCurrent(NULL, NULL);
            wglDeleteContext(m_glrc);
            m_glrc = nullptr;
        }
        if (m_hdc && m_hwnd)
        {
            ReleaseDC(m_hwnd, m_hdc);
            m_hdc = nullptr;
        }
#endif
        m_initialized = false;
    }

    void OpenGLBackend::SetAntiAliasingEnabled(bool enabled)
    {
        m_antialiasingEnabled = enabled;
#if defined(NEBULA_ENABLE_OPENGL)
        if (m_antialiasingEnabled)
        {
            glEnable(GL_MULTISAMPLE);
            glEnable(GL_LINE_SMOOTH);
            glHint(GL_LINE_SMOOTH_HINT, GL_NICEST);
        }
        else
        {
            glDisable(GL_LINE_SMOOTH);
            glDisable(GL_MULTISAMPLE);
        }
#endif
    }

    std::shared_ptr<Mesh> OpenGLBackend::CreateMesh(const MeshDescription& description)
    {
        auto resource = std::make_shared<OpenGLMeshResource>();
        resource->indexCount = static_cast<uint32_t>(description.indices.size());

#if defined(NEBULA_ENABLE_OPENGL)
        glGenVertexArrays(1, &resource->vertexArray);
        glBindVertexArray(resource->vertexArray);

        glGenBuffers(1, &resource->vertexBuffer);
        glBindBuffer(GL_ARRAY_BUFFER, resource->vertexBuffer);
        glBufferData(GL_ARRAY_BUFFER,
            static_cast<GLsizeiptr>(description.vertices.size() * sizeof(float)),
            description.vertices.data(),
            GL_STATIC_DRAW);

        glGenBuffers(1, &resource->indexBuffer);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, resource->indexBuffer);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER,
            static_cast<GLsizeiptr>(description.indices.size() * sizeof(uint32_t)),
            description.indices.data(),
            GL_STATIC_DRAW);

        for (const VertexAttribute& attribute : description.layout)
        {
            glEnableVertexAttribArray(attribute.location);
            glVertexAttribPointer(attribute.location,
                static_cast<int>(attribute.componentCount),
                GL_FLOAT,
                GL_FALSE,
                static_cast<int>(description.vertexStrideBytes),
                reinterpret_cast<const void*>(static_cast<uintptr_t>(attribute.offset)));
        }

        glBindVertexArray(0);
#endif

        return std::make_shared<Mesh>(description, resource);
    }

    std::shared_ptr<Texture> OpenGLBackend::CreateTexture(const TextureDescription& description)
    {
        auto resource = std::make_shared<OpenGLTextureResource>();

#if defined(NEBULA_ENABLE_OPENGL)
        glGenTextures(1, &resource->texture);
        glBindTexture(GL_TEXTURE_2D, resource->texture);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, static_cast<int>(description.width), static_cast<int>(description.height), 0,
            GL_RGBA, GL_UNSIGNED_BYTE, description.pixels.empty() ? nullptr : description.pixels.data());
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
#endif

        return std::make_shared<Texture>(description, resource);
    }

    std::shared_ptr<Shader> OpenGLBackend::CreateShader(const ShaderDescription& description)
    {
        if (description.language != ShaderLanguage::GLSL)
        {
            throw std::invalid_argument("OpenGLBackend only accepts GLSL shaders.");
        }

        auto resource = std::make_shared<OpenGLShaderResource>();

#if defined(NEBULA_ENABLE_OPENGL)
        const uint32_t vertexShader = CompileStage(GL_VERTEX_SHADER, description.vertexSource);
        const uint32_t fragmentShader = CompileStage(GL_FRAGMENT_SHADER, description.fragmentOrPixelSource);

        resource->program = glCreateProgram();
        glAttachShader(resource->program, vertexShader);
        glAttachShader(resource->program, fragmentShader);
        glLinkProgram(resource->program);

        glDeleteShader(vertexShader);
        glDeleteShader(fragmentShader);
#endif

        return std::make_shared<Shader>(description, resource);
    }

    std::shared_ptr<Material> OpenGLBackend::CreateMaterial(std::shared_ptr<Shader> shader)
    {
        if (!shader || shader->GetDescription().language != ShaderLanguage::GLSL)
        {
            throw std::invalid_argument("OpenGL material requires a GLSL shader.");
        }

        return std::make_shared<Material>(std::move(shader));
    }
}
