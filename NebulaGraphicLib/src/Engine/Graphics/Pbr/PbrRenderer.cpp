#include "PbrRenderer.h"

#include "PbrShaders.h"
#include "AerialShaders.h"
#include "CloudNoise.h"
#include "../../Assets/ImageLoader.h"
#include "../../Math/Half.h"
#include "../../Assets/ProceduralTextures.h"
#include "../Mesh/LitMesh.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>

namespace Nebula::Pbr
{
    namespace
    {
        constexpr float Pi = 3.14159265358979f;

        // Sütun ana 4×4: C = A · B.
        void Multiply(const float a[16], const float b[16], float out[16])
        {
            float r[16];
            for (int c = 0; c < 4; ++c)
                for (int row = 0; row < 4; ++row)
                {
                    float s = 0.0f;
                    for (int k = 0; k < 4; ++k) s += a[k * 4 + row] * b[c * 4 + k];
                    r[c * 4 + row] = s;
                }
            std::memcpy(out, r, sizeof(r));
        }

        void Cross(const float a[3], const float b[3], float out[3])
        {
            const float x = a[1] * b[2] - a[2] * b[1], y = a[2] * b[0] - a[0] * b[2], z = a[0] * b[1] - a[1] * b[0];
            out[0] = x; out[1] = y; out[2] = z;
        }

        void Normalize(float v[3])
        {
            const float l = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
            if (l > 0.0f) { v[0] /= l; v[1] /= l; v[2] /= l; }
        }

        // Normal matrisi: modelin 3×3 kısmının ters devriği (Real-Time Rendering 4. bs. §4.1.7).
        // M = [a b c] (sütunlar) için (M⁻¹)ᵀ = [b×c, c×a, a×b] / det(M).
        void NormalMatrix(const float m[16], float out[16])
        {
            const float a[3] = { m[0], m[1], m[2] }, b[3] = { m[4], m[5], m[6] }, c[3] = { m[8], m[9], m[10] };
            float bc[3], ca[3], ab[3];
            Cross(b, c, bc); Cross(c, a, ca); Cross(a, b, ab);
            float det = a[0] * bc[0] + a[1] * bc[1] + a[2] * bc[2];
            if (std::abs(det) < 1e-20f) det = 1e-20f;
            const float inv = 1.0f / det;
            const float r[16] = { bc[0] * inv, bc[1] * inv, bc[2] * inv, 0, ca[0] * inv, ca[1] * inv, ca[2] * inv, 0,
                ab[0] * inv, ab[1] * inv, ab[2] * inv, 0, 0, 0, 0, 1 };
            std::memcpy(out, r, sizeof(r));
        }

        template <size_t N>
        void SetVec4(std::array<float, N>& data, size_t index, float x, float y, float z, float w)
        {
            data[index * 4] = x; data[index * 4 + 1] = y; data[index * 4 + 2] = z; data[index * 4 + 3] = w;
        }

        // 4×4 ters matris (çift duyarlık, kısmi pivotlu Gauss–Jordan). Girdi ve çıktı aynı düzende (sütun ana).
        bool InvertMatrix(const float m[16], double out[16])
        {
            double a[4][8];
            for (int r = 0; r < 4; ++r)
                for (int c = 0; c < 4; ++c) { a[r][c] = m[c * 4 + r]; a[r][c + 4] = r == c ? 1.0 : 0.0; }
            for (int col = 0; col < 4; ++col)
            {
                int pivot = col;
                for (int r = col + 1; r < 4; ++r) if (std::fabs(a[r][col]) > std::fabs(a[pivot][col])) pivot = r;
                if (std::fabs(a[pivot][col]) < 1e-300) return false;
                if (pivot != col) for (int k = 0; k < 8; ++k) std::swap(a[col][k], a[pivot][k]);
                const double inv = 1.0 / a[col][col];
                for (int k = 0; k < 8; ++k) a[col][k] *= inv;
                for (int r = 0; r < 4; ++r)
                {
                    if (r == col) continue;
                    const double f = a[r][col];
                    if (f != 0.0) for (int k = 0; k < 8; ++k) a[r][k] -= f * a[col][k];
                }
            }
            for (int r = 0; r < 4; ++r)
                for (int c = 0; c < 4; ++c) out[c * 4 + r] = a[r][c + 4];
            return true;
        }

        template <size_t N>
        void SetMatrix(std::array<float, N>& data, size_t index, const float m[16])
        {
            std::memcpy(&data[index * 4], m, 16 * sizeof(float));
        }
    }

    float SrgbToLinear(float c)
    {
        return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
    }

    void MoonDirection(const LightingSettings& lighting, float out[3])
    {
        const float az = lighting.moonAzimuthDeg * Pi / 180.0f;
        const float el = std::clamp(lighting.moonElevationDeg, -89.9f, 89.9f) * Pi / 180.0f;
        out[0] = std::cos(el) * std::sin(az);
        out[1] = std::sin(el);
        out[2] = std::cos(el) * std::cos(az);
    }

    void SunDirection(const LightingSettings& lighting, float out[3])
    {
        const float az = lighting.sunAzimuthDeg * Pi / 180.0f;
        const float el = std::clamp(lighting.sunElevationDeg, -89.9f, 89.9f) * Pi / 180.0f;
        out[0] = std::cos(el) * std::sin(az);
        out[1] = std::sin(el);
        out[2] = std::cos(el) * std::cos(az);
    }

    void TransmittanceTexelToRMu(const AtmosphereSettings& s, int i, int j, double& r, double& mu)
    {
        // Bruneton 2017 GetRMuFromTransmittanceTextureUv: texel merkezi → birim aralık → (ρ, d) → (r, μ).
        const double b = s.equatorialRadius, top = s.equatorialRadius + s.height;
        const double xMu = (i + 0.5 - 0.5) / (AtmosphereLutWidth - 1.0);    // GetUnitRangeFromTextureCoord
        const double xR = (j + 0.5 - 0.5) / (AtmosphereLutHeight - 1.0);
        const double H = std::sqrt(s.height * (2.0 * b + s.height));
        const double rho = H * xR;
        r = std::sqrt(rho * rho + b * b);
        const double dMin = top - r, dMax = rho + H;
        const double d = dMin + xMu * (dMax - dMin);
        mu = d == 0.0 ? 1.0 : std::clamp((H * H - rho * rho - d * d) / (2.0 * r * d), -1.0, 1.0);
    }

    void ComputeTransmittanceTable(const AtmosphereSettings& s, std::vector<float>& rgb)
    {
        const double b = s.equatorialRadius, top = s.equatorialRadius + s.height;
        rgb.assign(size_t(AtmosphereLutWidth) * AtmosphereLutHeight * 3, 0.0f);
        constexpr int Steps = 500;
        for (int j = 0; j < AtmosphereLutHeight; ++j)
            for (int i = 0; i < AtmosphereLutWidth; ++i)
            {
                double r, mu;
                TransmittanceTexelToRMu(s, i, j, r, mu);
                // Üst sınıra uzaklık: d = −rμ + √(r²(μ² − 1) + top²)
                const double d = std::max(-r * mu + std::sqrt(std::max(r * r * (mu * mu - 1.0) + top * top, 0.0)), 0.0);
                // ∫ρ ds, yamuk kuralı (Bruneton 2017 ComputeOpticalLengthToTopAtmosphereBoundary)
                double odR = 0.0, odM = 0.0;
                const double dx = d / Steps;
                for (int k = 0; k <= Steps; ++k)
                {
                    const double t = k * dx;
                    const double ri = std::sqrt(t * t + 2.0 * r * mu * t + r * r);
                    const double h = ri - b;
                    const double w = (k == 0 || k == Steps) ? 0.5 : 1.0;
                    odR += w * std::exp(-h / s.rayleighHeight) * dx;
                    odM += w * std::exp(-h / s.mieHeight) * dx;
                }
                float* out = &rgb[(size_t(j) * AtmosphereLutWidth + i) * 3];
                for (int c = 0; c < 3; ++c) out[c] = float(std::exp(-(s.rayleigh[c] * odR + s.mieExtinction * odM)));
            }
    }

