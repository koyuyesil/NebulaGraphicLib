#include "StarField.h"

#include <algorithm>
#include <cmath>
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

        const char* StarVertexHLSL = R"hlsl(
cbuffer DrawData : register(b0) { float4 d[16]; };
struct VSInput { float3 Position : POSITION; float3 Color : COLOR; };
struct VSOutput { float4 Position : SV_POSITION; float3 Color : COLOR; };
VSOutput VSMain(VSInput input)
{
    // Sütun ana: float4x4(c0..c3) devrik yerleşir, mul(v, M) == M · v. Konum birim yön (sonsuz uzaklık).
    float4x4 m = float4x4(d[0], d[1], d[2], d[3]);
    VSOutput o;
    o.Position = mul(float4(input.Position, 1.0f), m);
    o.Position.z = o.Position.w * 0.5f; // derinlik kullanılmaz; kırpma aralığının içinde kalsın
    o.Color = input.Color * d[4].x;
    return o;
}
)hlsl";
        const char* StarPixelHLSL = R"hlsl(
struct VSOutput { float4 Position : SV_POSITION; float3 Color : COLOR; };
float4 PSMain(VSOutput input) : SV_TARGET { return float4(input.Color, 1.0f); }
)hlsl";
        const char* StarVertexGLSL = R"glsl(#version 330 core
layout(location = 0) in vec3 a_Position;
layout(location = 1) in vec3 a_Color;
uniform vec4 u_Data[16];
out vec3 v_Color;
void main()
{
    mat4 m = mat4(u_Data[0], u_Data[1], u_Data[2], u_Data[3]);
    gl_Position = m * vec4(a_Position, 1.0);
    gl_Position.z = gl_Position.w * 0.5;
    gl_PointSize = 1.0; // nokta kaynak: tek piksel (D3D11 noktaları da tek pikseldir)
    v_Color = a_Color * u_Data[4].x;
}
)glsl";
        const char* StarFragmentGLSL = R"glsl(#version 330 core
