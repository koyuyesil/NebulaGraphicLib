#include "OpenGLBackend.h"
#include "../../RenderCore/BlockCompression.h"

#if defined(NEBULA_ENABLE_OPENGL)
#pragma comment(lib, "opengl32.lib")
#include <glad/glad.h>
#endif

#include <algorithm>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>

namespace Nebula
{
    namespace
    {
#if defined(NEBULA_ENABLE_OPENGL)
        // Eşzamansız okumalar: bilet -> kopya buffer + çit (fence).
        struct PendingReadback { GLuint buffer = 0; GLsync fence = nullptr; GLsizeiptr size = 0; };
        std::unordered_map<uint32_t, PendingReadback> g_readbacks;
        uint32_t g_nextReadbackTicket = 1;

        void ReleaseReadback(PendingReadback& r)
        {
            if (r.fence) glDeleteSync(r.fence);
            if (r.buffer) glDeleteBuffers(1, &r.buffer);
            r = {};
        }
#endif

        struct OpenGLMeshResource final : BackendResource
        {
#if defined(NEBULA_ENABLE_OPENGL)
            ~OpenGLMeshResource() override
            {
                if (indexBuffer != 0) glDeleteBuffers(1, &indexBuffer);
                if (vertexBuffer != 0) glDeleteBuffers(1, &vertexBuffer);
                if (vertexArray != 0) glDeleteVertexArrays(1, &vertexArray);
            }
#endif

            uint32_t vertexArray = 0;
            uint32_t vertexBuffer = 0;
            uint32_t indexBuffer = 0;
            uint32_t indexCount = 0;
        };

        struct OpenGLTextureResource final : BackendResource
        {
#if defined(NEBULA_ENABLE_OPENGL)
            ~OpenGLTextureResource() override
            {
                if (texture != 0) glDeleteTextures(1, &texture);
            }
#endif
            uint32_t texture = 0;
        };

        struct OpenGLShaderResource final : BackendResource
        {
#if defined(NEBULA_ENABLE_OPENGL)
            ~OpenGLShaderResource() override
            {
                if (program != 0) glDeleteProgram(program);
            }
#endif
            uint32_t program = 0;
            int dataLocation = -1;
            int frameLocation = -1;          // u_Frame (yoksa -1)
            uint32_t uploadedFrameVersion = 0;
        };

        struct OpenGLBufferResource final : BackendResource
        {
#if defined(NEBULA_ENABLE_OPENGL)
            ~OpenGLBufferResource() override
            {
                if (buffer != 0) glDeleteBuffers(1, &buffer);
            }
#endif
            uint32_t buffer = 0;
        };

        struct OpenGLComputeShaderResource final : BackendResource
        {
#if defined(NEBULA_ENABLE_OPENGL)
            ~OpenGLComputeShaderResource() override
            {
                if (program != 0) glDeleteProgram(program);
            }
#endif
            uint32_t program = 0;
            int dataLocation = -1;
        };

        // Framebuffer object (FBO). Tek örnekli hedefte renk bir dokudur (shader'da okunabilir);
        // MSAA hedefte renk ve derinlik çok örnekli renderbuffer'dır ve glBlitFramebuffer ile çözülür.
        struct OpenGLRenderTargetResource final : BackendResource
        {
#if defined(NEBULA_ENABLE_OPENGL)
            ~OpenGLRenderTargetResource() override
            {
                if (framebuffer != 0) glDeleteFramebuffers(1, &framebuffer);
                if (colorTexture != 0) glDeleteTextures(1, &colorTexture);
                if (colorRenderbuffer != 0) glDeleteRenderbuffers(1, &colorRenderbuffer);
                if (depthRenderbuffer != 0) glDeleteRenderbuffers(1, &depthRenderbuffer);
                if (depthTexture != 0) glDeleteTextures(1, &depthTexture);
            }
#endif
            uint32_t framebuffer = 0;
            uint32_t colorTexture = 0;
            uint32_t depthTexture = 0;       // yalnız Depth32F hedefte (gölge haritası; karşılaştırmalı örnekleme)
            uint32_t colorRenderbuffer = 0;
            uint32_t depthRenderbuffer = 0;
            uint32_t width = 0;
            uint32_t height = 0;
            uint32_t samples = 1;
            bool hasDepth = false;
        };

#if defined(NEBULA_ENABLE_OPENGL)
        uint32_t CompileStage(uint32_t stage, const std::string& source, const std::string& debugName)
        {
            const char* sourceText = source.c_str();
            const uint32_t shader = glCreateShader(stage);
            glShaderSource(shader, 1, &sourceText, nullptr);
            glCompileShader(shader);

            GLint ok = GL_FALSE;
            glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
            if (ok != GL_TRUE)
            {
                GLint length = 0;
                glGetShaderiv(shader, GL_INFO_LOG_LENGTH, &length);
                std::string log(static_cast<size_t>(std::max(length, 1)), '\0');
                glGetShaderInfoLog(shader, length, nullptr, log.data());
                glDeleteShader(shader);
                throw std::runtime_error("GLSL derleme hatasi (" + debugName + ", " +
                    (stage == GL_VERTEX_SHADER ? "vertex" : stage == GL_COMPUTE_SHADER ? "compute" : "fragment") + "):\n" + log);
            }
            return shader;
        }

        GLenum ToInternalFormat(TextureFormat format)
        {
            switch (format)
            {
            case TextureFormat::RGBA16F: return GL_RGBA16F;
            case TextureFormat::RGBA32F: return GL_RGBA32F;
            case TextureFormat::R8: return GL_R8;
            case TextureFormat::RGBA8_SRGB: return GL_SRGB8_ALPHA8;
            case TextureFormat::Depth32F: return GL_DEPTH_COMPONENT32F;
            default: return GL_RGBA8;
            }
        }

        // GL_ARB_texture_filter_anisotropic (OpenGL 4.6 çekirdeğinde) sabitleri.
        constexpr GLenum TextureMaxAnisotropy = 0x84FE;
        constexpr GLenum MaxTextureMaxAnisotropy = 0x84FF;

        void ApplyCull(CullMode cull)
        {
            if (cull == CullMode::None) { glDisable(GL_CULL_FACE); return; }
            glEnable(GL_CULL_FACE);
            glFrontFace(GL_CCW);
            glCullFace(cull == CullMode::Back ? GL_BACK : GL_FRONT);
        }

        using PFN_wglSwapIntervalEXT = BOOL(WINAPI*)(int);
        using PFN_wglCreateContextAttribsARB = HGLRC(WINAPI*)(HDC, HGLRC, const int*);

        // WGL_ARB_create_context / WGL_ARB_create_context_profile
        constexpr int WGL_CONTEXT_MAJOR_VERSION_ARB = 0x2091;
        constexpr int WGL_CONTEXT_MINOR_VERSION_ARB = 0x2092;
        constexpr int WGL_CONTEXT_FLAGS_ARB = 0x2094;
        constexpr int WGL_CONTEXT_PROFILE_MASK_ARB = 0x9126;
        constexpr int WGL_CONTEXT_CORE_PROFILE_BIT_ARB = 0x00000001;
        constexpr int WGL_CONTEXT_FORWARD_COMPATIBLE_BIT_ARB = 0x0002;