    void PbrRenderer::Initialize(Renderer& renderer)
    {
        const bool d3d = renderer.GetBackendType() == BackendType::DirectX11;
        ShaderDescription surface = d3d ? CreatePbrShaderHLSL() : CreatePbrShaderGLSL();
        surface.inputLayout = Geometry::LitVertexLayout();
        ShaderDescription shadow = d3d ? CreateShadowShaderHLSL() : CreateShadowShaderGLSL();
        shadow.inputLayout = { { VertexAttributeSemantic::Position, 0, 0, 3 } };
        m_surfaceMaterial = renderer.CreateMaterial(renderer.CreateShader(surface));
        m_shadowMaterial = renderer.CreateMaterial(renderer.CreateShader(shadow));
        ShaderDescription chunk = d3d ? CreatePbrShaderHLSL(true) : CreatePbrShaderGLSL(true);
        chunk.inputLayout = Geometry::LitVertexChunkLayout();
        m_chunkMaterial = renderer.CreateMaterial(renderer.CreateShader(chunk));
        ShaderDescription chunkShadow = d3d ? CreateShadowShaderHLSL(true) : CreateShadowShaderGLSL(true);
        chunkShadow.inputLayout = { { VertexAttributeSemantic::Position, 0, 0, 3 }, { VertexAttributeSemantic::TexCoord2, 4, 10 * sizeof(float), 3 } };
        m_chunkShadowMaterial = renderer.CreateMaterial(renderer.CreateShader(chunkShadow));
        if (renderer.SupportsCompute())   // yapılandırılmış tampon (SSBO)
        {
            ShaderDescription instanced = d3d ? CreatePbrShaderHLSL(false, true) : CreatePbrShaderGLSL(false, true);
            instanced.inputLayout = Geometry::LitVertexLayout();
            m_instancedMaterial = renderer.CreateMaterial(renderer.CreateShader(instanced));
            ShaderDescription instancedShadow = d3d ? CreateShadowShaderHLSL(false, true) : CreateShadowShaderGLSL(false, true);
            instancedShadow.inputLayout = { { VertexAttributeSemantic::Position, 0, 0, 3 } };
            m_instancedShadowMaterial = renderer.CreateMaterial(renderer.CreateShader(instancedShadow));
        }
        m_skyShader = renderer.CreateShader(CreateAtmosphereSkyShader(d3d, (d3d ? std::string() : std::string(CloudGlslPrelude())) + CloudReadSource(),
            std::string(AerialCommonSource()) + AerialReadSource()));
        m_cloudShader = renderer.CreateShader(CreateCloudShader(d3d));
        m_cloudTarget.reset();
        m_aerialShader = renderer.CreateShader(CreateAerialShader(d3d));
        m_aerialTarget.reset();
        m_aerialValid = false;
        m_shadowMap.reset();
        m_shadowMapSize = 0;
        m_stars.Initialize(renderer);
        m_particles.Initialize(renderer);
        m_plumes.Initialize(renderer);
        m_energy.Initialize(renderer);
        m_probe.Initialize(renderer);
        m_probeValid = false;
    }

    void PbrRenderer::Shutdown()
    {
        m_stars.Shutdown();
        m_particles.Shutdown();
        m_plumes.Shutdown();
        m_energy.Shutdown();
        m_probe.Shutdown();
        m_probeValid = false;
        m_items.clear();
        m_shadowMap.reset();
        m_surfaceMaterial.reset();
        m_shadowMaterial.reset();
        m_chunkMaterial.reset();
        m_chunkShadowMaterial.reset();
        m_instancedMaterial.reset();
        m_instancedShadowMaterial.reset();
        m_skyShader.reset();
        m_cloudShader.reset();
        m_aerialShader.reset();
        m_aerialTarget.reset();
        m_aerialValid = false;
        m_cloudNoise.reset();
        m_cloudTarget.reset();
        m_cloudNoiseJob = {};   // süren üretim biterken beklenir
        m_atmosphereTable.reset();
        m_shadowMapSize = 0;
    }

    bool OutsideFrustumSides(const float m[16], const float c[3], float radius)
    {
        const double margin = 1e-5 * (std::fabs(double(c[0])) + std::fabs(double(c[1])) + std::fabs(double(c[2])));   // float konum yuvarlaması
        for (int axis = 0; axis < 2; ++axis)
            for (int side = -1; side <= 1; side += 2)
            {
                double p[4];
                for (int k = 0; k < 4; ++k) p[k] = double(m[k * 4 + 3]) + side * double(m[k * 4 + axis]);
                const double length = std::sqrt(p[0] * p[0] + p[1] * p[1] + p[2] * p[2]);
                if (length <= 0.0) continue;
                if ((p[0] * c[0] + p[1] * c[1] + p[2] * c[2] + p[3]) / length < -(double(radius) + margin)) return true;
            }
        return false;
    }

    void PbrRenderer::SubmitEnergy(Renderer& renderer, const float viewProjection[16], float depthNear, float depthFar)
    {
        if (m_frame.orthographic) return;
        m_energy.Submit(renderer, m_frame.energyEffects, m_frame.origin, m_frame.cameraPosition, viewProjection, m_frame.viewportHeight, m_frame.luminanceScale,
            depthNear, depthFar);
    }

    void PbrRenderer::Begin(const FrameInput& frame)
    {
        m_frame = frame;
        m_items.clear();
        m_slices.clear();
        m_shadowsRendered = false;
        m_stats = FrameStats{};
    }

    void PbrRenderer::EnsureShadowMap(Renderer& renderer, int size)
    {
        size = std::clamp(size, 256, 8192);
        if (m_shadowMap && m_shadowMapSize == size) return;
        RenderTargetDescription d;
        d.width = d.height = static_cast<uint32_t>(size);
        d.format = TextureFormat::Depth32F;
        d.withDepth = true;
        d.debugName = "PBR Shadow Map";
        m_shadowMap = renderer.CreateRenderTarget(d);
        m_shadowMapSize = size;
    }

