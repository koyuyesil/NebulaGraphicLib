#pragma once

// Viewer'ın tek "efekt" shader'ı. Tüm parametreler DrawConstants (16 x vec4) içinden okunur.
//
// Sabit düzeni (vec4 indeksleri) — ViewerConstants (Example.cpp) ile birebir aynı olmalı:
//   0..3  : MVP matrisi (column-major)
//   4..7  : Model matrisi
//   8     : Renk A (rgba)
//   9     : Renk B (gradyan bitişi)
//   10    : x = renk modu, y = zaman (sn), z = parlaklık, w = opaklık
//   11    : x = derinlik sisi açık, y = sis başlangıcı, z = sis bitişi, w = uzakta kalan görünürlük
//   12    : rgb = sis/arka plan rengi
//   13    : x = tarama darbesi açık, y = hız, z = bant genişliği, w = şiddet
//   14    : x = yerel minY, y = yerel maxY, z = düz gölgeleme (1/0), w = nokta boyutu (OpenGL)
//   15    : xyz = kamera konumu, w = hologram tarama çizgisi şiddeti
//
// Renk modları: 0 Düz, 1 Yükseklik gradyanı, 2 Derinlik gradyanı, 3 Gökkuşağı (animasyonlu), 4 Konum (RGB)

#include "../../Engine/Graphics/RenderCore/Resources.h"

namespace NebulaApp
{
    inline Nebula::ShaderDescription CreateViewerShaderGLSL()
    {
        static const char* vertex = R"glsl(#version 330 core
layout(location = 0) in vec3 a_Position;
uniform vec4 u_Data[16];
out vec3 v_World;
out vec3 v_Local;
out float v_ViewDepth;
void main()
{
    mat4 mvp   = mat4(u_Data[0], u_Data[1], u_Data[2], u_Data[3]);
    mat4 model = mat4(u_Data[4], u_Data[5], u_Data[6], u_Data[7]);
    vec4 p = vec4(a_Position, 1.0);
    v_Local = a_Position;
    v_World = (model * p).xyz;
    gl_Position = mvp * p;
    v_ViewDepth = gl_Position.w;
    gl_PointSize = max(u_Data[14].w, 1.0);
}
)glsl";

        static const char* fragment = R"glsl(#version 330 core
in vec3 v_World;
in vec3 v_Local;
in float v_ViewDepth;
uniform vec4 u_Data[16];
out vec4 FragColor;

vec3 Hsv2Rgb(vec3 c)
{
    vec3 p = abs(fract(c.xxx + vec3(0.0, 2.0 / 3.0, 1.0 / 3.0)) * 6.0 - 3.0);
    return c.z * mix(vec3(1.0), clamp(p - 1.0, 0.0, 1.0), c.y);
}

void main()
{
    vec4 colA  = u_Data[8];
    vec4 colB  = u_Data[9];
    vec4 p10   = u_Data[10];
    vec4 fog   = u_Data[11];
    vec3 bg    = u_Data[12].rgb;
    vec4 pulse = u_Data[13];
    vec4 p14   = u_Data[14];
    vec4 p15   = u_Data[15];

    int   mode = int(p10.x + 0.5);
    float time = p10.y;
    float h    = clamp((v_Local.y - p14.x) / max(p14.y - p14.x, 1e-4), 0.0, 1.0);
    float fogT = clamp((v_ViewDepth - fog.y) / max(fog.z - fog.y, 1e-4), 0.0, 1.0);

    vec3 col = colA.rgb;
    if (mode == 1)      col = mix(colA.rgb, colB.rgb, h);
    else if (mode == 2) col = mix(colA.rgb, colB.rgb, fogT);
    else if (mode == 3) col = Hsv2Rgb(vec3(fract(h * 0.75 + time * 0.12), 0.8, 1.0));
    else if (mode == 4) col = clamp(abs(normalize(v_Local + vec3(1e-5))) * 1.1, 0.0, 1.0);

    if (p14.z > 0.5)
    {
        vec3 n = normalize(cross(dFdx(v_World), dFdy(v_World)));
        vec3 l = normalize(p15.xyz - v_World);
        float diff = abs(dot(n, l));
        float rim = pow(1.0 - diff, 3.0);
        col = col * (0.22 + 0.78 * diff) + colB.rgb * rim * 0.35;
    }

    if (pulse.x > 0.5)
    {
        float band = fract(h - time * pulse.y);
        float d = min(band, 1.0 - band);
        float g = 1.0 - smoothstep(0.0, max(pulse.z, 1e-3), d);
        col += (col + vec3(0.25)) * g * pulse.w;
    }

    if (p15.w > 0.0)
    {
        float scan = 0.5 + 0.5 * sin(gl_FragCoord.y * 1.6 - time * 8.0);
        float flicker = 0.94 + 0.06 * sin(time * 37.0);
        col *= mix(1.0, (0.55 + 0.45 * scan) * flicker, p15.w);
    }

    col *= p10.z;
    if (fog.x > 0.5)
    {
        float vis = mix(1.0, fog.w, fogT);
        col = mix(bg, col, vis);
    }
    FragColor = vec4(col, colA.a * p10.w);
}
)glsl";

        return { Nebula::ShaderLanguage::GLSL, vertex, fragment, "Viewer Effect Shader (GLSL)" };
    }

    inline Nebula::ShaderDescription CreateViewerShaderHLSL()
    {
        // VS ve PS ayrı derlendiği için ortak bildirimler iki kaynağın başına da eklenir.
        static const std::string common = R"hlsl(
cbuffer DrawData : register(b0) { float4 d[16]; };
struct VSInput  { float3 Position : POSITION; };
struct VSOutput
{
    float4 Position  : SV_POSITION;
    float3 World     : TEXCOORD0;
    float3 Local     : TEXCOORD1;
    float  ViewDepth : TEXCOORD2;
};
)hlsl";

        static const std::string vertex = common + R"hlsl(