        int LinkProgramOrThrow(uint32_t program, const std::string& debugName)
        {
            glLinkProgram(program);
            GLint linked = GL_FALSE;
            glGetProgramiv(program, GL_LINK_STATUS, &linked);
            if (linked != GL_TRUE)
            {
                GLint length = 0;
                glGetProgramiv(program, GL_INFO_LOG_LENGTH, &length);
                std::string log(static_cast<size_t>(std::max(length, 1)), '\0');
                glGetProgramInfoLog(program, length, nullptr, log.data());
                throw std::runtime_error("GLSL link hatasi (" + debugName + "):\n" + log);
            }
            return glGetUniformLocation(program, "u_Data");
        }

        void ApplyBlend(BlendMode blend)
        {
            switch (blend)
            {
            case BlendMode::Opaque:   glDisable(GL_BLEND); break;
            case BlendMode::Alpha:    glEnable(GL_BLEND); glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA); break;
            case BlendMode::Additive: glEnable(GL_BLEND); glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE, GL_ONE, GL_ONE_MINUS_SRC_ALPHA); break;
            case BlendMode::Multiply: glEnable(GL_BLEND); glBlendFuncSeparate(GL_ZERO, GL_SRC_COLOR, GL_ZERO, GL_ONE); break;
            case BlendMode::Premultiplied: glEnable(GL_BLEND); glBlendFuncSeparate(GL_ONE, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA); break;
            case BlendMode::DualSource: glEnable(GL_BLEND); glBlendFuncSeparate(GL_ONE, GL_SRC1_COLOR, GL_ONE, GL_ZERO); break;
            }
        }
#endif
    }

    BackendType OpenGLBackend::GetType() const
    {
        return BackendType::OpenGL;
    }

    void OpenGLBackend::Initialize(const BackendInitInfo& info)
    {
        m_width = m_passWidth = info.width;
        m_height = m_passHeight = info.height;
        m_antialiasingEnabled = info.antialiasingEnabled;
#if defined(NEBULA_ENABLE_OPENGL)
        HWND hwnd = static_cast<HWND>(info.nativeWindow);
        if (!hwnd)
        {
            throw std::invalid_argument("OpenGLBackend requires a valid HWND in BackendInitInfo::nativeWindow.");
        }

        HDC hdc = GetDC(hwnd);
        // Pencerenin kendi framebuffer'ı tek örneklidir: sahne MSAA'lı FBO'ya çizilip çözülür.
        PIXELFORMATDESCRIPTOR pfd = {};
        pfd.nSize = sizeof(PIXELFORMATDESCRIPTOR);
        pfd.nVersion = 1;
        pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
        pfd.iPixelType = PFD_TYPE_RGBA;
        pfd.cColorBits = 32;
        pfd.cDepthBits = 24;
        pfd.cStencilBits = 8;
        const int pixelFormat = ChoosePixelFormat(hdc, &pfd);
        if (pixelFormat == 0 || !SetPixelFormat(hdc, pixelFormat, &pfd))
        {
            ReleaseDC(hwnd, hdc);
            throw std::runtime_error("SetPixelFormat failed.");
        }

        // Önce geçici (eski tip) bir context: wglCreateContextAttribsARB ancak bir context aktifken alınabilir.
        HGLRC legacy = wglCreateContext(hdc);
        if (!legacy || !wglMakeCurrent(hdc, legacy))
        {
            ReleaseDC(hwnd, hdc);
            throw std::runtime_error("OpenGL context olusturulamadi.");
        }

        // Ardından açık sürümlü core profil context (WGL_ARB_create_context_profile).
        // 4.3: compute shader + SSBO için gereken en düşük sürüm. Yoksa 3.3 core ile grafik devam eder.
        HGLRC glrc = nullptr;
        if (auto createContextAttribs = reinterpret_cast<PFN_wglCreateContextAttribsARB>(wglGetProcAddress("wglCreateContextAttribsARB")))
        {
            const int versions[][2] = { { 4, 6 }, { 4, 5 }, { 4, 3 }, { 3, 3 } };
            for (const auto& v : versions)
            {
                const int attributes[] = {
                    WGL_CONTEXT_MAJOR_VERSION_ARB, v[0],
                    WGL_CONTEXT_MINOR_VERSION_ARB, v[1],
                    WGL_CONTEXT_PROFILE_MASK_ARB, WGL_CONTEXT_CORE_PROFILE_BIT_ARB,
                    WGL_CONTEXT_FLAGS_ARB, WGL_CONTEXT_FORWARD_COMPATIBLE_BIT_ARB,
                    0
                };
                glrc = createContextAttribs(hdc, nullptr, attributes);
                if (glrc) break;
            }
        }
        if (glrc)
        {
            wglMakeCurrent(hdc, glrc);
            wglDeleteContext(legacy);
        }
        else
        {
            glrc = legacy; // sürücü WGL_ARB_create_context sunmuyorsa eski context ile devam
        }

        if (!gladLoadGL())
        {
            throw std::runtime_error("gladLoadGL basarisiz (en az OpenGL 3.3 gerekli).");
        }
        m_supportsCompute = GLVersion.major > 4 || (GLVersion.major == 4 && GLVersion.minor >= 3);
        m_supportsDoubles = m_supportsCompute; // GL_ARB_gpu_shader_fp64 4.0'dan beri çekirdekte
        {
            const char* renderer = reinterpret_cast<const char*>(glGetString(GL_RENDERER));
            const char* version = reinterpret_cast<const char*>(glGetString(GL_VERSION));
            m_deviceDescription = std::string(renderer ? renderer : "?") + " | OpenGL " + (version ? version : "?");
        }

        m_hdc = hdc;
        m_glrc = glrc;
        m_hwnd = hwnd;

        {
            bool anisotropic = GLVersion.major > 4 || (GLVersion.major == 4 && GLVersion.minor >= 6);
            GLint extensionCount = 0;
            glGetIntegerv(GL_NUM_EXTENSIONS, &extensionCount);
            for (GLint i = 0; i < extensionCount && !anisotropic; ++i)
            {
                const char* name = reinterpret_cast<const char*>(glGetStringi(GL_EXTENSIONS, static_cast<GLuint>(i)));
                if (name && (std::string(name) == "GL_EXT_texture_filter_anisotropic" || std::string(name) == "GL_ARB_texture_filter_anisotropic")) anisotropic = true;
            }
            if (anisotropic) glGetFloatv(MaxTextureMaxAnisotropy, &m_maxAnisotropy);
            m_maxAnisotropy = std::clamp(m_maxAnisotropy, 1.0f, 16.0f);
        }

        GLint maxSamples = 1;
        glGetIntegerv(GL_MAX_SAMPLES, &maxSamples);
        m_maxSampleCount = static_cast<uint32_t>(std::clamp(maxSamples, 1, 8));

        glGenVertexArrays(1, &m_emptyVertexArray);

        glEnable(GL_DEPTH_TEST);
        glDepthFunc(GL_LEQUAL);
        glEnable(GL_PROGRAM_POINT_SIZE);
        glViewport(0, 0, static_cast<GLsizei>(m_width), static_cast<GLsizei>(m_height));
        SetAntiAliasingEnabled(info.antialiasingEnabled);
        SetVSyncEnabled(info.vsyncEnabled);

        m_initialized = true;
#else
        (void)info;
        m_initialized = true;
#endif
    }

    void OpenGLBackend::Resize(uint32_t width, uint32_t height)
    {
        m_width = width;
        m_height = height;
        if (m_currentFramebuffer == 0)
        {
            m_passWidth = width;
            m_passHeight = height;
        }
    }

    void OpenGLBackend::BeginFrame(float clearR, float clearG, float clearB, float clearA)
    {
        const float clearColor[] = { clearR, clearG, clearB, clearA };
        BeginRenderPass(nullptr, clearColor, true);
    }

    uint32_t OpenGLBackend::GetMaxSampleCount() const
    {
        return m_maxSampleCount;
    }

    std::shared_ptr<RenderTarget> OpenGLBackend::CreateRenderTarget(const RenderTargetDescription& description)
    {
        auto resource = std::make_shared<OpenGLRenderTargetResource>();
        resource->width = std::max(1u, description.width);
        resource->height = std::max(1u, description.height);
        resource->samples = std::max(1u, std::min(description.sampleCount, m_maxSampleCount));
        resource->hasDepth = description.withDepth;
#if defined(NEBULA_ENABLE_OPENGL)
        const GLenum internalFormat = ToInternalFormat(description.format);
        const GLsizei w = static_cast<GLsizei>(resource->width);
        const GLsizei h = static_cast<GLsizei>(resource->height);
        const GLsizei samples = static_cast<GLsizei>(resource->samples);

        glGenFramebuffers(1, &resource->framebuffer);
        glBindFramebuffer(GL_FRAMEBUFFER, resource->framebuffer);

        if (IsDepthFormat(description.format))
        {
            // Yalnız derinlik: shader sampler2DShadow ile karşılaştırarak okur (donanım 2×2 PCF, doğrusal süzgeç).
            resource->samples = 1;
            resource->hasDepth = true;
            glGenTextures(1, &resource->depthTexture);
            glBindTexture(GL_TEXTURE_2D, resource->depthTexture);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT32F, w, h, 0, GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER);
            const float border[4] = { 1.0f, 1.0f, 1.0f, 1.0f }; // harita dışı: ışıkta
            glTexParameterfv(GL_TEXTURE_2D, GL_TEXTURE_BORDER_COLOR, border);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
            glBindTexture(GL_TEXTURE_2D, 0);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, resource->depthTexture, 0);
            glDrawBuffer(GL_NONE);
            glReadBuffer(GL_NONE);
        }
        else if (resource->samples > 1)
        {
            glGenRenderbuffers(1, &resource->colorRenderbuffer);
            glBindRenderbuffer(GL_RENDERBUFFER, resource->colorRenderbuffer);
            glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples, internalFormat, w, h);
            glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, resource->colorRenderbuffer);
        }
        else
        {
            glGenTextures(1, &resource->colorTexture);
            glBindTexture(GL_TEXTURE_2D, resource->colorTexture);
            glTexImage2D(GL_TEXTURE_2D, 0, static_cast<GLint>(internalFormat), w, h, 0, GL_RGBA,
                description.format == TextureFormat::RGBA32F ? GL_FLOAT : description.format == TextureFormat::RGBA16F ? GL_HALF_FLOAT : GL_UNSIGNED_BYTE, nullptr);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            glBindTexture(GL_TEXTURE_2D, 0);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, resource->colorTexture, 0);
        }

        if (description.withDepth && !IsDepthFormat(description.format))
        {
            glGenRenderbuffers(1, &resource->depthRenderbuffer);
            glBindRenderbuffer(GL_RENDERBUFFER, resource->depthRenderbuffer);
            if (resource->samples > 1)
                glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples, GL_DEPTH24_STENCIL8, w, h);
            else
                glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, w, h);
            glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, resource->depthRenderbuffer);
        }
        glBindRenderbuffer(GL_RENDERBUFFER, 0);

        const GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
        glBindFramebuffer(GL_FRAMEBUFFER, m_currentFramebuffer);
        if (status != GL_FRAMEBUFFER_COMPLETE)
        {
            throw std::runtime_error("OpenGL framebuffer eksik (" + description.debugName + "), durum: " + std::to_string(status));
        }