    void PbrRenderer::RenderShadows(Renderer& renderer)
    {
        m_stats.items = m_items.size();
        const LightingSettings& lighting = m_frame.lighting;
        if (!IsReady() || !lighting.shadows || m_items.empty()) return;

        // Gölge kutusu: gölge düşüren ve alan nesnelerin sınır kürelerini kapsayan küre.
        float lo[3] = { 1e30f, 1e30f, 1e30f }, hi[3] = { -1e30f, -1e30f, -1e30f };
        for (const DrawItem& item : m_items)
        {
            if (item.distant || (!item.castShadows && !item.receiveShadows)) continue;
            for (int k = 0; k < 3; ++k)
            {
                lo[k] = std::min(lo[k], item.boundsCenter[k] - item.boundsRadius);
                hi[k] = std::max(hi[k], item.boundsCenter[k] + item.boundsRadius);
            }
            if (item.castShadows) ++m_stats.shadowCasters;
        }
        if (m_stats.shadowCasters == 0) return;
        float center[3] = { (lo[0] + hi[0]) * 0.5f, (lo[1] + hi[1]) * 0.5f, (lo[2] + hi[2]) * 0.5f };
        float radius = 0.5f * std::sqrt((hi[0] - lo[0]) * (hi[0] - lo[0]) + (hi[1] - lo[1]) * (hi[1] - lo[1]) + (hi[2] - lo[2]) * (hi[2] - lo[2]));
        if (lighting.shadowDistance > 0.0f && radius > lighting.shadowDistance)
        {
            std::memcpy(center, m_frame.focus, sizeof(center));
            radius = lighting.shadowDistance;
        }
        radius = std::max(0.25f, std::ceil(radius * 4.0f) / 4.0f); // küçük değişimlerde kutu titremesin
        m_stats.shadowRadius = radius;

        // Işık görüşü: yalnız dönme (göz orijinde); merkez ışık uzayında texel katlarına yuvarlanır, böylece kamera
        // hareket ederken gölge kenarları kaymaz (Real-Time Rendering 4. bs. §7.4.2, "texel snapping").
        // Gölge haritasının ışığı: Güneş; odak noktası Güneş'e göre gezegenin gölgesindeyse (ışın elipsoidin ekvator
        // küresini keser) ve Ay ışığı açıksa Ay. Güneş görünürken Ay'ın payı ~10⁻⁶ olduğundan Ay gölgesi görünmez.
        float dir[3];
        SunDirection(lighting, dir);
        m_shadowFromMoon = false;
        if (lighting.moonRatio > 0.0f && m_frame.atmosphere.enabled)
        {
            const AtmosphereSettings& at = m_frame.atmosphere;
            const double o[3] = { m_frame.origin[0] + m_frame.focus[0] - at.center[0], m_frame.origin[1] + m_frame.focus[1] - at.center[1],
                m_frame.origin[2] + m_frame.focus[2] - at.center[2] };
            const double b = o[0] * dir[0] + o[1] * dir[1] + o[2] * dir[2];
            const double c = o[0] * o[0] + o[1] * o[1] + o[2] * o[2] - at.equatorialRadius * at.equatorialRadius;
            if (b < 0.0 && b * b - c > 0.0)
            {
                MoonDirection(lighting, dir);
                m_shadowFromMoon = true;
            }
        }
        const float forward[3] = { -dir[0], -dir[1], -dir[2] };
        float up[3] = { 0, 1, 0 };
        if (std::abs(forward[1]) > 0.99f) { up[0] = 0; up[1] = 0; up[2] = 1; }
        float s[3], u[3];
        Cross(forward, up, s); Normalize(s);
        Cross(s, forward, u);
        const float view[16] = { s[0], u[0], -forward[0], 0, s[1], u[1], -forward[1], 0, s[2], u[2], -forward[2], 0, 0, 0, 0, 1 };

        EnsureShadowMap(renderer, lighting.shadowMapSize);
        const float texelWorld = 2.0f * radius / static_cast<float>(m_shadowMapSize);
        float cx = s[0] * center[0] + s[1] * center[1] + s[2] * center[2];
        float cy = u[0] * center[0] + u[1] * center[1] + u[2] * center[2];
        const float cz = -(forward[0] * center[0] + forward[1] * center[1] + forward[2] * center[2]);
        {
            // Dünya uzayında oturt: c_dünya = c + o (ışık eksenlerinde), yuvarla, geri çıkar (double).
            const double* o = m_frame.origin;
            const double ox = s[0] * o[0] + s[1] * o[1] + s[2] * o[2], oy = u[0] * o[0] + u[1] * o[1] + u[2] * o[2];
            const double t = texelWorld;
            cx = static_cast<float>(std::floor((cx + ox) / t) * t - ox);
            cy = static_cast<float>(std::floor((cy + oy) / t) * t - oy);
        }
        const float l = cx - radius, r = cx + radius, b = cy - radius, t = cy + radius;
        // Görüş uzayında nesneler −z yönünde: uzaklık = −z. Merkezin uzaklığı −cz.
        const float n = -cz - radius * 2.0f, f = -cz + radius * 2.0f;
        const float ortho[16] = { 2.0f / (r - l), 0, 0, 0, 0, 2.0f / (t - b), 0, 0, 0, 0, -2.0f / (f - n), 0,
            -(r + l) / (r - l), -(t + b) / (t - b), -(f + n) / (f - n), 1 };
        Multiply(ortho, view, m_lightViewProjection);

        renderer.BeginRenderPass(m_shadowMap, nullptr, true);
        for (const DrawItem& item : m_items)
        {
            if (item.distant || !item.castShadows || !item.mesh || item.material.blend) continue;   // cam ışığı geçirir
            DrawCommand command;
            command.mesh = item.mesh;
            command.material = item.material.lodChunk ? m_chunkShadowMaterial : m_shadowMaterial;
            command.firstIndex = item.firstIndex;
            command.indexCount = item.indexCount;
            float mvp[16];
            Multiply(m_lightViewProjection, item.model, mvp);
            SetMatrix(command.constants.data, 0, mvp);
            if (item.instanceCount > 0)
            {
                if (!m_instancedShadowMaterial) continue;
                command.material = m_instancedShadowMaterial;
                command.instances = item.instances;
                command.instanceCount = item.instanceCount;
                SetVec4(command.constants.data, 13, static_cast<float>(item.firstInstance), 0.0f, 0.0f, 0.0f);
            }
            if (item.material.lodChunk) SetVec4(command.constants.data, 13, std::clamp(item.morph, 0.0f, 1.0f), 0.0f, 0.0f, 0.0f);
            command.state = { DepthMode::TestWrite, BlendMode::Opaque, true, CullMode::None };
            command.profileLabel = "gölge/harita";
            renderer.Submit(std::move(command));
        }
        renderer.Flush();
        m_shadowsRendered = true;
    }

