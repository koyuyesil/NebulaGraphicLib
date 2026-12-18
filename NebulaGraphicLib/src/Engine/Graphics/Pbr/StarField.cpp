#include "StarField.h"

#include "../../Math/CelestialMath.h"
#include "../../Assets/ImageLoader.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace Nebula::Pbr
{
    namespace
    {
        constexpr double Pi = 3.14159265358979323846;
        constexpr double Deg = Pi / 180.0;
        constexpr double SunApparentMagnitude = -26.74; // V bandı (Allen's Astrophysical Quantities, 4. bs.)
        constexpr double ArcsecSquared = (Pi / 648000.0) * (Pi / 648000.0);   // sr
        constexpr double PsfRadiusSigmas = 3.0;

        // IEEE 754 binary32 → binary16 (en yakına yuvarlama; taşma ∞, alttaşma alt normal/0).
        uint16_t FloatToHalf(float value)
        {
            uint32_t x;
            std::memcpy(&x, &value, 4);
            const uint32_t sign = (x >> 16) & 0x8000u;
            int32_t exp = int32_t((x >> 23) & 0xFF) - 127 + 15;
            uint32_t mant = x & 0x7FFFFFu;
            if (((x >> 23) & 0xFF) == 0xFF) return uint16_t(sign | 0x7C00u | (mant ? 0x200u : 0u));
            if (exp >= 31) return uint16_t(sign | 0x7C00u);
            if (exp <= 0)
            {
                if (exp < -10) return uint16_t(sign);
                mant |= 0x800000u;
                const uint32_t shift = uint32_t(14 - exp);
                uint32_t half = mant >> shift;
                const uint32_t rem = mant & ((1u << shift) - 1u), mid = 1u << (shift - 1);
                if (rem > mid || (rem == mid && (half & 1u))) ++half;
                return uint16_t(sign | half);
            }
            uint32_t half = sign | (uint32_t(exp) << 10) | (mant >> 13);
            const uint32_t rem = mant & 0x1FFFu;
            if (rem > 0x1000u || (rem == 0x1000u && (half & 1u))) ++half;
            return uint16_t(half);
        }

        // Yıldız dörtgeni: d[0..3] = VP·R (sütun ana), d[4].x ölçek, d[4].y ön pozlama, d[5].xy = (2/W, 2/H),
        // d[5].z = σ (px), d[5].w = dörtgen yarıçapı (px, 3σ). Köşe: J2000 yönü, renk × akı, köşe (±1, ±1).
        const char* StarVertexHLSL = R"hlsl(
cbuffer DrawData : register(b0) { float4 d[16]; };
struct VSInput { float3 Position : POSITION; float3 Color : COLOR; float2 Corner : TEXCOORD0; };
struct VSOutput { float4 Position : SV_POSITION; float3 Color : COLOR; float2 Offset : TEXCOORD0; };
VSOutput VSMain(VSInput input)
{
    // Sütun ana: float4x4(c0..c3) devrik yerleşir, mul(v, M) == M · v. Konum birim yön (sonsuz uzaklık).
    float4x4 m = float4x4(d[0], d[1], d[2], d[3]);
    VSOutput o;
    o.Position = mul(float4(input.Position, 1.0f), m);
    float2 offset = input.Corner * d[5].w;                         // piksel
    o.Position.xy += offset * d[5].xy * o.Position.w;
    o.Position.z = o.Position.w * 0.5f; // derinlik kullanılmaz; kırpma aralığının içinde kalsın
    o.Color = input.Color * d[4].x;
    o.Offset = offset;
    return o;
}
)hlsl";
        // Ön pozlama (d[4].y = 1): kare dokusu t10 / u_Exposure, r = log2 E (PbrShaders.h ile aynı).
        const char* StarPixelHLSL = R"hlsl(
cbuffer DrawData : register(b0) { float4 d[16]; };
Texture2D ExposureTex : register(t10);
struct VSOutput { float4 Position : SV_POSITION; float3 Color : COLOR; float2 Offset : TEXCOORD0; };
float4 PSMain(VSOutput input) : SV_TARGET
{
    float e = d[4].y > 0.5f ? exp2(ExposureTex.Load(int3(0, 0, 0)).r) : 1.0f;
    float s2 = d[5].z * d[5].z;
    float r2 = dot(input.Offset, input.Offset);
    // Normalize Gauss PSF (3σ'da kesilir: kalan kütle 1 − e^(−4,5) ile yeniden normalize)
    float w = r2 > d[5].w * d[5].w ? 0.0f : exp(-0.5f * r2 / s2) / (6.2831853f * s2 * 0.98889f);
    return float4(input.Color * (w * e), 1.0f);
}
)hlsl";
        const char* StarVertexGLSL = R"glsl(#version 330 core