#endif
        RenderTargetDescription actual = description;
        actual.sampleCount = resource->samples;
        return std::make_shared<RenderTarget>(actual, resource);
    }

    namespace
    {
        // Komutun etiketi: "tür/ad" ya da adsızsa shader adı.
        void MarkDraw(GpuProfiler& profiler, const DrawCommand& command, uint64_t indices)
        {
            if (!profiler.Active()) return;
            const std::string label = command.profileLabel ? command.profileLabel : "";
            const size_t slash = label.find('/');
            if (slash == std::string::npos) profiler.Mark("çizim", command.material->GetShader()->GetDescription().debugName);
            else profiler.Mark(label.substr(0, slash).c_str(), label.substr(slash + 1));
            const bool triangles = command.mesh->GetDescription().topology == PrimitiveTopology::Triangles;
            profiler.Count(1, triangles ? indices / 3 * std::max(1u, command.instanceCount) : 0);
        }

#if defined(NEBULA_ENABLE_OPENGL)
        // Zaman damgaları (GpuProfiler): glQueryCounter(GL_TIMESTAMP), OpenGL 3.3 (ARB_timer_query), nanosaniye.
        class TimestampQueries final : public GpuTimestampSource
        {
        public:
            void BeginSlot(size_t) override {}
            void Stamp(size_t slot, size_t index) override
            {
                std::vector<GLuint>& q = m_slots[slot];
                if (q.size() <= index)
                {
                    const size_t from = q.size();
                    q.resize(index + 64);
                    glGenQueries(static_cast<GLsizei>(q.size() - from), q.data() + from);
                }
                glQueryCounter(q[index], GL_TIMESTAMP);
            }
            void EndSlot(size_t) override {}
            bool Read(size_t slot, size_t count, std::vector<double>& milliseconds) override
            {
                const std::vector<GLuint>& q = m_slots[slot];
                if (count > q.size()) return false;
                milliseconds.resize(count);
                GLuint64 first = 0;
                for (size_t i = 0; i < count; ++i)
                {
                    GLuint64 t = 0;
                    glGetQueryObjectui64v(q[i], GL_QUERY_RESULT, &t);
                    if (i == 0) first = t;
                    milliseconds[i] = double(t - first) * 1e-6;
                }
                return true;
            }
            void Release()
            {
                for (auto& q : m_slots)
                {
                    if (!q.empty()) glDeleteQueries(static_cast<GLsizei>(q.size()), q.data());
                    q.clear();
                }
            }

        private:
            std::vector<GLuint> m_slots[GpuProfiler::RingSize];
        };
        TimestampQueries g_timestamps;
#endif
    }

    void OpenGLBackend::ClearDepth()
    {
#if defined(NEBULA_ENABLE_OPENGL)
        glDepthMask(GL_TRUE);
        glClearDepth(1.0);
        glClear(GL_DEPTH_BUFFER_BIT);
#endif
    }

    void OpenGLBackend::BeginRenderPass(const std::shared_ptr<RenderTarget>& target, const float* clearColor, bool clearDepth)
    {
        if (target)
        {
            const auto rt = std::static_pointer_cast<OpenGLRenderTargetResource>(target->GetNativeResource());
            m_currentFramebuffer = rt->framebuffer;
            m_passWidth = rt->width;
            m_passHeight = rt->height;
        }
        else
        {
            m_currentFramebuffer = 0;
            m_passWidth = m_width;
            m_passHeight = m_height;
        }
#if defined(NEBULA_ENABLE_OPENGL)
        glBindFramebuffer(GL_FRAMEBUFFER, m_currentFramebuffer);
        glViewport(0, 0, static_cast<GLsizei>(m_passWidth), static_cast<GLsizei>(m_passHeight));
        glDisable(GL_SCISSOR_TEST);
        GLbitfield mask = 0;
        if (clearColor)
        {
            glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
            glClearColor(clearColor[0], clearColor[1], clearColor[2], clearColor[3]);
            mask |= GL_COLOR_BUFFER_BIT;
        }
        if (clearDepth)
        {
            glDepthMask(GL_TRUE);
            glClearDepth(1.0);
            glStencilMask(0xFF);
            glClearStencil(0);
            mask |= GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT;
        }
        if (mask) glClear(mask);
#else
        (void)clearColor;
        (void)clearDepth;
#endif
    }

    void OpenGLBackend::ResolveRenderTarget(const std::shared_ptr<RenderTarget>& source, const std::shared_ptr<RenderTarget>& destination)
    {
#if defined(NEBULA_ENABLE_OPENGL)
        const auto src = std::static_pointer_cast<OpenGLRenderTargetResource>(source->GetNativeResource());
        const auto dst = std::static_pointer_cast<OpenGLRenderTargetResource>(destination->GetNativeResource());
        if (src->width != dst->width || src->height != dst->height)
        {
            throw std::invalid_argument("ResolveRenderTarget: kaynak ve hedef ayni boyutta olmali.");
        }
        m_profiler.Mark("ekran", "MSAA çözme");
        glBindFramebuffer(GL_READ_FRAMEBUFFER, src->framebuffer);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, dst->framebuffer);
        glBlitFramebuffer(0, 0, static_cast<GLint>(src->width), static_cast<GLint>(src->height),
            0, 0, static_cast<GLint>(dst->width), static_cast<GLint>(dst->height), GL_COLOR_BUFFER_BIT, GL_NEAREST);
        glBindFramebuffer(GL_FRAMEBUFFER, m_currentFramebuffer);