    void PbrRenderer::SubmitSurface(Renderer& renderer, const DrawItem& item, DepthMode depth)
    {
        const MaterialParams& m = item.material;
        DrawCommand command;
        command.mesh = item.mesh;
        command.material = m.lodChunk ? m_chunkMaterial : m_surfaceMaterial;
        command.firstIndex = item.firstIndex;
        command.indexCount = item.indexCount;
        auto& d = command.constants.data;
        SetMatrix(d, 0, item.model);
        float normal[16];
        NormalMatrix(item.model, normal);
        SetMatrix(d, 4, normal);
        SetVec4(d, 8, m.baseColor[0], m.baseColor[1], m.baseColor[2], m.baseColor[3]);
        SetVec4(d, 9, m.emissive[0], m.emissive[1], m.emissive[2], m.uvScale);
        SetVec4(d, 10, std::clamp(m.metallic, 0.0f, 1.0f), std::clamp(m.roughness, 0.0f, 1.0f), m.occlusionStrength, m.normalScale);
        auto has = [&](size_t slot) { return m.textures[slot] ? 1.0f : 0.0f; };
        SetVec4(d, 11, has(BaseColorSlot), has(MetalRoughSlot), has(NormalSlot), has(OcclusionSlot));
        SetVec4(d, 12, has(EmissiveSlot), m.triplanar ? 1.0f : 0.0f, m.alphaCutoff, item.receiveShadows && !item.distant ? 1.0f : 0.0f);
        for (size_t t = 0; t < MaterialSlotCount; ++t) command.textures[t] = m.textures[t];
        static_assert(MaterialSlotCount < MaxMaterialTextures, "t5: ebeveyn normal haritası");
        if (m.lodChunk)
        {
            SetVec4(d, 13, std::clamp(item.morph, 0.0f, 1.0f), item.parentQuadrant[0], item.parentQuadrant[1], item.parentNormalMap ? 1.0f : 0.0f);
            command.textures[MaterialSlotCount] = item.parentNormalMap;   // t5
            SetVec4(d, 15, item.chunkColor ? 1.0f : 0.0f, item.chunkColor && item.parentChunkColor ? 1.0f : 0.0f,
                item.chunkColor && item.chunkNight ? 1.0f : 0.0f, 0.0f);
            command.textures[MaterialSlotCount + 1] = item.chunkColor;        // t6
            command.textures[MaterialSlotCount + 2] = item.parentChunkColor;  // t7
        }
        if (item.instanceCount > 0)
        {
            if (!m_instancedMaterial) return;
            command.material = m_instancedMaterial;
            command.instances = item.instances;
            command.instanceCount = item.instanceCount;
            SetVec4(d, 13, static_cast<float>(item.firstInstance), 0.0f, 0.0f, 0.0f);
        }
        SetVec4(d, 14, m.blend ? 1.0f : 0.0f, item.detailOrigin[0], item.detailOrigin[1], item.detailOrigin[2]);
        if (m.detail && m.detailTile > 0.0f)
        {
            // Normal matrisinin kullanılmayan dördüncü bileşenleri: 1 / döşeme, nesne birimi → m, eğim çarpanı.
            d[4 * 4 + 3] = 1.0f / m.detailTile;
            d[5 * 4 + 3] = item.detailScale;
            d[6 * 4 + 3] = m.detailStrength;
            // Matrisin yönlere uygulanmayan ötelemesi (4. sütun): kaba ölçeklerin blok dizini.
            for (int k = 0; k < 3; ++k) d[7 * 4 + k] = item.detailBlock[k];
            command.detail = m.detail;
        }
        else d[4 * 4 + 3] = 0.0f;
        command.state = { m.blend ? DepthMode::TestOnly : depth, m.blend ? BlendMode::Premultiplied : BlendMode::Opaque, false,
            item.doubleSided ? CullMode::None : CullMode::Back };
        command.state.markCovered = !m.blend;   // gökyüzü yalnız örtülmeyen piksellerde hesaplanır (DrawScene)
        command.profileLabel = item.profileLabel;
        renderer.Submit(std::move(command));
    }

    bool PbrRenderer::HasTransparent(float nearDepth, float farDepth) const
    {
        return std::any_of(m_items.begin(), m_items.end(), [&](const DrawItem& item) {
            return item.mesh && item.material.blend && item.distance - item.boundsRadius <= farDepth && item.distance + item.boundsRadius >= nearDepth
                && !OutsideFrustumSides(m_frame.viewProjection, item.boundsCenter, item.boundsRadius);
        });
    }

    void PbrRenderer::SubmitTransparent(Renderer& renderer, float nearDepth, float farDepth)
    {
        std::vector<const DrawItem*> order;
        for (const DrawItem& item : m_items)
            if (item.mesh && item.material.blend && !OutsideFrustumSides(m_frame.viewProjection, item.boundsCenter, item.boundsRadius) && item.distance - item.boundsRadius <= farDepth && item.distance + item.boundsRadius >= nearDepth)
                order.push_back(&item);
        std::stable_sort(order.begin(), order.end(), [](const DrawItem* a, const DrawItem* b) { return a->distance > b->distance; });
        for (const DrawItem* item : order) SubmitSurface(renderer, *item, DepthMode::TestOnly);
    }

    bool PbrRenderer::PrepareAtmosphere(Renderer& renderer, float atmoVec[5][4])
    {
        const AtmosphereSettings& atmo = m_frame.atmosphere;
        if (!atmo.enabled) return false;
        atmoVec[0][0] = float(atmo.center[0] - m_frame.origin[0]);
        atmoVec[0][1] = float(atmo.center[1] - m_frame.origin[1]);
        atmoVec[0][2] = float(atmo.center[2] - m_frame.origin[2]);
        atmoVec[0][3] = 1.0f;
        atmoVec[1][0] = float(atmo.equatorialRadius);
        atmoVec[1][1] = float(atmo.polarRadius);
        atmoVec[1][2] = float(atmo.equatorialRadius + atmo.height);
        atmoVec[1][3] = atmo.rayleighHeight;
        atmoVec[2][0] = atmo.mieHeight;
        atmoVec[2][1] = atmo.mieG;
        atmoVec[2][2] = atmo.mieScattering;
        atmoVec[2][3] = atmo.mieExtinction;
        for (int k = 0; k < 3; ++k) { atmoVec[3][k] = atmo.rayleigh[k]; atmoVec[4][k] = atmo.pole[k]; }

        // Geçirgenlik tablosu: yalnız tabloyu belirleyen parametreler değişince yeniden hesaplanır.
        const std::array<double, 12> key = { atmo.equatorialRadius, double(atmo.height), double(atmo.rayleigh[0]),
            double(atmo.rayleigh[1]), double(atmo.rayleigh[2]), double(atmo.rayleighHeight), double(atmo.mieExtinction),
            double(atmo.mieHeight), 0, 0, 0, 1 };
        if (!m_atmosphereTable || key != m_atmosphereTableKey)
        {
            std::vector<float> rgb;
            ComputeTransmittanceTable(atmo, rgb);
            TextureDescription td;
            td.width = AtmosphereLutWidth;
            td.height = AtmosphereLutHeight;
            td.format = TextureFormat::RGBA16F;
            td.generateMips = false;
            td.clampToEdge = true;
            td.debugName = "Atmosphere Transmittance";
            td.pixels.resize(size_t(td.width) * td.height * 8);
            for (size_t p = 0; p < size_t(td.width) * td.height; ++p)
            {
                const uint16_t half[4] = { Nebula::FloatToHalf(rgb[p * 3]), Nebula::FloatToHalf(rgb[p * 3 + 1]), Nebula::FloatToHalf(rgb[p * 3 + 2]), Nebula::FloatToHalf(1.0f) };
                std::memcpy(td.pixels.data() + p * 8, half, 8);
            }
            m_atmosphereTable = renderer.CreateTexture(td);
            m_atmosphereTableKey = key;
        }
        return true;
    }

    void PbrRenderer::RenderEnvironment(Renderer& renderer)
    {
        m_probeValid = false;
        if (!IsReady() || !m_frame.lighting.environmentProbe) return;
        float atmoVec[5][4] = {};
        if (!PrepareAtmosphere(renderer, atmoVec)) return;
        const LightingSettings& L = m_frame.lighting;
        float dir[3];
        SunDirection(L, dir);
        const float sun[3] = { SrgbToLinear(L.sunColor[0]) * L.sunIntensity, SrgbToLinear(L.sunColor[1]) * L.sunIntensity,
            SrgbToLinear(L.sunColor[2]) * L.sunIntensity };
        m_probe.Render(renderer, atmoVec, dir, sun, m_frame.focus, m_frame.atmosphere.groundAlbedo, m_atmosphereTable);
        m_probeValid = true;
    }