VSOutput VSMain(VSInput input)
{
    // Matrisler column-major gönderiliyor; float4x4(c0..c3) satırlara yerleştirir (transpoz),
    // bu yüzden mul(v, M^T) == M * v.
    float4x4 mvp   = float4x4(d[0], d[1], d[2], d[3]);
    float4x4 model = float4x4(d[4], d[5], d[6], d[7]);
    float4 p = float4(input.Position, 1.0f);
    VSOutput o;
    o.Position = mul(p, mvp);
    o.ViewDepth = o.Position.w;
    o.Position.z = o.Position.z * 0.5f + o.Position.w * 0.5f; // GL [-1,1] -> D3D [0,1]
    o.World = mul(p, model).xyz;
    o.Local = input.Position;
    return o;
}
)hlsl";

        static const std::string pixel = common + R"hlsl(
float3 Hsv2Rgb(float3 c)
{
    float3 p = abs(frac(c.xxx + float3(0.0f, 2.0f / 3.0f, 1.0f / 3.0f)) * 6.0f - 3.0f);
    return c.z * lerp(float3(1, 1, 1), saturate(p - 1.0f), c.y);
}

float4 PSMain(VSOutput i) : SV_TARGET
{
    float4 colA  = d[8];
    float4 colB  = d[9];
    float4 p10   = d[10];
    float4 fog   = d[11];
    float3 bg    = d[12].rgb;
    float4 pulse = d[13];
    float4 p14   = d[14];
    float4 p15   = d[15];

    int   mode = (int)(p10.x + 0.5f);
    float time = p10.y;
    float h    = saturate((i.Local.y - p14.x) / max(p14.y - p14.x, 1e-4f));
    float fogT = saturate((i.ViewDepth - fog.y) / max(fog.z - fog.y, 1e-4f));

    float3 col = colA.rgb;
    if (mode == 1)      col = lerp(colA.rgb, colB.rgb, h);
    else if (mode == 2) col = lerp(colA.rgb, colB.rgb, fogT);
    else if (mode == 3) col = Hsv2Rgb(float3(frac(h * 0.75f + time * 0.12f), 0.8f, 1.0f));
    else if (mode == 4) col = saturate(abs(normalize(i.Local + 1e-5f)) * 1.1f);

    if (p14.z > 0.5f)
    {
        float3 n = normalize(cross(ddx(i.World), ddy(i.World)));
        float3 l = normalize(p15.xyz - i.World);
        float diff = abs(dot(n, l));
        float rim = pow(1.0f - diff, 3.0f);
        col = col * (0.22f + 0.78f * diff) + colB.rgb * rim * 0.35f;
    }

    if (pulse.x > 0.5f)
    {
        float band = frac(h - time * pulse.y);
        float dd = min(band, 1.0f - band);
        float g = 1.0f - smoothstep(0.0f, max(pulse.z, 1e-3f), dd);
        col += (col + 0.25f) * g * pulse.w;
    }

    if (p15.w > 0.0f)
    {
        float scan = 0.5f + 0.5f * sin(i.Position.y * 1.6f - time * 8.0f);
        float flicker = 0.94f + 0.06f * sin(time * 37.0f);
        col *= lerp(1.0f, (0.55f + 0.45f * scan) * flicker, p15.w);
    }

    col *= p10.z;
    if (fog.x > 0.5f)
    {
        float vis = lerp(1.0f, fog.w, fogT);
        col = lerp(bg, col, vis);
    }
    return float4(col, colA.a * p10.w);
}
)hlsl";

        return { Nebula::ShaderLanguage::HLSL, vertex, pixel, "Viewer Effect Shader (HLSL)" };
    }
}