#else
        (void)source;
        (void)destination;
#endif
    }

    void OpenGLBackend::DrawFullscreen(const FullscreenPass& pass)
    {
#if defined(NEBULA_ENABLE_OPENGL)
        const auto shaderResource = std::static_pointer_cast<OpenGLShaderResource>(pass.shader->GetNativeResource());
        m_profiler.Mark("ekran", pass.shader->GetDescription().debugName);
        m_profiler.Count(1, 1);

        glBindFramebuffer(GL_FRAMEBUFFER, m_currentFramebuffer);
        glViewport(0, 0, static_cast<GLsizei>(m_passWidth), static_cast<GLsizei>(m_passHeight));
        glDisable(GL_DEPTH_TEST);
        glDepthMask(GL_FALSE);
        glDisable(GL_CULL_FACE);
        glDisable(GL_SCISSOR_TEST);
        glDisable(GL_POLYGON_OFFSET_FILL);
        ApplyBlend(pass.blend);
        if (pass.uncoveredOnly)
        {
            glEnable(GL_STENCIL_TEST);
            glStencilMask(0);
            glStencilFunc(GL_EQUAL, 0, 0xFF);
            glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
        }
        else glDisable(GL_STENCIL_TEST);

        glUseProgram(shaderResource->program);
        if (shaderResource->dataLocation >= 0)
        {
            glUniform4fv(shaderResource->dataLocation, static_cast<GLsizei>(DrawConstants::VectorCount), pass.constants.data.data());
        }
        for (size_t i = 0; i < FullscreenPass::MaxInputs; ++i)
        {
            glActiveTexture(GL_TEXTURE0 + static_cast<GLenum>(i));
            GLuint texture = 0;
            if (pass.inputs[i])
            {
                const auto rt = std::static_pointer_cast<OpenGLRenderTargetResource>(pass.inputs[i]->GetNativeResource());
                if (rt->colorTexture == 0) throw std::invalid_argument("DrawFullscreen: MSAA hedef dogrudan okunamaz, once resolve edin.");
                texture = rt->colorTexture;
            }
            glBindTexture(GL_TEXTURE_2D, texture);
        }
        glActiveTexture(GL_TEXTURE0 + static_cast<GLenum>(FullscreenPass::MaxInputs));   // u_Tex3
        glBindTexture(GL_TEXTURE_2D, pass.texture
            ? std::static_pointer_cast<OpenGLTextureResource>(pass.texture->GetNativeResource())->texture : 0);
        for (size_t i = 0; i < pass.extraTextures.size(); ++i)   // u_Tex4, u_Tex5
        {
            glActiveTexture(GL_TEXTURE0 + static_cast<GLenum>(FullscreenPass::MaxInputs + 1 + i));
            glBindTexture(GL_TEXTURE_2D, pass.extraTextures[i]
                ? std::static_pointer_cast<OpenGLTextureResource>(pass.extraTextures[i]->GetNativeResource())->texture : 0);
        }
        glActiveTexture(GL_TEXTURE0);

        glBindVertexArray(m_emptyVertexArray);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        glBindVertexArray(0);
        glDisable(GL_STENCIL_TEST);

        glDepthMask(GL_TRUE);
        glEnable(GL_DEPTH_TEST);
#else
        (void)pass;
#endif
    }

    bool OpenGLBackend::SupportsCompute() const
    {
        return m_supportsCompute;
    }

    bool OpenGLBackend::SupportsDoublePrecisionCompute() const
    {
        return m_supportsDoubles;
    }

    uint64_t OpenGLBackend::GetRenderTargetUITexture(const std::shared_ptr<RenderTarget>& target) const
    {
        if (!target) return 0;
        const auto rt = std::static_pointer_cast<OpenGLRenderTargetResource>(target->GetNativeResource());
        return rt->colorTexture;
    }

    bool OpenGLBackend::IsRenderTargetBottomUp() const { return true; }

    bool OpenGLBackend::ReadRenderTarget(const std::shared_ptr<RenderTarget>& target, std::vector<float>& rgba, uint32_t& width, uint32_t& height)
    {
#if defined(NEBULA_ENABLE_OPENGL)
        uint32_t framebuffer = 0;
        if (target)
        {
            const auto rt = std::static_pointer_cast<OpenGLRenderTargetResource>(target->GetNativeResource());
            if (rt->samples > 1 || rt->colorTexture == 0) return false;
            framebuffer = rt->framebuffer;
            width = rt->width;
            height = rt->height;
        }
        else
        {
            width = m_width;
            height = m_height;
        }
        if (width == 0 || height == 0) return false;
        std::vector<float> flipped(size_t(width) * height * 4);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, framebuffer);
        glPixelStorei(GL_PACK_ALIGNMENT, 4);
        glReadPixels(0, 0, static_cast<GLsizei>(width), static_cast<GLsizei>(height), GL_RGBA, GL_FLOAT, flipped.data());
        glBindFramebuffer(GL_FRAMEBUFFER, m_currentFramebuffer);
        // OpenGL: ilk satır alttadır; arayüz ilk satırı üst ister.
        rgba.resize(flipped.size());
        const size_t rowFloats = size_t(width) * 4;
        for (uint32_t y = 0; y < height; ++y)
            std::copy_n(flipped.data() + size_t(height - 1 - y) * rowFloats, rowFloats, rgba.data() + size_t(y) * rowFloats);
        return true;