    void PbrRenderer::RenderAerial(Renderer& renderer)
    {
        float atmoVec[5][4] = {};
        if (!IsReady() || !m_aerialShader || m_frame.orthographic || !PrepareAtmosphere(renderer, atmoVec)) { m_aerialValid = false; return; }
        const AtmosphereSettings& atmo = m_frame.atmosphere;
        // Kutup ekseni a/b oranında gerilmiş uzay: elipsoit a yarıçaplı küre olur.
        const double a = atmo.equatorialRadius, stretch = a / atmo.polarRadius;
        float dir[3];
        SunDirection(m_frame.lighting, dir);
        double up[3], sun[3], along = 0.0, sunAlong = 0.0, r = 0.0, sunLength = 0.0;
        for (int i = 0; i < 3; ++i)
        {
            up[i] = m_frame.origin[i] + double(m_frame.cameraPosition[i]) - atmo.center[i];
            along += up[i] * atmo.pole[i];
            sunAlong += double(dir[i]) * atmo.pole[i];
        }
        for (int i = 0; i < 3; ++i)
        {
            up[i] += (stretch - 1.0) * along * atmo.pole[i];
            sun[i] = dir[i] + (stretch - 1.0) * sunAlong * atmo.pole[i];
            r += up[i] * up[i];
            sunLength += sun[i] * sun[i];
        }
        r = std::sqrt(r);
        if (!(r > 1.0)) { m_aerialValid = false; return; }
        double muSun = 0.0;
        for (int i = 0; i < 3; ++i) { up[i] /= r; sun[i] /= std::sqrt(sunLength); muSun += up[i] * sun[i]; }
        muSun = std::clamp(muSun, -1.0, 1.0);
        const double sinSun = std::sqrt(1.0 - muSun * muSun);
        double side[3];   // yatayda Güneş yönü (Güneş tam başucunda ya da ayakucundaysa herhangi bir yatay yön: tablo φ'ye bağlı değildir)
        const int axis = std::fabs(up[1]) < 0.9 ? 1 : 0;
        double length = 0.0;
        for (int i = 0; i < 3; ++i)
        {
            side[i] = sinSun > 1e-6 ? sun[i] - muSun * up[i] : (i == axis ? 1.0 : 0.0) - up[axis] * up[i];
            length += side[i] * side[i];
        }
        for (double& s : side) s /= std::sqrt(length);

        const double h = std::max(r - a, 1.0), radius = a + h, top = a + atmo.height;
        const double horizon = 0.5 * Pi + std::acos(a / radius);
        const double topAngle = radius > top ? 0.5 * Pi + std::acos(top / radius) : 0.0;
        FullscreenPass pass;
        pass.shader = m_aerialShader;
        pass.texture = m_atmosphereTable;
        auto& k = pass.constants.data;
        SetVec4(k, 0, float(up[0]), float(up[1]), float(up[2]), float(radius));
        SetVec4(k, 1, float(side[0]), float(side[1]), float(side[2]), 1.0f);
        SetVec4(k, 2, float(a), float(horizon), float(topAngle), float(muSun));
        SetVec4(k, 3, float(stretch), float(h), float(top - radius), float(sinSun));
        for (int i = 1; i < 5; ++i) SetVec4(k, 5 + i, atmoVec[i][0], atmoVec[i][1], atmoVec[i][2], atmoVec[i][3]);
        if (m_aerialValid && k == m_aerialKey) return;
        if (!m_aerialTarget)
        {
            RenderTargetDescription d;
            d.width = AerialWidth;
            d.height = AerialHeight;
            d.format = TextureFormat::RGBA16F;
            d.debugName = "Aerial Perspective";
            m_aerialTarget = renderer.CreateRenderTarget(d);
        }
        renderer.BeginRenderPass(m_aerialTarget, nullptr, false);
        renderer.DrawFullscreen(pass);
        m_aerialKey = k;
        m_aerialValid = true;
    }

    CloudMode ParseCloudMode(const std::string& id)
    {
        return id == "volumetric" ? CloudMode::Volumetric : id == "layered" ? CloudMode::Layered : CloudMode::Shell;
    }