layout(location = 0) in vec3 a_Position;
layout(location = 1) in vec3 a_Color;
layout(location = 2) in vec2 a_Corner;
uniform vec4 u_Data[16];
out vec3 v_Color;
out vec2 v_Offset;
void main()
{
    mat4 m = mat4(u_Data[0], u_Data[1], u_Data[2], u_Data[3]);
    gl_Position = m * vec4(a_Position, 1.0);
    vec2 offset = a_Corner * u_Data[5].w;
    gl_Position.xy += offset * u_Data[5].xy * gl_Position.w;
    gl_Position.z = gl_Position.w * 0.5;
    v_Color = a_Color * u_Data[4].x;
    v_Offset = offset;
}
)glsl";
        const char* StarFragmentGLSL = R"glsl(#version 330 core
in vec3 v_Color;
in vec2 v_Offset;
out vec4 o_Color;
uniform vec4 u_Data[16];
uniform sampler2D u_Exposure;
void main()
{
    float e = u_Data[4].y > 0.5 ? exp2(texelFetch(u_Exposure, ivec2(0, 0), 0).r) : 1.0;
    float s2 = u_Data[5].z * u_Data[5].z;
    float r2 = dot(v_Offset, v_Offset);
    float w = r2 > u_Data[5].w * u_Data[5].w ? 0.0 : exp(-0.5 * r2 / s2) / (6.2831853 * s2 * 0.98889);
    o_Color = vec4(v_Color * (w * e), 1.0);
}
)glsl";

        // Arka plan: birim küp (konum = J2000 yönü), her pikselde yön → eşdikdörtgen (u = 0,5 − α/2π, v = 0,5 − δ/π).
        // d[0..3] = VP·R, d[4].x = ışıklılık ölçeği, d[4].y ön pozlama. Doku büyütülerek okunur: yalnız 0. seviye
        // (u dikişinde türev sıçraması mip seçimini bozmaz).
        const char* SkyVertexHLSL = R"hlsl(
cbuffer DrawData : register(b0) { float4 d[16]; };
struct VSInput { float3 Position : POSITION; };
struct VSOutput { float4 Position : SV_POSITION; float3 Dir : TEXCOORD0; };
VSOutput VSMain(VSInput input)
{
    float4x4 m = float4x4(d[0], d[1], d[2], d[3]);
    VSOutput o;
    o.Position = mul(float4(input.Position, 1.0f), m);
    o.Position.z = o.Position.w * 0.5f;
    o.Dir = input.Position;
    return o;
}
)hlsl";
        const char* SkyPixelHLSL = R"hlsl(
cbuffer DrawData : register(b0) { float4 d[16]; };
Texture2D SkyTex : register(t0);
Texture2D ExposureTex : register(t10);
SamplerState WrapSampler : register(s1);
struct VSOutput { float4 Position : SV_POSITION; float3 Dir : TEXCOORD0; };
float4 PSMain(VSOutput input) : SV_TARGET
{
    float3 n = normalize(input.Dir);
    float ra = atan2(n.y, n.x), dec = asin(clamp(n.z, -1.0f, 1.0f));
    float2 uv = float2(frac(0.5f - ra / 6.2831853f), 0.5f - dec / 3.1415927f);
    float e = d[4].y > 0.5f ? exp2(ExposureTex.Load(int3(0, 0, 0)).r) : 1.0f;
    return float4(SkyTex.SampleLevel(WrapSampler, uv, 0).rgb * (d[4].x * e), 1.0f);
}
)hlsl";
        const char* SkyVertexGLSL = R"glsl(#version 330 core