#else
        (void)target; (void)rgba; (void)width; (void)height;
        return false;
#endif
    }

    std::string OpenGLBackend::GetDeviceDescription() const
    {
        return m_deviceDescription;
    }

    std::shared_ptr<GpuBuffer> OpenGLBackend::CreateGpuBuffer(const GpuBufferDescription& description)
    {
        auto resource = std::make_shared<OpenGLBufferResource>();
#if defined(NEBULA_ENABLE_OPENGL)
        if (!m_supportsCompute)
        {
            throw std::runtime_error("GPU buffer (SSBO) icin OpenGL 4.3 gerekli; bu context: " + m_deviceDescription);
        }
        glGenBuffers(1, &resource->buffer);
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, resource->buffer);
        glBufferData(GL_SHADER_STORAGE_BUFFER,
            static_cast<GLsizeiptr>(description.elementSize) * description.elementCount,
            description.initialData, GL_DYNAMIC_COPY);
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);
#endif
        return std::make_shared<GpuBuffer>(description, resource);
    }

    std::shared_ptr<ComputeShader> OpenGLBackend::CreateComputeShader(const ComputeShaderDescription& description)
    {
        if (description.language != ShaderLanguage::GLSL)
        {
            throw std::invalid_argument("OpenGLBackend only accepts GLSL compute shaders.");
        }
        auto resource = std::make_shared<OpenGLComputeShaderResource>();
#if defined(NEBULA_ENABLE_OPENGL)
        const uint32_t stage = CompileStage(GL_COMPUTE_SHADER, description.source, description.debugName);
        resource->program = glCreateProgram();
        glAttachShader(resource->program, stage);
        glDeleteShader(stage);
        resource->dataLocation = LinkProgramOrThrow(resource->program, description.debugName);
#endif
        return std::make_shared<ComputeShader>(description, resource);
    }

    void OpenGLBackend::Dispatch(const ComputeDispatch& dispatch)
    {
#if defined(NEBULA_ENABLE_OPENGL)
        const auto cs = std::static_pointer_cast<OpenGLComputeShaderResource>(dispatch.shader->GetNativeResource());
        m_profiler.Mark("hesap", dispatch.shader->GetDescription().debugName);
        m_profiler.Count(1, 0);
        glUseProgram(cs->program);
        if (cs->dataLocation >= 0)
        {
            glUniform4fv(cs->dataLocation, static_cast<GLsizei>(DrawConstants::VectorCount), dispatch.constants.data.data());
        }
        for (size_t i = 0; i < MaxBufferBindings; ++i)
        {
            const GLuint read = dispatch.readBuffers[i] ? std::static_pointer_cast<OpenGLBufferResource>(dispatch.readBuffers[i]->GetNativeResource())->buffer : 0;
            const GLuint write = dispatch.writeBuffers[i] ? std::static_pointer_cast<OpenGLBufferResource>(dispatch.writeBuffers[i]->GetNativeResource())->buffer : 0;
            glBindBufferBase(GL_SHADER_STORAGE_BUFFER, static_cast<GLuint>(i), read);
            glBindBufferBase(GL_SHADER_STORAGE_BUFFER, static_cast<GLuint>(MaxBufferBindings + i), write);
        }
        glDispatchCompute(dispatch.groupsX, dispatch.groupsY, dispatch.groupsZ);
        // Yazılan SSBO'lar sonraki compute / vertex shader okumalarından önce görünür olmalı (OpenGL 4.3, 7.12.2).
        glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);
        glUseProgram(0);
#else
        (void)dispatch;
#endif
    }

    void OpenGLBackend::WriteGpuBuffer(const std::shared_ptr<GpuBuffer>& buffer, uint32_t firstElement, uint32_t elementCount, const void* source)
    {
#if defined(NEBULA_ENABLE_OPENGL)
        const GLsizeiptr stride = buffer->GetDescription().elementSize;
        const auto target = std::static_pointer_cast<OpenGLBufferResource>(buffer->GetNativeResource());
        glMemoryBarrier(GL_BUFFER_UPDATE_BARRIER_BIT); // önceki compute yazmaları bu yazmanın önüne geçmesin
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, target->buffer);
        glBufferSubData(GL_SHADER_STORAGE_BUFFER, firstElement * stride, elementCount * stride, source);
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);
#else
        (void)buffer; (void)firstElement; (void)elementCount; (void)source;
#endif
    }

    void OpenGLBackend::ReadGpuBuffer(const std::shared_ptr<GpuBuffer>& buffer, uint32_t firstElement, uint32_t elementCount, void* destination)
    {
#if defined(NEBULA_ENABLE_OPENGL)
        const GLsizeiptr stride = buffer->GetDescription().elementSize;
        const auto source = std::static_pointer_cast<OpenGLBufferResource>(buffer->GetNativeResource());
        glMemoryBarrier(GL_BUFFER_UPDATE_BARRIER_BIT); // compute yazmaları CPU okumasından önce tamamlansın
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, source->buffer);
        glGetBufferSubData(GL_SHADER_STORAGE_BUFFER, firstElement * stride, elementCount * stride, destination);
        glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);
#else
        (void)buffer; (void)firstElement; (void)elementCount; (void)destination;