in vec3 v_Color;
out vec4 o_Color;
void main() { o_Color = vec4(v_Color, 1.0); }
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
        // Cisim sabit çerçeve (IAU): z = kutup p, x = düğüm Q = ẑ_ekv × p (ekvator ile cisim ekvatorunun kesişimi), y = p × Q.
        const double a = poleRaDeg * Deg, d = poleDecDeg * Deg;
        const double p[3] = { std::cos(d) * std::cos(a), std::cos(d) * std::sin(a), std::sin(d) };
        double q[3] = { -p[1], p[0], 0.0 };
        double ql = std::sqrt(q[0] * q[0] + q[1] * q[1]);
        if (ql < 1e-9) { q[0] = 1.0; q[1] = 0.0; ql = 1.0; } // kutup ekvator kutbunda: düğüm +X (ilkbahar noktası)
        q[0] /= ql; q[1] /= ql;
        const double y[3] = { p[1] * q[2] - p[2] * q[1], p[2] * q[0] - p[0] * q[2], p[0] * q[1] - p[1] * q[0] };
        // Yerel meridyen çerçevesi: düğümden θ kadar döndürülmüş (saat açısı H = θ − λ).
        const double t = localAngleDeg * Deg, ct = std::cos(t), st = std::sin(t);
        double m[3][3];
        for (int k = 0; k < 3; ++k)
        {
            m[0][k] = ct * q[k] + st * y[k];    // meridyen yönü:  cos δ · cos H
            m[1][k] = -st * q[k] + ct * y[k];   //                −cos δ · sin H (doğu bileşeni)
            m[2][k] = p[k];                     //                 sin δ
        }
        // Ufuk sistemi (Meeus §13): doğu = −cos δ sin H, başucu = sin φ sin δ + cos φ cos δ cos H,
        // kuzey = cos φ sin δ − sin φ cos δ cos H. Sahne sağ ellidir (Y yukarı): doğu × başucu = güney, bu yüzden
        // (doğu, başucu, güney) = (+X, +Y, +Z) — kuzey −Z. (doğu, başucu, kuzey) eşlemesi yansıma olurdu (det −1: ayna gök).
        const double f = latitudeDeg * Deg, cf = std::cos(f), sf = std::sin(f);
        for (int k = 0; k < 3; ++k)
        {
            out[0 * 3 + k] = m[1][k];                          // +X doğu
            out[1 * 3 + k] = sf * m[2][k] + cf * m[0][k];      // +Y başucu
            out[2 * 3 + k] = sf * m[0][k] - cf * m[2][k];      // +Z güney (kuzey −Z)
        }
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
            out.push_back(s);
        }
        return true;
    }

    void StarField::Initialize(Renderer& renderer)
    {
        const bool d3d = renderer.GetBackendType() == BackendType::DirectX11;
        ShaderDescription shader = d3d ? ShaderDescription{ ShaderLanguage::HLSL, StarVertexHLSL, StarPixelHLSL, "Star Field (HLSL)" }
                                       : ShaderDescription{ ShaderLanguage::GLSL, StarVertexGLSL, StarFragmentGLSL, "Star Field (GLSL)" };
        shader.inputLayout = { { VertexAttributeSemantic::Position, 0, 0, 3 }, { VertexAttributeSemantic::Color0, 1, 12, 3 } };
        m_material = renderer.CreateMaterial(renderer.CreateShader(shader));
        m_mesh.reset();
        m_loadedPath.clear();
        m_count = 0;
    }

    void StarField::Shutdown()
    {
        m_mesh.reset();
        m_material.reset();
        m_loadedPath.clear();
        m_count = 0;
    }

    bool StarField::Load(Renderer& renderer, const std::string& path)
    {
        if (path == m_loadedPath) return m_mesh != nullptr;
        m_loadedPath = path;
        m_mesh.reset();
        m_count = 0;
        m_error.clear();
        std::ifstream file(std::filesystem::u8path(path), std::ios::binary);
        if (!file) { m_error = "Yıldız kataloğu açılamadı: " + path; return false; }
        std::ostringstream text;
        text << file.rdbuf();
        std::vector<StarRecord> stars;
        if (!ParseCatalog(text.str(), stars, &m_error) || stars.empty()) return false;

        // Köşe: J2000 ekvator birim yönü + renk × göreli akı (m = 0 yıldızına göre, ışıklılık birimi).
        MeshDescription mesh;
        mesh.topology = PrimitiveTopology::Points;
        mesh.vertexStrideBytes = 6 * sizeof(float);
        mesh.layout = { { VertexAttributeSemantic::Position, 0, 0, 3 }, { VertexAttributeSemantic::Color0, 1, 12, 3 } };
        mesh.vertices.reserve(stars.size() * 6);
        for (const StarRecord& s : stars)
        {
            const double ra = s.raDeg * Deg, dec = s.decDeg * Deg;
            float rgb[3];
            BlackbodyRgb(TemperatureFromBV(s.bv), rgb);
            const float flux = static_cast<float>(std::pow(10.0, -0.4 * s.vmag)); // Pogson
            mesh.vertices.insert(mesh.vertices.end(), { static_cast<float>(std::cos(dec) * std::cos(ra)), static_cast<float>(std::cos(dec) * std::sin(ra)),
                static_cast<float>(std::sin(dec)), rgb[0] * flux, rgb[1] * flux, rgb[2] * flux });
            mesh.indices.push_back(static_cast<uint32_t>(mesh.indices.size()));
        }
        m_mesh = renderer.CreateMesh(mesh);
        m_count = stars.size();
        return m_mesh != nullptr;
    }

    void StarField::Draw(Renderer& renderer, const StarSettings& s)
    {
        if (!s.enabled || !m_material || s.catalogPath.empty()) return;
        if (!Load(renderer, s.catalogPath)) return;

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

        // L = E₀ · 10^(−0,4 m) / Ω_piksel · 2^EV;  E₀ = E_güneş · 10^(0,4 · m_güneş).
        const double e0 = static_cast<double>(s.sunIrradiance) * std::pow(10.0, 0.4 * SunApparentMagnitude);
        const double scale = e0 / std::max(1e-12, static_cast<double>(s.pixelSolidAngle)) * std::pow(2.0, static_cast<double>(s.exposureEV));

        DrawCommand command;
        command.mesh = m_mesh;
        command.material = m_material;
        std::memcpy(command.constants.data.data(), m, sizeof(m));
        command.constants.data[16] = static_cast<float>(scale);
        command.state = { DepthMode::Disabled, BlendMode::Additive, false, CullMode::None };
        renderer.Submit(std::move(command));
        renderer.Flush();
    }
}