layout(location = 0) in vec3 a_Position;
uniform vec4 u_Data[16];
out vec3 v_Dir;
void main()
{
    mat4 m = mat4(u_Data[0], u_Data[1], u_Data[2], u_Data[3]);
    gl_Position = m * vec4(a_Position, 1.0);
    gl_Position.z = gl_Position.w * 0.5;
    v_Dir = a_Position;
}
)glsl";
        const char* SkyFragmentGLSL = R"glsl(#version 330 core
in vec3 v_Dir;
out vec4 o_Color;
uniform vec4 u_Data[16];
uniform sampler2D u_Tex0;
uniform sampler2D u_Exposure;
void main()
{
    vec3 n = normalize(v_Dir);
    float ra = atan(n.y, n.x), dec = asin(clamp(n.z, -1.0, 1.0));
    vec2 uv = vec2(fract(0.5 - ra / 6.2831853), 0.5 - dec / 3.1415927);
    float e = u_Data[4].y > 0.5 ? exp2(texelFetch(u_Exposure, ivec2(0, 0), 0).r) : 1.0;
    o_Color = vec4(textureLod(u_Tex0, uv, 0.0).rgb * (u_Data[4].x * e), 1.0);
}
)glsl";

        // Wyman, Sloan & Shirley 2013, "Simple Analytic Approximations to the CIE XYZ Color Matching Functions",
        // JCGT 2(2): çok-loblu parçalı Gauss uydurması.
        double Lobe(double x, double mu, double s1, double s2)
        {
            const double t = (x - mu) / (x < mu ? s1 : s2);
            return std::exp(-0.5 * t * t);
        }
        void Cmf(double nm, double& x, double& y, double& z)
        {
            x = 1.056 * Lobe(nm, 599.8, 37.9, 31.0) + 0.362 * Lobe(nm, 442.0, 16.0, 26.7) - 0.065 * Lobe(nm, 501.1, 20.4, 26.2);
            y = 0.821 * Lobe(nm, 568.8, 46.9, 40.5) + 0.286 * Lobe(nm, 530.9, 16.3, 31.1);
            z = 1.217 * Lobe(nm, 437.0, 11.8, 36.0) + 0.681 * Lobe(nm, 459.0, 26.0, 13.8);
        }
    }

    double StarField::TemperatureFromBV(double bv)
    {
        bv = std::clamp(bv, -0.4, 2.0);
        return 4600.0 * (1.0 / (0.92 * bv + 1.7) + 1.0 / (0.92 * bv + 0.62));
    }

    void StarField::BlackbodyRgb(double kelvin, float rgb[3])
    {
        // Planck: B(λ, T) ∝ λ⁻⁵ / (exp(c₂ / λT) − 1), c₂ = hc/k = 1,438777e-2 m·K. 380–780 nm, 5 nm adım.
        constexpr double C2 = 1.438777e-2;
        double X = 0.0, Y = 0.0, Z = 0.0;
        for (double nm = 380.0; nm <= 780.0; nm += 5.0)
        {
            const double l = nm * 1e-9;
            const double b = 1.0 / (std::pow(l, 5.0) * (std::exp(C2 / (l * kelvin)) - 1.0));
            double x, y, z;
            Cmf(nm, x, y, z);
            X += b * x; Y += b * y; Z += b * z;
        }
        X /= Y; Z /= Y; Y = 1.0;
        // XYZ → doğrusal sRGB (IEC 61966-2-1, D65).
        const double r = 3.2406 * X - 1.5372 * Y - 0.4986 * Z;
        const double g = -0.9689 * X + 1.8758 * Y + 0.0415 * Z;
        const double bl = 0.0557 * X - 0.2040 * Y + 1.0570 * Z;
        rgb[0] = static_cast<float>(std::max(0.0, r));
        rgb[1] = static_cast<float>(std::max(0.0, g));
        rgb[2] = static_cast<float>(std::max(0.0, bl));
    }

    void StarField::CelestialToLocal(double poleRaDeg, double poleDecDeg, double latitudeDeg, double localAngleDeg, double out[9])
    {
        CelestialMath::EquatorialToHorizon(poleRaDeg, poleDecDeg, latitudeDeg, localAngleDeg, out); // gök cisimleriyle ortak
    }

    bool StarField::ParseCatalog(const std::string& text, std::vector<StarRecord>& out, std::string* error)
    {
        std::istringstream in(text);
        std::string line;
        int lineNumber = 0;
        while (std::getline(in, line))
        {
            ++lineNumber;
            if (line.empty() || line[0] == '#') continue;
            for (char& c : line) if (c == ',') c = ' ';
            std::istringstream row(line);
            StarRecord s{};
            if (!(row >> s.raDeg >> s.decDeg >> s.vmag >> s.bv))
            {
                if (error) *error = "Yıldız kataloğu satır " + std::to_string(lineNumber) + " okunamadı";
                return false;
            }
            float pmRa = 0.0f, pmDec = 0.0f;   // isteğe bağlı sütunlar (eski dosyalarda yok)
            if (row >> pmRa >> pmDec) { s.pmRa = pmRa; s.pmDec = pmDec; }
            out.push_back(s);
        }
        return true;
    }

    void StarField::ApparentDirection(const StarRecord& star, double jd, double out[3])
    {
        const double ra = star.raDeg * Deg, dec = star.decDeg * Deg;
        const double ca = std::cos(ra), sa = std::sin(ra), cd = std::cos(dec), sd = std::sin(dec);
        const double t = (jd - 2451545.0) / 365.25;                    // Jülyen yılı
        const double k = Pi / 648000.0 * t;                            // ″ → rad, × süre
        const double ea[3] = { -sa, ca, 0.0 }, ed[3] = { -sd * ca, -sd * sa, cd };
        double p[3] = { cd * ca, cd * sa, sd };
        for (int i = 0; i < 3; ++i) p[i] += (star.pmRa * ea[i] + star.pmDec * ed[i]) * k;
        const double n = std::sqrt(p[0] * p[0] + p[1] * p[1] + p[2] * p[2]);
        for (int i = 0; i < 3; ++i) out[i] = p[i] / n;
    }

    double StarField::PolarCapLuminance(const float* rgb, int width, int height, double minDecDeg)
    {
        double sum = 0.0, weight = 0.0;
        for (int y = 0; y < height; ++y)
        {
            const double dec = (0.5 - (y + 0.5) / height) * Pi;
            if (dec < minDecDeg * Deg) break;
            const double w = std::cos(dec);   // eşdikdörtgen piksel alanı ∝ cos δ
            for (int x = 0; x < width; ++x)
            {
                const float* c = rgb + (size_t(y) * width + x) * 3;
                sum += w * (0.2126 * c[0] + 0.7152 * c[1] + 0.0722 * c[2]);
                weight += w;
            }
        }
        return weight > 0.0 ? sum / weight : 0.0;
    }

    void StarField::Initialize(Renderer& renderer)
    {
        const bool d3d = renderer.GetBackendType() == BackendType::DirectX11;
        ShaderDescription shader = d3d ? ShaderDescription{ ShaderLanguage::HLSL, StarVertexHLSL, StarPixelHLSL, "Star Field (HLSL)" }
                                       : ShaderDescription{ ShaderLanguage::GLSL, StarVertexGLSL, StarFragmentGLSL, "Star Field (GLSL)" };
        shader.inputLayout = { { VertexAttributeSemantic::Position, 0, 0, 3 }, { VertexAttributeSemantic::Color0, 1, 12, 3 },
            { VertexAttributeSemantic::TexCoord0, 2, 24, 2 } };
        m_material = renderer.CreateMaterial(renderer.CreateShader(shader));
        ShaderDescription sky = d3d ? ShaderDescription{ ShaderLanguage::HLSL, SkyVertexHLSL, SkyPixelHLSL, "Sky Background (HLSL)" }
                                    : ShaderDescription{ ShaderLanguage::GLSL, SkyVertexGLSL, SkyFragmentGLSL, "Sky Background (GLSL)" };
        sky.inputLayout = { { VertexAttributeSemantic::Position, 0, 0, 3 } };
        m_backgroundMaterial = renderer.CreateMaterial(renderer.CreateShader(sky));
        MeshDescription cube;
        cube.vertexStrideBytes = 3 * sizeof(float);
        cube.layout = { { VertexAttributeSemantic::Position, 0, 0, 3 } };
        for (int i = 0; i < 8; ++i)
            cube.vertices.insert(cube.vertices.end(), { (i & 1) ? 1.0f : -1.0f, (i & 2) ? 1.0f : -1.0f, (i & 4) ? 1.0f : -1.0f });
        cube.indices = { 0, 1, 3, 0, 3, 2,  4, 6, 7, 4, 7, 5,  0, 4, 5, 0, 5, 1,  2, 3, 7, 2, 7, 6,  0, 2, 6, 0, 6, 4,  1, 5, 7, 1, 7, 3 };
        m_cube = renderer.CreateMesh(cube);
        m_mesh.reset();
        m_loadedPath.clear();
        m_records.clear();
        m_background.reset();
        m_backgroundPath.clear();
        m_count = 0;
    }

    void StarField::Shutdown()
    {
        m_mesh.reset();
        m_material.reset();
        m_backgroundMaterial.reset();
        m_cube.reset();
        m_background.reset();
        m_backgroundPath.clear();
        m_loadedPath.clear();
        m_records.clear();
        m_count = 0;
    }

    bool StarField::Load(Renderer& renderer, const std::string& path, double jd)
    {
        if (path != m_loadedPath)
        {
            m_loadedPath = path;
            m_mesh.reset();
            m_records.clear();
            m_count = 0;
            m_error.clear();
            std::ifstream file(std::filesystem::u8path(path), std::ios::binary);
            if (!file) { m_error = "Yıldız kataloğu açılamadı: " + path; return false; }
            std::ostringstream text;
            text << file.rdbuf();
            if (!ParseCatalog(text.str(), m_records, &m_error) || m_records.empty()) { m_records.clear(); return false; }
        }
        if (m_records.empty()) return false;
        // Özdevinim: tarih 0,1 yıldan çok değiştiyse köşeler yeniden kurulur (en hızlı BSC yıldızı ~10″/yıl → 1″).
        if (m_mesh && std::fabs(jd - m_meshJd) < 36.5) return true;
        m_meshJd = jd;

        // Köşe: J2000 eksenlerinde tarihteki yön + renk × göreli akı (m = 0 yıldızına göre) + köşe (±1, ±1).
        MeshDescription mesh;
        mesh.topology = PrimitiveTopology::Triangles;
        mesh.vertexStrideBytes = 8 * sizeof(float);
        mesh.layout = { { VertexAttributeSemantic::Position, 0, 0, 3 }, { VertexAttributeSemantic::Color0, 1, 12, 3 },
            { VertexAttributeSemantic::TexCoord0, 2, 24, 2 } };
        mesh.vertices.reserve(m_records.size() * 32);
        mesh.indices.reserve(m_records.size() * 6);
        static const float corners[4][2] = { { -1, -1 }, { 1, -1 }, { 1, 1 }, { -1, 1 } };
        for (const StarRecord& s : m_records)
        {
            double dir[3];
            ApparentDirection(s, jd, dir);
            float rgb[3];
            BlackbodyRgb(TemperatureFromBV(s.bv), rgb);
            const float flux = static_cast<float>(std::pow(10.0, -0.4 * s.vmag)); // Pogson
            const uint32_t base = static_cast<uint32_t>(mesh.vertices.size() / 8);
            for (const auto& c : corners)
                mesh.vertices.insert(mesh.vertices.end(), { float(dir[0]), float(dir[1]), float(dir[2]), rgb[0] * flux, rgb[1] * flux, rgb[2] * flux, c[0], c[1] });
            mesh.indices.insert(mesh.indices.end(), { base, base + 1, base + 2, base, base + 2, base + 3 });
        }
        m_mesh = renderer.CreateMesh(mesh);
        m_count = m_records.size();
        return m_mesh != nullptr;
    }

    bool StarField::LoadBackground(Renderer& renderer, const std::string& path)
    {
        if (path == m_backgroundPath) return m_background != nullptr;
        m_backgroundPath = path;
        m_background.reset();
        uint32_t w = 0, h = 0;
        std::vector<float> rgb;
        std::string error;
        if (!Assets::LoadHdrFile(path, w, h, rgb, &error)) { m_error = error; return false; }
        m_backgroundNcpLuminance = PolarCapLuminance(rgb.data(), int(w), int(h));
        TextureDescription td;
        td.width = w;
        td.height = h;
        td.format = TextureFormat::RGBA16F;
        td.generateMips = false;
        td.debugName = "Sky Background";
        td.pixels.resize(size_t(w) * h * 8);
        uint16_t* out = reinterpret_cast<uint16_t*>(td.pixels.data());
        for (size_t i = 0; i < size_t(w) * h; ++i)
        {
            out[i * 4 + 0] = FloatToHalf(rgb[i * 3 + 0]);
            out[i * 4 + 1] = FloatToHalf(rgb[i * 3 + 1]);
            out[i * 4 + 2] = FloatToHalf(rgb[i * 3 + 2]);
            out[i * 4 + 3] = FloatToHalf(1.0f);
        }
        m_background = renderer.CreateTexture(td);
        return m_background != nullptr && m_backgroundNcpLuminance > 0.0;
    }

    void StarField::Draw(Renderer& renderer, const StarSettings& s)
    {
        if (!s.enabled || !m_material) return;

        // Sütun ana 4×4: VP · R (R: ekvator → yerel, satır ana 3×3).
        double r[9];
        CelestialToLocal(s.poleRaDeg, s.poleDecDeg, s.latitudeDeg, s.localAngleDeg, r);
        float rot[16] = { 0 };
        for (int col = 0; col < 3; ++col)
            for (int row = 0; row < 3; ++row) rot[col * 4 + row] = static_cast<float>(r[row * 3 + col]);
        rot[15] = 1.0f;
        float m[16];
        for (int c = 0; c < 4; ++c)
            for (int row = 0; row < 4; ++row)
            {
                float sum = 0.0f;
                for (int k = 0; k < 4; ++k) sum += s.viewProjection[k * 4 + row] * rot[c * 4 + k];
                m[c * 4 + row] = sum;
            }
        // E₀ = E_güneş · 10^(0,4 · m_güneş): m = 0 yıldızının aydınlanması, sahnenin ışık biriminde.
        const double e0 = static_cast<double>(s.sunIrradiance) * std::pow(10.0, 0.4 * SunApparentMagnitude) * std::pow(2.0, static_cast<double>(s.exposureEV));

        // Arka plan: L = E₀ · 10^(−0,4 μ) / Ω_″² (kuzey gök kutbunda), doku ışıklılığı ona göre ölçeklenir.
        if (!s.backgroundPath.empty() && m_backgroundMaterial && m_cube && LoadBackground(renderer, s.backgroundPath))
        {
            const double ncp = e0 * std::pow(10.0, -0.4 * s.backgroundNcpMag) / ArcsecSquared;
            DrawCommand command;
            command.mesh = m_cube;
            command.material = m_backgroundMaterial;
            std::memcpy(command.constants.data.data(), m, sizeof(m));
            command.constants.data[16] = static_cast<float>(ncp / m_backgroundNcpLuminance);
            command.constants.data[17] = s.preExposed ? 1.0f : 0.0f;
            command.textures[0] = m_background;
            command.state = { DepthMode::Disabled, BlendMode::Additive, false, CullMode::None };
            renderer.Submit(std::move(command));
        }

        if (!s.catalogPath.empty() && Load(renderer, s.catalogPath, s.epochJd))
        {
            // Yıldız: L_piksel = E₀ · 10^(−0,4 m) · w(r) / Ω_piksel, w normalize PSF (Σ w ≈ 1).
            const double scale = e0 / std::max(1e-12, static_cast<double>(s.pixelSolidAngle));
            const float sigma = std::max(0.3f, s.psfSigmaPx);
            DrawCommand command;
            command.mesh = m_mesh;
            command.material = m_material;
            std::memcpy(command.constants.data.data(), m, sizeof(m));
            command.constants.data[16] = static_cast<float>(scale);
            command.constants.data[17] = s.preExposed ? 1.0f : 0.0f;
            command.constants.data[20] = 2.0f / std::max(1.0f, s.viewportWidth);
            command.constants.data[21] = 2.0f / std::max(1.0f, s.viewportHeight);
            command.constants.data[22] = sigma;
            command.constants.data[23] = float(PsfRadiusSigmas) * sigma;
            command.state = { DepthMode::Disabled, BlendMode::Additive, false, CullMode::None };
            renderer.Submit(std::move(command));
        }
        renderer.Flush();
    }
}