#endif
    }

    uint32_t OpenGLBackend::BeginReadback(const std::shared_ptr<GpuBuffer>& buffer, uint32_t firstElement, uint32_t elementCount)
    {
#if defined(NEBULA_ENABLE_OPENGL)
        const GLsizeiptr stride = buffer->GetDescription().elementSize;
        const auto source = std::static_pointer_cast<OpenGLBufferResource>(buffer->GetNativeResource());
        PendingReadback pending;
        pending.size = stride * elementCount;
        glGenBuffers(1, &pending.buffer);
        glBindBuffer(GL_COPY_WRITE_BUFFER, pending.buffer);
        glBufferData(GL_COPY_WRITE_BUFFER, pending.size, nullptr, GL_STREAM_READ);
        glMemoryBarrier(GL_BUFFER_UPDATE_BARRIER_BIT); // compute yazmaları kopyadan önce görünür olsun
        glBindBuffer(GL_COPY_READ_BUFFER, source->buffer);
        glCopyBufferSubData(GL_COPY_READ_BUFFER, GL_COPY_WRITE_BUFFER, firstElement * stride, 0, pending.size);
        glBindBuffer(GL_COPY_READ_BUFFER, 0);
        glBindBuffer(GL_COPY_WRITE_BUFFER, 0);
        pending.fence = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
        glFlush(); // çitin GPU'ya ulaşması için
        const uint32_t ticket = g_nextReadbackTicket++;
        if (g_nextReadbackTicket == 0) g_nextReadbackTicket = 1;
        g_readbacks[ticket] = pending;
        return ticket;
#else
        (void)buffer; (void)firstElement; (void)elementCount;
        return 0;
#endif
    }

    bool OpenGLBackend::TryCompleteReadback(uint32_t ticket, void* destination)
    {
#if defined(NEBULA_ENABLE_OPENGL)
        const auto it = g_readbacks.find(ticket);
        if (it == g_readbacks.end()) return false;
        // Zaman aşımı 0: çit henüz geçilmediyse beklemeden döner.
        const GLenum status = glClientWaitSync(it->second.fence, 0, 0);
        if (status != GL_ALREADY_SIGNALED && status != GL_CONDITION_SATISFIED) return false;
        glBindBuffer(GL_COPY_WRITE_BUFFER, it->second.buffer);
        glGetBufferSubData(GL_COPY_WRITE_BUFFER, 0, it->second.size, destination);
        glBindBuffer(GL_COPY_WRITE_BUFFER, 0);
        ReleaseReadback(it->second);
        g_readbacks.erase(it);
        return true;
#else
        (void)ticket; (void)destination;
        return false;
#endif
    }

    void OpenGLBackend::DrawProcedural(const ProceduralDraw& draw)
    {
#if defined(NEBULA_ENABLE_OPENGL)
        const auto shaderResource = std::static_pointer_cast<OpenGLShaderResource>(draw.shader->GetNativeResource());
        m_profiler.Mark("efekt", draw.shader->GetDescription().debugName);
        m_profiler.Count(1, draw.topology == PrimitiveTopology::Triangles ? draw.vertexCount / 3 : 0);
        glBindFramebuffer(GL_FRAMEBUFFER, m_currentFramebuffer);
        glViewport(0, 0, static_cast<GLsizei>(m_passWidth), static_cast<GLsizei>(m_passHeight));
        glDisable(GL_CULL_FACE);
        glDisable(GL_SCISSOR_TEST);
        glDisable(GL_POLYGON_OFFSET_FILL);
        glEnable(GL_PROGRAM_POINT_SIZE);
        if (m_antialiasingEnabled) glEnable(GL_MULTISAMPLE); else glDisable(GL_MULTISAMPLE);
        switch (draw.state.depth)
        {
        case DepthMode::TestWrite: glEnable(GL_DEPTH_TEST); glDepthMask(GL_TRUE); break;
        case DepthMode::TestOnly:  glEnable(GL_DEPTH_TEST); glDepthMask(GL_FALSE); break;
        case DepthMode::Disabled:  glDisable(GL_DEPTH_TEST); glDepthMask(GL_FALSE); break;
        case DepthMode::Occluded:  glEnable(GL_DEPTH_TEST); glDepthMask(GL_FALSE); break;
        }
        glDepthFunc(draw.state.depth == DepthMode::Occluded ? GL_GREATER : GL_LEQUAL);
        ApplyBlend(draw.state.blend);

        glUseProgram(shaderResource->program);
        if (shaderResource->dataLocation >= 0)
        {
            glUniform4fv(shaderResource->dataLocation, static_cast<GLsizei>(DrawConstants::VectorCount), draw.constants.data.data());
        }
        for (size_t i = 0; i < MaxBufferBindings; ++i)
        {
            const GLuint buffer = draw.buffers[i] ? std::static_pointer_cast<OpenGLBufferResource>(draw.buffers[i]->GetNativeResource())->buffer : 0;
            glBindBufferBase(GL_SHADER_STORAGE_BUFFER, static_cast<GLuint>(i), buffer);
        }
        GLenum mode = GL_TRIANGLES;
        if (draw.topology == PrimitiveTopology::Lines) mode = GL_LINES;
        else if (draw.topology == PrimitiveTopology::Points) mode = GL_POINTS;
        glBindVertexArray(m_emptyVertexArray);
        glDrawArrays(mode, 0, static_cast<GLsizei>(draw.vertexCount));
        glBindVertexArray(0);
        glDepthMask(GL_TRUE);
        glEnable(GL_DEPTH_TEST);
#else
        (void)draw;
#endif
    }

    void OpenGLBackend::Execute(const CommandBuffer& commandBuffer)
    {
#if defined(NEBULA_ENABLE_OPENGL)
        // ImGui gibi katmanlar durumu değiştirebileceği için her Execute'ta temel durumu kur.
        glBindFramebuffer(GL_FRAMEBUFFER, m_currentFramebuffer);
        glViewport(0, 0, static_cast<GLsizei>(m_passWidth), static_cast<GLsizei>(m_passHeight));
        glDisable(GL_CULL_FACE);
        glDisable(GL_SCISSOR_TEST);
        glEnable(GL_PROGRAM_POINT_SIZE);
        glDepthFunc(GL_LEQUAL);
        if (m_antialiasingEnabled) glEnable(GL_MULTISAMPLE); else glDisable(GL_MULTISAMPLE);
        // Gölge haritası (birim 8), o anda yazılan hedef değilse bağlanır.
        {
            GLuint shadowTexture = 0;
            if (m_frame.shadowMap)
            {
                const auto rt = std::static_pointer_cast<OpenGLRenderTargetResource>(m_frame.shadowMap->GetNativeResource());
                if (rt->framebuffer != m_currentFramebuffer) shadowTexture = rt->depthTexture;
            }
            glActiveTexture(GL_TEXTURE0 + ShadowMapSlot);
            glBindTexture(GL_TEXTURE_2D, shadowTexture);
            glActiveTexture(GL_TEXTURE0 + AtmosphereSlot);
            glBindTexture(GL_TEXTURE_2D, m_frame.atmosphere
                ? std::static_pointer_cast<OpenGLTextureResource>(m_frame.atmosphere->GetNativeResource())->texture : 0);
            GLuint exposureTexture = 0;
            if (m_frame.exposure)
            {
                const auto rt = std::static_pointer_cast<OpenGLRenderTargetResource>(m_frame.exposure->GetNativeResource());
                if (rt->framebuffer != m_currentFramebuffer) exposureTexture = rt->colorTexture;
            }
            glActiveTexture(GL_TEXTURE0 + ExposureSlot);
            glBindTexture(GL_TEXTURE_2D, exposureTexture);
            glActiveTexture(GL_TEXTURE0 + CloudSlot);
            glBindTexture(GL_TEXTURE_2D, m_frame.clouds
                ? std::static_pointer_cast<OpenGLTextureResource>(m_frame.clouds->GetNativeResource())->texture : 0);
            GLuint environmentTexture = 0;
            if (m_frame.environment)
            {
                const auto rt = std::static_pointer_cast<OpenGLRenderTargetResource>(m_frame.environment->GetNativeResource());
                if (rt->framebuffer != m_currentFramebuffer) environmentTexture = rt->colorTexture;
            }
            glActiveTexture(GL_TEXTURE0 + EnvironmentSlot);
            glBindTexture(GL_TEXTURE_2D, environmentTexture);
            GLuint specularTexture = 0;
            if (m_frame.environmentSpecular)
            {
                const auto rt = std::static_pointer_cast<OpenGLRenderTargetResource>(m_frame.environmentSpecular->GetNativeResource());
                if (rt->framebuffer != m_currentFramebuffer) specularTexture = rt->colorTexture;
            }
            glActiveTexture(GL_TEXTURE0 + EnvironmentSpecularSlot);
            glBindTexture(GL_TEXTURE_2D, specularTexture);
            GLuint layerTexture = 0;
            if (m_frame.cloudLayer)
            {
                const auto rt = std::static_pointer_cast<OpenGLRenderTargetResource>(m_frame.cloudLayer->GetNativeResource());
                if (rt->framebuffer != m_currentFramebuffer) layerTexture = rt->colorTexture;
            }
            glActiveTexture(GL_TEXTURE0 + CloudLayerSlot);
            glBindTexture(GL_TEXTURE_2D, layerTexture);
            GLuint aerialTexture = 0;
            if (m_frame.aerial)
            {
                const auto rt = std::static_pointer_cast<OpenGLRenderTargetResource>(m_frame.aerial->GetNativeResource());
                if (rt->framebuffer != m_currentFramebuffer) aerialTexture = rt->colorTexture;
            }
            glActiveTexture(GL_TEXTURE0 + AerialSlot);
            glBindTexture(GL_TEXTURE_2D, aerialTexture);
            glActiveTexture(GL_TEXTURE0);
        }
#endif
        for (const DrawCommand& command : commandBuffer.GetCommands())
        {
            const auto meshResource = std::static_pointer_cast<OpenGLMeshResource>(command.mesh->GetNativeResource());
            const auto shaderResource = std::static_pointer_cast<OpenGLShaderResource>(command.material->GetShader()->GetNativeResource());
            if (!meshResource || meshResource->indexCount == 0)
            {
                continue;
            }

#if defined(NEBULA_ENABLE_OPENGL)
            switch (command.state.depth)
            {
            case DepthMode::TestWrite: glEnable(GL_DEPTH_TEST); glDepthMask(GL_TRUE); break;
            case DepthMode::TestOnly:  glEnable(GL_DEPTH_TEST); glDepthMask(GL_FALSE); break;
            case DepthMode::Disabled:  glDisable(GL_DEPTH_TEST); glDepthMask(GL_FALSE); break;
            case DepthMode::Occluded:  glEnable(GL_DEPTH_TEST); glDepthMask(GL_FALSE); break;
            }
            glDepthFunc(command.state.depth == DepthMode::Occluded ? GL_GREATER : GL_LEQUAL);
            MarkDraw(m_profiler, command, command.indexCount > 0 ? command.indexCount : meshResource->indexCount);
            ApplyBlend(command.state.blend);
            // Örtülü işareti (şablon = 1): RenderState::markCovered
            if (command.state.markCovered)
            {
                glEnable(GL_STENCIL_TEST);
                glStencilMask(0xFF);
                glStencilFunc(GL_ALWAYS, 1, 0xFF);
                glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);
            }
            else glDisable(GL_STENCIL_TEST);
            ApplyCull(command.state.cull);
            if (command.state.depthBias)
            {
                glEnable(GL_POLYGON_OFFSET_FILL);
                glPolygonOffset(1.5f, 2.0f);
            }
            else
            {
                glDisable(GL_POLYGON_OFFSET_FILL);
            }

            glUseProgram(shaderResource->program);
            if (shaderResource->dataLocation >= 0)
            {
                glUniform4fv(shaderResource->dataLocation, static_cast<GLsizei>(DrawConstants::VectorCount), command.constants.data.data());
            }
            if (shaderResource->frameLocation >= 0 && shaderResource->uploadedFrameVersion != m_frameVersion)
            {
                glUniform4fv(shaderResource->frameLocation, static_cast<GLsizei>(FrameConstants::VectorCount), m_frame.data.data());
                shaderResource->uploadedFrameVersion = m_frameVersion;
            }
            for (size_t t = 0; t < MaxMaterialTextures; ++t)
            {
                glActiveTexture(GL_TEXTURE0 + static_cast<GLenum>(t));
                glBindTexture(GL_TEXTURE_2D, command.textures[t]
                    ? std::static_pointer_cast<OpenGLTextureResource>(command.textures[t]->GetNativeResource())->texture : 0);
            }
            glActiveTexture(GL_TEXTURE0 + DetailSlot);
            glBindTexture(GL_TEXTURE_2D, command.detail
                ? std::static_pointer_cast<OpenGLTextureResource>(command.detail->GetNativeResource())->texture : 0);
            glActiveTexture(GL_TEXTURE0);
            glBindVertexArray(meshResource->vertexArray);
            GLenum mode = GL_TRIANGLES;
            if (command.mesh->GetDescription().topology == PrimitiveTopology::Lines) mode = GL_LINES;
            else if (command.mesh->GetDescription().topology == PrimitiveTopology::Points) mode = GL_POINTS;
            if (command.instanceCount > 0 && command.instances)
            {
                glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, std::static_pointer_cast<OpenGLBufferResource>(command.instances->GetNativeResource())->buffer);
                const uint32_t first = std::min(command.firstIndex, meshResource->indexCount), rest = meshResource->indexCount - first;
                glDrawElementsInstanced(mode, static_cast<int>(command.indexCount > 0 ? std::min(command.indexCount, rest) : rest), GL_UNSIGNED_INT,
                    reinterpret_cast<const void*>(static_cast<uintptr_t>(first) * sizeof(uint32_t)), static_cast<int>(command.instanceCount));
            }
            else if (command.indexCount > 0)
            {
                const uint32_t first = std::min(command.firstIndex, meshResource->indexCount);
                const uint32_t count = std::min(command.indexCount, meshResource->indexCount - first);
                glDrawElements(mode, static_cast<int>(count), GL_UNSIGNED_INT, reinterpret_cast<const void*>(static_cast<uintptr_t>(first) * sizeof(uint32_t)));
            }
            else
            {
                glDrawElements(mode, static_cast<int>(meshResource->indexCount), GL_UNSIGNED_INT, nullptr);
            }
            glBindVertexArray(0);