    void PbrRenderer::RenderClouds(Renderer& renderer)
    {
        m_cloudRead[0][3] = 0.0f;
        const AtmosphereSettings& atmo = m_frame.atmosphere;
        if (!IsReady() || !m_cloudShader || m_frame.cloudMode == CloudMode::Shell || !atmo.enabled || !atmo.clouds || m_frame.orthographic) return;
        if (!m_cloudNoise)
        {
            if (!m_cloudNoiseJob.valid())
                m_cloudNoiseJob = std::async(std::launch::async, [] {
                    TextureDescription t;
                    int w = 0, h = 0;
                    const std::vector<uint8_t> atlas = PackCloudNoiseAtlas(GenerateCloudNoise(CloudNoiseSize), CloudNoiseColumns, w, h);
                    t.width = uint32_t(w);
                    t.height = uint32_t(h);
                    t.format = TextureFormat::RGBA8;
                    t.generateMips = false;
                    t.clampToEdge = true;
                    t.debugName = "Cloud Noise Atlas";
                    t.pixels.resize(atlas.size());
                    std::memcpy(t.pixels.data(), atlas.data(), atlas.size());
                    return t;
                });
            if (m_cloudNoiseJob.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
            m_cloudNoise = renderer.CreateTexture(m_cloudNoiseJob.get());
        }
        float atmoVec[5][4] = {};
        double inv[16];
        if (!PrepareAtmosphere(renderer, atmoVec) || !InvertMatrix(m_frame.viewProjection, inv)) return;

        // Yarım çözünürlük (Schneider & Vos 2015 bulutu düşük çözünürlükte yürütür); sağda gölge haritası.
        constexpr uint32_t ShadowSize = 384;
        const uint32_t cw = std::max(1u, uint32_t(m_frame.viewportWidth * 0.5f + 0.5f)), ch = std::max(1u, uint32_t(m_frame.viewportHeight * 0.5f + 0.5f));
        const uint32_t tw = cw + ShadowSize, th = std::max(ch, ShadowSize);
        if (!m_cloudTarget || m_cloudTarget->GetDescription().width != tw || m_cloudTarget->GetDescription().height != th)
        {
            RenderTargetDescription d;
            d.width = tw;
            d.height = th;
            d.format = TextureFormat::RGBA32F;   // geçirgenlik ve uzaklık alfada paketli
            d.debugName = "Cloud Layer";
            m_cloudTarget = renderer.CreateRenderTarget(d);
        }

        const LightingSettings& L = m_frame.lighting;
        float dir[3];
        SunDirection(L, dir);
        FullscreenPass pass;
        pass.shader = m_cloudShader;
        pass.texture = m_atmosphereTable;
        pass.extraTextures = { m_cloudNoise, atmo.clouds };
        auto& k = pass.constants.data;
        const float* B = atmo.bodyFrame;
        // Gövde çerçevesinin sağ/sol el oluşu: r1 = ±(kutup × r0).
        const float* q = atmo.pole;
        const float side = B[3] * (q[1] * B[2] - q[2] * B[1]) + B[4] * (q[2] * B[0] - q[0] * B[2]) + B[5] * (q[0] * B[1] - q[1] * B[0]);
        const float extra[4] = { B[0], B[1], B[2], side < 0.0f ? -1.0f : 1.0f };
        const double ndc[4][2] = { { -1, -1 }, { 1, -1 }, { -1, 1 }, { 1, 1 } };
        double corner[4][3];
        for (int c = 0; c < 4; ++c)
        {
            double p[4];
            for (int r = 0; r < 4; ++r) p[r] = inv[r] * ndc[c][0] + inv[4 + r] * ndc[c][1] + inv[12 + r];
            for (int i = 0; i < 3; ++i) corner[c][i] = p[i] / p[3] - m_frame.cameraPosition[i];
            SetVec4(k, c, float(corner[c][0]), float(corner[c][1]), float(corner[c][2]), extra[c]);
        }
        // Bir bulut pikselinin görüş açısı (radyan): düşey görüş açısı / satır sayısı.
        double dot = 0.0, la = 0.0, lb = 0.0;
        for (int i = 0; i < 3; ++i) { dot += corner[0][i] * corner[2][i]; la += corner[0][i] * corner[0][i]; lb += corner[2][i] * corner[2][i]; }
        const float pixelAngle = float(std::acos(std::clamp(dot / std::sqrt(std::max(la * lb, 1e-30)), -1.0, 1.0)) / ch);
        SetVec4(k, 4, m_frame.cameraPosition[0], m_frame.cameraPosition[1], m_frame.cameraPosition[2], pixelAngle);
        for (int i = 0; i < 5; ++i) SetVec4(k, 5 + i, atmoVec[i][0], atmoVec[i][1], atmoVec[i][2], atmoVec[i][3]);

        // Gölge haritasının ekseni: kameranın altındaki nokta (kutup boyunca a/b ölçekli uzayda). Yarı kenar yükseklikle büyür.
        double up[3], along = 0.0, length = 0.0;
        for (int i = 0; i < 3; ++i) { up[i] = double(m_frame.cameraPosition[i]) - atmoVec[0][i]; along += up[i] * atmo.pole[i]; }
        for (int i = 0; i < 3; ++i) { up[i] += (atmo.equatorialRadius / atmo.polarRadius - 1.0) * along * atmo.pole[i]; length += up[i] * up[i]; }
        length = std::sqrt(std::max(length, 1.0));
        for (double& u : up) u /= length;
        const int axis = std::fabs(up[1]) < 0.9 ? 1 : 0;
        double e1[3], e2[3], e1Length = 0.0;
        for (int i = 0; i < 3; ++i) e1[i] = (i == axis ? 1.0 : 0.0) - up[axis] * up[i];
        for (double e : e1) e1Length += e * e;
        for (double& e : e1) e /= std::sqrt(e1Length);
        for (int i = 0; i < 3; ++i) e2[i] = up[(i + 1) % 3] * e1[(i + 2) % 3] - up[(i + 2) % 3] * e1[(i + 1) % 3];
        const float half = float(std::clamp(1.5 * (length - atmo.equatorialRadius), 60.0e3, 1500.0e3));
        const float bottom = 0.3f * atmo.cloudAltitude, top = atmo.cloudAltitude;
        constexpr float Extinction = 0.03f;   // 1/m: kümülüsün görünür ışıkta sönümü 0,01–0,1 1/m

        SetVec4(k, 10, dir[0], dir[1], dir[2], Extinction);
        SetVec4(k, 11, SrgbToLinear(L.sunColor[0]) * L.sunIntensity, SrgbToLinear(L.sunColor[1]) * L.sunIntensity, SrgbToLinear(L.sunColor[2]) * L.sunIntensity, half);
        SetVec4(k, 12, float(cw), float(ch), float(ShadowSize), m_frame.cloudMode == CloudMode::Volumetric ? 2.0f : 1.0f);
        SetVec4(k, 13, float(up[0]), float(up[1]), float(up[2]), bottom);
        SetVec4(k, 14, float(e1[0]), float(e1[1]), float(e1[2]), top);
        SetVec4(k, 15, float(e2[0]), float(e2[1]), float(e2[2]), 0.0f);
        renderer.BeginRenderPass(m_cloudTarget, nullptr, false);
        renderer.DrawFullscreen(pass);

        const float read[5][4] = { { float(cw), float(ch), float(ShadowSize), 1.0f }, { float(up[0]), float(up[1]), float(up[2]), half },
            { float(e1[0]), float(e1[1]), float(e1[2]), bottom }, { float(e2[0]), float(e2[1]), float(e2[2]), top },
            { float(cw) / m_frame.viewportWidth, float(ch) / m_frame.viewportHeight, 0.0f, 0.0f } };
        std::memcpy(m_cloudRead, read, sizeof(read));
    }

    void PbrRenderer::DrawScene(Renderer& renderer)
    {
        if (!IsReady()) return;
        const LightingSettings& L = m_frame.lighting;
        FrameConstants frame;
        SetMatrix(frame.data, 0, m_frame.viewProjection);
        SetMatrix(frame.data, 4, m_lightViewProjection);
        SetVec4(frame.data, 8, m_frame.cameraPosition[0], m_frame.cameraPosition[1], m_frame.cameraPosition[2], m_frame.time);
        float dir[3];
        SunDirection(L, dir);
        SetVec4(frame.data, 9, dir[0], dir[1], dir[2], m_shadowsRendered ? 1.0f : 0.0f);
        const size_t lights = std::min<size_t>(m_frame.pointLights.size(), 8);
        SetVec4(frame.data, 10, SrgbToLinear(L.sunColor[0]) * L.sunIntensity, SrgbToLinear(L.sunColor[1]) * L.sunIntensity,
            SrgbToLinear(L.sunColor[2]) * L.sunIntensity, static_cast<float>(lights));
        SetVec4(frame.data, 11, SrgbToLinear(L.skyColor[0]) * L.ambientIntensity, SrgbToLinear(L.skyColor[1]) * L.ambientIntensity,
            SrgbToLinear(L.skyColor[2]) * L.ambientIntensity, 0.0f);
        SetVec4(frame.data, 12, SrgbToLinear(L.groundColor[0]) * L.ambientIntensity, SrgbToLinear(L.groundColor[1]) * L.ambientIntensity,
            SrgbToLinear(L.groundColor[2]) * L.ambientIntensity, 0.0f);
        const float texel = m_shadowMapSize > 0 ? 1.0f / static_cast<float>(m_shadowMapSize) : 0.0f;
        // Normal ofseti: bir gölge texel'inin dünya boyu kadar (Holbert 2011).
        const float normalOffset = m_stats.shadowRadius * 2.0f * texel * 1.5f;
        // Derinlik payı en çok iki gölge tekseli (ışık yönünde; kutu derinliği 4 yarıçap): geniş kutuda sabit pay desimetreleri bulur ve
        // küçük nesnelerin gölgesi tabanlarından kopar.
        SetVec4(frame.data, 13, texel, normalOffset, std::min(L.depthBias, texel), 0.0f);
        // Ay ışığı (32: yön, bayrak 0 kapalı / 1 açık / 2 açık ve gölge haritası Ay'ın; 33: ışınım).
        {
            float md[3];
            MoonDirection(L, md);
            const float flag = L.moonRatio > 0.0f ? (m_shadowFromMoon && m_shadowsRendered ? 2.0f : 1.0f) : 0.0f;
            SetVec4(frame.data, 32, md[0], md[1], md[2], flag);
            SetVec4(frame.data, 33, SrgbToLinear(L.sunColor[0]) * L.sunIntensity * L.moonRatio,
                SrgbToLinear(L.sunColor[1]) * L.sunIntensity * L.moonRatio, SrgbToLinear(L.sunColor[2]) * L.sunIntensity * L.moonRatio, 0.0f);
        }
        SetVec4(frame.data, 14, SrgbToLinear(L.fogColor[0]), SrgbToLinear(L.fogColor[1]), SrgbToLinear(L.fogColor[2]), std::max(0.0f, L.fogDensity));
        for (size_t i = 0; i < lights; ++i)
        {
            const PointLight& p = m_frame.pointLights[i];
            SetVec4(frame.data, 16 + i * 2, p.position[0], p.position[1], p.position[2], std::max(0.01f, p.range));
            SetVec4(frame.data, 17 + i * 2, p.color[0] * p.intensity, p.color[1] * p.intensity, p.color[2] * p.intensity, 0.0f);
        }
        frame.shadowMap = m_shadowsRendered ? m_shadowMap : nullptr;

        // Atmosfer sabitleri (40..44): merkez çizim uzayında (çift duyarlıkla çıkarılır).
        const AtmosphereSettings& atmo = m_frame.atmosphere;
        float atmoVec[5][4] = {};
        if (PrepareAtmosphere(renderer, atmoVec))
        {
            for (int i = 0; i < 5; ++i) SetVec4(frame.data, 40 + i, atmoVec[i][0], atmoVec[i][1], atmoVec[i][2], atmoVec[i][3]);
            frame.atmosphere = m_atmosphereTable;
            if (m_aerialValid)
            {
                frame.aerial = m_aerialTarget;
                std::copy_n(m_aerialKey.begin(), 16, frame.data.begin() + 55 * 4);
            }
        }
        // Ortam ışığı yoklaması (EnvironmentProbe): SH9 ışınım, t12; 45.y bayrağı.
        frame.environment = m_probeValid ? m_probe.Coefficients() : nullptr;
        frame.environmentSpecular = m_probeValid ? m_probe.Specular() : nullptr;

        // Bulut katmanı (46..49, t11): atmosferli cismin örtü haritası.
        const bool clouds = atmo.enabled && atmo.clouds != nullptr;
        frame.clouds = clouds ? atmo.clouds : nullptr;
        SetVec4(frame.data, 46, atmo.cloudAltitude, clouds ? 1.0f : 0.0f, atmo.cloudAlbedo, 0.0f);
        for (int r = 0; r < 3; ++r)
            SetVec4(frame.data, 47 + r, atmo.bodyFrame[r * 3 + 0], atmo.bodyFrame[r * 3 + 1], atmo.bodyFrame[r * 3 + 2], 0.0f);

        const bool cloudLayer = clouds && m_cloudRead[0][3] > 0.5f;
        frame.cloudLayer = cloudLayer ? m_cloudTarget : nullptr;
        if (cloudLayer) for (int i = 0; i < 5; ++i) SetVec4(frame.data, 50 + i, m_cloudRead[i][0], m_cloudRead[i][1], m_cloudRead[i][2], m_cloudRead[i][3]);

        // Ön pozlama (otomatik pozlama açıkken): ışık veren bütün çizimler E ile çarpar (45.x bayrağı, t10).
        frame.exposure = m_frame.exposure;
        SetVec4(frame.data, 45, m_frame.exposure ? 1.0f : 0.0f, m_probeValid ? 1.0f : 0.0f, m_frame.viewportHeight, 0.0f);
        renderer.SetFrameConstants(frame);   // yıldızlar ve gökyüzü pozlama dokusunu kare sabitlerinden okur

        // Gök küresi: yıldızlar sonsuz uzaklıkta; her şeyden önce, derinliksiz ve toplamalı çizilir (StarField.h).
        if (m_frame.stars.enabled)
        {
            StarSettings stars = m_frame.stars;
            stars.preExposed = m_frame.exposure != nullptr;
            m_stars.Draw(renderer, stars);
            m_stats.stars = m_stars.Count();
        }

        // Atmosferin gökyüzü (O'Neil 2005 "SkyFromSpace"): arka plan (yıldızlar) geçirgenlikle süzülür, içe saçılan ışık
        // eklenir; ikisi tek ışın yürüyüşünden çıkar ve çift kaynaklı karışımla tek geçişte yazılır (BlendMode::DualSource).
        // Opak yüzeyler gökyüzünün üstüne yazdığından gökyüzü onlardan sonra, yalnız örtülmeyen piksellerde hesaplanır
        // (RenderState::markCovered şablonu; Real-Time Rendering 4. bs. §18.4.5, örtülen pikseli gölgelendirmeme). Saydamlar
        // gökyüzünün üstüne karıştığından ilk saydam çizimden önce gelmelidir. Işın yönleri dört köşe ışınından afin (görüntü düzleminde doğrusal) elde edilir; köşeler
        // görüş × izdüşüm matrisinin tersiyle çift duyarlıkla bulunur.
        bool skyPending = atmo.enabled && m_skyShader;
        auto drawSky = [&]()
        {
            if (!skyPending) return;
            skyPending = false;
            FullscreenPass pass;
            pass.shader = m_skyShader;
            pass.texture = m_atmosphereTable;
            pass.inputs[0] = m_frame.exposure;
            double inv[16];
            if (InvertMatrix(m_frame.viewProjection, inv))
            {
                const double ndc[4][2] = { { -1, -1 }, { 1, -1 }, { -1, 1 }, { 1, 1 } };
                for (int c = 0; c < 4; ++c)
                {
                    // Kırpma uzayında (x, y, 0, 1) → dünya (sütun ana)
                    double p[4];
                    for (int r = 0; r < 4; ++r) p[r] = inv[0 * 4 + r] * ndc[c][0] + inv[1 * 4 + r] * ndc[c][1] + inv[3 * 4 + r];
                    for (int k = 0; k < 3; ++k) p[k] = p[k] / p[3] - m_frame.cameraPosition[k];
                    SetVec4(pass.constants.data, c, float(p[0]), float(p[1]), float(p[2]), 0.0f);
                }
                for (int i = 0; i < 5; ++i) SetVec4(pass.constants.data, 5 + i, atmoVec[i][0], atmoVec[i][1], atmoVec[i][2], atmoVec[i][3]);
                SetVec4(pass.constants.data, 10, dir[0], dir[1], dir[2], 0.0f);
                SetVec4(pass.constants.data, 11, frame.data[40], frame.data[41], frame.data[42], 0.0f);
                SetVec4(pass.constants.data, 12, m_frame.exposure ? 1.0f : 0.0f, 0.0f, 0.0f, 0.0f);
                SetVec4(pass.constants.data, 4, m_frame.cameraPosition[0], m_frame.cameraPosition[1], m_frame.cameraPosition[2], 0.0f);
                if (cloudLayer)
                {
                    pass.inputs[1] = m_cloudTarget;
                    SetVec4(pass.constants.data, 13, m_cloudRead[0][0], m_cloudRead[0][1], m_cloudRead[0][2], 1.0f);
                    SetVec4(pass.constants.data, 14, m_cloudRead[4][0], m_cloudRead[4][1], 0.0f, 0.0f);
                }
                if (m_aerialValid)
                {
                    pass.inputs[2] = m_aerialTarget;
                    const auto& t = m_aerialKey;   // AE(0..3), düzen: CreateAtmosphereSkyShader
                    auto& k = pass.constants.data;
                    for (int c = 0; c < 4; ++c) k[c * 4 + 3] = t[c];
                    SetVec4(k, 15, t[4], t[5], t[6], t[7]);
                    k[4 * 4 + 3] = t[8]; k[10 * 4 + 3] = t[9]; k[11 * 4 + 3] = t[10]; k[12 * 4 + 1] = t[11];
                    k[12 * 4 + 2] = t[12]; k[12 * 4 + 3] = t[13]; k[14 * 4 + 2] = t[14]; k[14 * 4 + 3] = t[15];
                }
                pass.blend = BlendMode::DualSource;
                pass.uncoveredOnly = true;
                renderer.DrawFullscreen(pass);
            }
        };

        // Çoklu izdüşüm hacmi ("multi-frustum rendering", Cozzi & Ring, "3D Engine Design for Virtual Globes" §6.4):
        // görüş hacmi derinlik boyunca kesitlere bölünür; kesitler uzaktan yakına, her biri kendi yakın/uzak düzlemiyle
        // ve derinlik testiyle çizilir, aralarında derinlik temizlenir. Bir nesne kestiği her kesitte çizilir; donanım
        // kırpması onu kesit sınırında böler. Ay yüzeyinden gezegenlere 10¹³ oranındaki derinlik aralığı böylece
        // birkaç kesite sığar. Ana kesit dışındakiler gölge almaz (gölge haritası odak çevresindedir).
        m_particles.Prepare(renderer, m_frame.particles, m_frame.origin, m_frame.cameraPosition);
        m_stats.distantItems = 0;
        for (const DrawItem& item : m_items) if (item.distant) ++m_stats.distantItems;
        // Görüş hacmi elemesi (sınır küresi) ve çizim sırası: önce modeller (sahne sırasıyla), sonra arazi öbekleri yakından
        // uzağa. Arazinin piksel hesabı pahalıdır; önünde duran modelin ve yakın öbeğin örttüğü pikseller erken derinlik
        // testiyle elenir (Real-Time Rendering 4. bs. §18.4.5 ve §19.4).
        std::vector<const DrawItem*> opaque, terrain;
        opaque.reserve(m_items.size());
        m_stats.culledItems = 0;
        for (const DrawItem& item : m_items)
        {
            if (!item.mesh) continue;
            if (OutsideFrustumSides(m_frame.viewProjection, item.boundsCenter, item.boundsRadius)) { ++m_stats.culledItems; continue; }
            if (!item.material.blend) (item.material.lodChunk ? terrain : opaque).push_back(&item);
        }
        std::stable_sort(terrain.begin(), terrain.end(),
            [](const DrawItem* a, const DrawItem* b) { return a->distance - a->boundsRadius < b->distance - b->boundsRadius; });
        opaque.insert(opaque.end(), terrain.begin(), terrain.end());
        m_stats.slices = m_slices.size() + 1;
        // Kesitte gökyüzünün üstüne karışacak bir şey var mı? Efektlerin derinliği burada bilinmez: varsa evet sayılır.
        const bool effects = !m_frame.plumes.empty() || (m_frame.particles && !m_frame.particles->Items().empty()) || (m_frame.energyEffects && !m_frame.energyEffects->Items().empty());
        for (size_t s = m_slices.size(); s-- > 0;)
        {
            const FrustumSlice& slice = m_slices[s];
            FrameConstants far = frame;
            SetMatrix(far.data, 0, slice.viewProjection);
            SetVec4(far.data, 9, dir[0], dir[1], dir[2], 0.0f); // gölge kapalı
            // Parçacıklar kesitlerin bindiği bölgede iki kez çizilmesin: her geçiş yalnız kendi kesişmeyen derinlik
            // aralığındaki parçacık piksellerini yazar, [bu kesitin yakını, bir uzak kesitin yakını).
            SetVec4(far.data, 15, slice.nearPlane, s + 1 < m_slices.size() ? m_slices[s + 1].nearPlane : 3.0e38f, 1.0f, 0.0f);
            far.shadowMap = nullptr;
            renderer.SetFrameConstants(far);
            bool any = false;
            for (const DrawItem* item : opaque)
            {
                if (item->distance - item->boundsRadius > slice.farPlane || item->distance + item->boundsRadius < slice.nearPlane) continue;
                SubmitSurface(renderer, *item, DepthMode::TestWrite);
                any = true;
            }
            if (effects || HasTransparent(slice.nearPlane, slice.farPlane)) drawSky();
            SubmitTransparent(renderer, slice.nearPlane, slice.farPlane);
            m_plumes.Submit(renderer, m_frame.plumes);
            m_particles.Submit(renderer);
            SubmitEnergy(renderer, slice.viewProjection, slice.nearPlane, s + 1 < m_slices.size() ? m_slices[s + 1].nearPlane : 3.0e38f);
            if (any) renderer.ClearDepth();
        }

        SetVec4(frame.data, 15, -3.0e38f, m_slices.empty() ? 3.0e38f : m_slices[0].nearPlane, m_frame.orthographic ? 0.0f : 1.0f, 0.0f);
        renderer.SetFrameConstants(frame);
        for (const DrawItem* item : opaque)
            if (!item->distant) SubmitSurface(renderer, *item, DepthMode::TestWrite);
        drawSky();
        SubmitTransparent(renderer, -3.0e38f, m_slices.empty() ? 3.0e38f : m_slices[0].nearPlane);
        m_plumes.Submit(renderer, m_frame.plumes);   // saydam: opak yüzeylerden sonra, dumandan önce
        m_particles.Submit(renderer);
        SubmitEnergy(renderer, m_frame.viewProjection, -3.0e38f, m_slices.empty() ? 3.0e38f : m_slices[0].nearPlane);
        renderer.Flush();
        // Sonraki çizimler (ızgara, izler, arayüz) gölge haritasını bağlamasın.
        renderer.SetFrameConstants(FrameConstants{});
    }

    std::vector<std::string> TextureLibrary::BuiltInNames()
    {
        std::vector<std::string> names;
        for (const std::string& n : Assets::ProceduralTextureNames()) names.push_back("builtin:" + n);
        return names;
    }

    bool TextureLibrary::Has(const std::string& path, bool srgb) const
    {
        const std::string key = (srgb ? "s|" : "l|") + path;
        return std::any_of(m_cache.begin(), m_cache.end(), [&](const Entry& e) { return e.key == key; });
    }

    void TextureLibrary::Set(const std::string& path, bool srgb, std::shared_ptr<Texture> texture)
    {
        const std::string key = (srgb ? "s|" : "l|") + path;
        for (Entry& e : m_cache)
            if (e.key == key) { e.texture = std::move(texture); return; }
        m_cache.push_back({ key, std::move(texture) });
    }

    std::shared_ptr<Texture> TextureLibrary::Get(const std::string& path, bool srgb, bool gray)
    {
        if (path.empty()) return nullptr;
        const std::string key = (gray ? "g|" : srgb ? "s|" : "l|") + path;
        for (const Entry& e : m_cache)
            if (e.key == key) return e.texture;
        if (path.rfind("display:", 0) == 0) return nullptr;   // içeriği uygulama verir (Set); henüz yok

        Assets::Image image;
        std::string error;
        bool ok;
        if (path.rfind("builtin:", 0) == 0)
        {
            ok = Assets::GenerateProceduralTexture(path.substr(8), image);
            if (!ok) error = "Bilinmeyen yerleşik doku: " + path;
        }
        else
        {
            ok = Assets::LoadImageFile(path, image, &error, gray ? 1 : 4);
        }
        std::shared_ptr<Texture> texture;
        if (ok)
        {
            TextureDescription d;
            d.width = image.width;
            d.height = image.height;
            d.format = image.channels == 1 ? TextureFormat::R8 : srgb ? TextureFormat::RGBA8_SRGB : TextureFormat::RGBA8;
            d.pixels.resize(image.rgba.size());
            std::memcpy(d.pixels.data(), image.rgba.data(), image.rgba.size());
            d.generateMips = true;
            d.debugName = path;
            texture = m_renderer.CreateTexture(d);
        }
        else
        {
            m_lastError = error;
        }
        m_cache.push_back({ key, texture }); // başarısız yükleme de önbelleğe girer: her karede yeniden denenmez
        return texture;
    }
}
