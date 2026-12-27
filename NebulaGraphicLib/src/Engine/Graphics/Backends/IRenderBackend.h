#pragma once

#include "../RenderCore/CommandBuffer.h"
#include "../RenderCore/GpuProfiler.h"
#include "../RenderCore/Resources.h"

#include <memory>
#include <string>
#include <vector>

namespace Nebula
{
    struct BackendInitInfo
    {
        void* nativeWindow = nullptr;
        uint32_t width = 1280;
        uint32_t height = 720;
        bool enableDebugLayer = false;
        bool antialiasingEnabled = true;
        bool vsyncEnabled = true;
    };

    // UI katmanları (ör. ImGui) gibi API'ye özel araçların ihtiyaç duyduğu ham tutamaçlar.
    // D3D11: device = ID3D11Device*, context = ID3D11DeviceContext*
    // OpenGL: device = HDC, context = HGLRC
    struct BackendNativeHandles
    {
        void* device = nullptr;
        void* context = nullptr;
    };

    class IRenderBackend
    {
    public:
        virtual ~IRenderBackend() = default;

        virtual BackendType GetType() const = 0;
        virtual void Initialize(const BackendInitInfo& initInfo) = 0;
        virtual void BeginFrame(float clearR, float clearG, float clearB, float clearA) = 0;
        // Sonraki Execute çağrılarının kare sabitleri ve gölge haritası (bkz. FrameConstants).
        virtual void SetFrameConstants(const FrameConstants& frame) = 0;
        virtual void Execute(const CommandBuffer& commandBuffer) = 0;
        virtual void EndFrame() = 0;
        virtual void Shutdown() = 0;
        virtual void Resize(uint32_t width, uint32_t height) = 0;
        virtual void SetAntiAliasingEnabled(bool enabled) = 0;
        virtual void SetVSyncEnabled(bool enabled) = 0;
        virtual BackendNativeHandles GetNativeHandles() const = 0;

        // --- Ekran dışı çizim / post-process ---
        // Render target için desteklenen en yüksek MSAA örnek sayısı (1 = MSAA yok).
        virtual uint32_t GetMaxSampleCount() const = 0;
        virtual std::shared_ptr<RenderTarget> CreateRenderTarget(const RenderTargetDescription& description) = 0;
        // Sonraki Execute / DrawFullscreen çağrılarının hedefini seçer. target == nullptr: pencerenin back buffer'ı.
        // clearColor == nullptr ise renk temizlenmez.
        virtual void BeginRenderPass(const std::shared_ptr<RenderTarget>& target, const float* clearColor, bool clearDepth) = 0;
        // Bağlı hedefin yalnız derinliğini temizler (çoklu izdüşüm hacmi: kesitler arasında). "Örtülü" işaretleri kalır.
        virtual void ClearDepth() = 0;
        // MSAA hedefini aynı boyut ve formattaki tek örnekli hedefe çözer.
        virtual void ResolveRenderTarget(const std::shared_ptr<RenderTarget>& source, const std::shared_ptr<RenderTarget>& destination) = 0;
        virtual void DrawFullscreen(const FullscreenPass& pass) = 0;
        // Tek örnekli bir render hedefinin UI'da (ImGui::Image) gösterilecek API tutamacı.
        // D3D11: ID3D11ShaderResourceView*, OpenGL: doku adı (GLuint). 0: gösterilemez (MSAA hedef).
        virtual uint64_t GetRenderTargetUITexture(const std::shared_ptr<RenderTarget>& target) const = 0;
        // true: dokunun ilk satırı görüntünün altıdır (OpenGL çerçeve tamponu kuralı, glReadPixels/glTexImage2D);
        // false: ilk satır üsttür (D3D). UI'da gösterirken v koordinatı buna göre çevrilir.
        virtual bool IsRenderTargetBottomUp() const = 0;
        // Tek örnekli bir hedefin (nullptr: back buffer) rengini CPU'ya okur: rgba = genişlik×yükseklik×4 float, ilk satır
        // görüntünün üstü (backend farkı burada giderilir). Eşzamanlıdır (GPU beklenir): yalnız yakalama ve tanı için.
        // MSAA hedef ya da desteklenmeyen format: false.
        virtual bool ReadRenderTarget(const std::shared_ptr<RenderTarget>& target, std::vector<float>& rgba, uint32_t& width, uint32_t& height) = 0;

        // --- GPU hesaplama (compute) ---
        virtual bool SupportsCompute() const = 0;
        // Compute shader'da çift duyarlıklı (fp64) toplama/çarpma. D3D11: D3D11_FEATURE_DOUBLES
        // (DoublePrecisionFloatShaderOps); OpenGL: 4.0 çekirdeği (compute için zaten 4.3 gerekir).
        virtual bool SupportsDoublePrecisionCompute() const = 0;
        virtual std::shared_ptr<GpuBuffer> CreateGpuBuffer(const GpuBufferDescription& description) = 0;
        virtual std::shared_ptr<ComputeShader> CreateComputeShader(const ComputeShaderDescription& description) = 0;
        // Dispatch sonrası yazılan buffer'lar, sonraki dispatch / çizimlerde okunabilir hale getirilir (bellek bariyeri).
        virtual void Dispatch(const ComputeDispatch& dispatch) = 0;
        virtual void DrawProcedural(const ProceduralDraw& draw) = 0;
        // GPU buffer'ının bir aralığını CPU'ya kopyalar (eşzamanlı; yalnızca tanı ve backend geçişi için).
        virtual void ReadGpuBuffer(const std::shared_ptr<GpuBuffer>& buffer, uint32_t firstElement, uint32_t elementCount, void* destination) = 0;
        // CPU verisini GPU buffer'ının bir aralığına yazar (sonraki dispatch/çizimden önce görünür olur).
        virtual void WriteGpuBuffer(const std::shared_ptr<GpuBuffer>& buffer, uint32_t firstElement, uint32_t elementCount, const void* source) = 0;
        // Eşzamansız okuma: kopya GPU kuyruğuna eklenir, CPU beklemez. TryCompleteReadback veri hazırsa kopyalayıp
        // true döner (ve bileti serbest bırakır); hazır değilse beklemeden false döner. Her karede sorgulanabilir.
        virtual uint32_t BeginReadback(const std::shared_ptr<GpuBuffer>& buffer, uint32_t firstElement, uint32_t elementCount) = 0;
        virtual bool TryCompleteReadback(uint32_t ticket, void* destination) = 0;
        // Kullanılan cihazın adı / API sürümü (tanı amaçlı).
        virtual std::string GetDeviceDescription() const = 0;
        // GPU süre ölçümü (RenderCore/GpuProfiler.h). Arka uç her çizimi kendisi etiketler.
        virtual void SetGpuProfiling(bool enabled) = 0;
        virtual GpuProfiler& Profiler() = 0;

        virtual std::shared_ptr<Mesh> CreateMesh(const MeshDescription& description) = 0;
        virtual std::shared_ptr<Texture> CreateTexture(const TextureDescription& description) = 0;
        virtual std::shared_ptr<Shader> CreateShader(const ShaderDescription& description) = 0;
        virtual std::shared_ptr<Material> CreateMaterial(std::shared_ptr<Shader> shader) = 0;
    };
}