#else
            (void)shaderResource;
#endif
        }
#if defined(NEBULA_ENABLE_OPENGL)
        glDisable(GL_STENCIL_TEST);
        glDisable(GL_POLYGON_OFFSET_FILL);
        glDisable(GL_CULL_FACE);
        glDepthMask(GL_TRUE);
        glEnable(GL_DEPTH_TEST);
#endif
    }

    void OpenGLBackend::SetFrameConstants(const FrameConstants& frame)
    {
        m_frame = frame;
        if (++m_frameVersion == 0) m_frameVersion = 1;
    }

    void OpenGLBackend::EndFrame()
    {
#if defined(NEBULA_ENABLE_OPENGL)
        m_profiler.EndFrame();
        if (m_hdc)
            SwapBuffers(m_hdc);
#endif
    }

    void OpenGLBackend::Shutdown()
    {
#if defined(NEBULA_ENABLE_OPENGL)
        if (m_glrc)
        {
            SetGpuProfiling(false);
            for (auto& entry : g_readbacks) ReleaseReadback(entry.second);
            g_readbacks.clear();
            if (m_emptyVertexArray != 0)
            {
                glDeleteVertexArrays(1, &m_emptyVertexArray);
                m_emptyVertexArray = 0;
            }
            wglMakeCurrent(nullptr, nullptr);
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

    void OpenGLBackend::SetGpuProfiling(bool enabled)
    {
#if defined(NEBULA_ENABLE_OPENGL)
        if (enabled == m_profiler.Active()) return;
        if (!enabled) g_timestamps.Release();
        m_profiler.SetSource(enabled ? &g_timestamps : nullptr);
#else
        (void)enabled;
#endif
    }

    void OpenGLBackend::SetAntiAliasingEnabled(bool enabled)
    {
        // MSAA'nın asıl kontrolü render target'ın örnek sayısıdır; bu bayrak o hedefte
        // çok örnekli rasterleştirmeyi açar/kapatır (GL_MULTISAMPLE).
        m_antialiasingEnabled = enabled;
    }

    void OpenGLBackend::SetVSyncEnabled(bool enabled)
    {
#if defined(NEBULA_ENABLE_OPENGL)
        if (!m_glrc) return;
        auto swapInterval = reinterpret_cast<PFN_wglSwapIntervalEXT>(wglGetProcAddress("wglSwapIntervalEXT"));
        if (swapInterval)
        {
            swapInterval(enabled ? 1 : 0);
        }
#else
        (void)enabled;
#endif
    }

    BackendNativeHandles OpenGLBackend::GetNativeHandles() const
    {
        BackendNativeHandles handles{};
#if defined(NEBULA_ENABLE_OPENGL)
        handles.device = m_hdc;
        handles.context = m_glrc;
#endif
        return handles;
    }

    std::shared_ptr<Mesh> OpenGLBackend::CreateMesh(const MeshDescription& description)
    {
        auto resource = std::make_shared<OpenGLMeshResource>();
        resource->indexCount = static_cast<uint32_t>(description.indices.size());

#if defined(NEBULA_ENABLE_OPENGL)
        if (description.vertices.empty() || description.indices.empty())
        {
            resource->indexCount = 0;
            return std::make_shared<Mesh>(description, resource);
        }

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
        if (IsDepthFormat(description.format)) throw std::invalid_argument("CreateTexture: derinlik dokusu icin CreateRenderTarget kullanin.");
        const bool mips = description.generateMips && !description.pixels.empty() && (description.width > 1 || description.height > 1);
        glGenTextures(1, &resource->texture);
        glBindTexture(GL_TEXTURE_2D, resource->texture);
        const bool gray = description.format == TextureFormat::R8;
        glPixelStorei(GL_UNPACK_ALIGNMENT, gray ? 1 : 4);
        const bool blocks = description.format == TextureFormat::BC7_SRGB;
        if (blocks)
        {
            constexpr GLenum SrgbAlphaBptc = 0x8E8D;   // GL_COMPRESSED_SRGB_ALPHA_BPTC_UNORM (OpenGL 4.2)
            size_t offset = 0;
            uint32_t w = description.width, h = description.height;
            for (GLint level = 0;; ++level, w = std::max(1u, w / 2), h = std::max(1u, h / 2))
            {
                const size_t bytes = BC7LevelBytes(w, h);
                if (offset + bytes > description.pixels.size()) throw std::invalid_argument("CreateTexture: BC7 verisi eksik.");
                glCompressedTexImage2D(GL_TEXTURE_2D, level, SrgbAlphaBptc, static_cast<GLsizei>(w), static_cast<GLsizei>(h), 0,
                    static_cast<GLsizei>(bytes), description.pixels.data() + offset);
                offset += bytes;
                if (!mips || (w == 1 && h == 1)) break;
            }
        }
        else glTexImage2D(GL_TEXTURE_2D, 0, static_cast<GLint>(ToInternalFormat(description.format)),
            static_cast<int>(description.width), static_cast<int>(description.height), 0,
            gray ? GL_RED : GL_RGBA, description.format == TextureFormat::RGBA32F ? GL_FLOAT : description.format == TextureFormat::RGBA16F ? GL_HALF_FLOAT : GL_UNSIGNED_BYTE,
            description.pixels.empty() ? nullptr : description.pixels.data());
        glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
        if (mips && !blocks) glGenerateMipmap(GL_TEXTURE_2D);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, mips ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        const GLint wrap = description.clampToEdge ? GL_CLAMP_TO_EDGE : GL_REPEAT;
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, wrap);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, wrap);
        if (m_maxAnisotropy > 1.0f) glTexParameterf(GL_TEXTURE_2D, TextureMaxAnisotropy, m_maxAnisotropy);
        glBindTexture(GL_TEXTURE_2D, 0);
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
        const uint32_t vertexShader = CompileStage(GL_VERTEX_SHADER, description.vertexSource, description.debugName);
        const uint32_t fragmentShader = CompileStage(GL_FRAGMENT_SHADER, description.fragmentOrPixelSource, description.debugName);

        resource->program = glCreateProgram();
        glAttachShader(resource->program, vertexShader);
        glAttachShader(resource->program, fragmentShader);
        glDeleteShader(vertexShader);
        glDeleteShader(fragmentShader);
        resource->dataLocation = LinkProgramOrThrow(resource->program, description.debugName);

        // Doku örnekleyicilerini sabit birimlere bağla: u_TexN -> N (HLSL tN ile aynı düzen), u_ShadowMap -> 8.
        glUseProgram(resource->program);
        for (int i = 0; i < static_cast<int>(MaxMaterialTextures); ++i)
        {
            const std::string name = "u_Tex" + std::to_string(i);
            const GLint location = glGetUniformLocation(resource->program, name.c_str());
            if (location >= 0) glUniform1i(location, i);
        }
        const GLint shadowLocation = glGetUniformLocation(resource->program, "u_ShadowMap");
        if (shadowLocation >= 0) glUniform1i(shadowLocation, static_cast<GLint>(ShadowMapSlot));
        const GLint atmosphereLocation = glGetUniformLocation(resource->program, "u_AtmoLut");
        if (atmosphereLocation >= 0) glUniform1i(atmosphereLocation, static_cast<GLint>(AtmosphereSlot));
        const GLint exposureLocation = glGetUniformLocation(resource->program, "u_Exposure");
        if (exposureLocation >= 0) glUniform1i(exposureLocation, static_cast<GLint>(ExposureSlot));
        const GLint cloudLocation = glGetUniformLocation(resource->program, "u_Clouds");
        if (cloudLocation >= 0) glUniform1i(cloudLocation, static_cast<GLint>(CloudSlot));
        const GLint environmentLocation = glGetUniformLocation(resource->program, "u_EnvSH");
        if (environmentLocation >= 0) glUniform1i(environmentLocation, static_cast<GLint>(EnvironmentSlot));
        const GLint specularLocation = glGetUniformLocation(resource->program, "u_EnvSpecular");
        if (specularLocation >= 0) glUniform1i(specularLocation, static_cast<GLint>(EnvironmentSpecularSlot));
        const GLint layerLocation = glGetUniformLocation(resource->program, "u_CloudLayer");
        if (layerLocation >= 0) glUniform1i(layerLocation, static_cast<GLint>(CloudLayerSlot));
        const GLint aerialLocation = glGetUniformLocation(resource->program, "u_Aerial");
        if (aerialLocation >= 0) glUniform1i(aerialLocation, static_cast<GLint>(AerialSlot));
        const GLint detailLocation = glGetUniformLocation(resource->program, "u_Detail");
        if (detailLocation >= 0) glUniform1i(detailLocation, static_cast<GLint>(DetailSlot));
        resource->frameLocation = glGetUniformLocation(resource->program, "u_Frame");
        glUseProgram(0);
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
