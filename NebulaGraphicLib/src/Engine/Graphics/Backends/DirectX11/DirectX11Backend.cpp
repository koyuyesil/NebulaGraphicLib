#include "DirectX11Backend.h"
#include "../../RenderCore/BlockCompression.h"

#ifndef NOMINMAX
#define NOMINMAX // windows.h'nin min/max makroları std::min/std::max ile çakışmasın
#endif

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <thread>
#include <utility>
#include <vector>

#if defined(_WIN32) && defined(NEBULA_ENABLE_D3D11)
#include <d3d11.h>
#include <d3dcompiler.h>
#include <dxgi1_2.h>
#include <wrl/client.h>
#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "D3DCompiler.lib")
#endif

namespace Nebula
{
    namespace
    {
        struct DirectX11MeshResource final : BackendResource
        {
#if defined(_WIN32) && defined(NEBULA_ENABLE_D3D11)
            Microsoft::WRL::ComPtr<ID3D11Buffer> vertexBuffer;
            Microsoft::WRL::ComPtr<ID3D11Buffer> indexBuffer;
#endif
            uint32_t vertexStrideBytes = 0;
            uint32_t indexCount = 0;
        };

        struct DirectX11TextureResource final : BackendResource
        {
#if defined(_WIN32) && defined(NEBULA_ENABLE_D3D11)
            Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
            Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> shaderResourceView;
#endif
        };

        struct DirectX11ShaderResource final : BackendResource
        {
#if defined(_WIN32) && defined(NEBULA_ENABLE_D3D11)
            Microsoft::WRL::ComPtr<ID3D11VertexShader> vertexShader;
            Microsoft::WRL::ComPtr<ID3D11PixelShader> pixelShader;
            Microsoft::WRL::ComPtr<ID3D11InputLayout> inputLayout;
#endif
        };

        struct DirectX11BufferResource final : BackendResource
        {
#if defined(_WIN32) && defined(NEBULA_ENABLE_D3D11)
            Microsoft::WRL::ComPtr<ID3D11Buffer> buffer;
            Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> srv;
            Microsoft::WRL::ComPtr<ID3D11UnorderedAccessView> uav;
#endif
        };

        struct DirectX11ComputeShaderResource final : BackendResource
        {
#if defined(_WIN32) && defined(NEBULA_ENABLE_D3D11)
            Microsoft::WRL::ComPtr<ID3D11ComputeShader> shader;
#endif
        };

        struct DirectX11RenderTargetResource final : BackendResource
        {
#if defined(_WIN32) && defined(NEBULA_ENABLE_D3D11)
            Microsoft::WRL::ComPtr<ID3D11Texture2D> color;
            Microsoft::WRL::ComPtr<ID3D11RenderTargetView> rtv;
            Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> srv; // yalnızca tek örnekli hedeflerde
            Microsoft::WRL::ComPtr<ID3D11Texture2D> depth;
            Microsoft::WRL::ComPtr<ID3D11DepthStencilView> dsv;
            Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> depthSrv; // yalnız Depth32F hedefte (gölge haritası)
            DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
#endif
            uint32_t width = 0;
            uint32_t height = 0;
        };
    }

#if defined(_WIN32) && defined(NEBULA_ENABLE_D3D11)
    namespace
    {
        void ThrowIfFailed(HRESULT result, const char* operation)
        {
            if (FAILED(result))
            {
                throw std::runtime_error(operation);
            }
        }

        constexpr DXGI_FORMAT BackBufferFormat = DXGI_FORMAT_R8G8B8A8_UNORM;
        constexpr DXGI_FORMAT DepthFormat = DXGI_FORMAT_D24_UNORM_S8_UINT;

        DXGI_FORMAT ToDxgiFormat(TextureFormat format)
        {
            switch (format)
            {
            case TextureFormat::RGBA16F: return DXGI_FORMAT_R16G16B16A16_FLOAT;
            case TextureFormat::RGBA32F: return DXGI_FORMAT_R32G32B32A32_FLOAT;
            case TextureFormat::R8: return DXGI_FORMAT_R8_UNORM;
            case TextureFormat::RGBA8_SRGB: return DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
            case TextureFormat::BC7_SRGB: return DXGI_FORMAT_BC7_UNORM_SRGB;
            case TextureFormat::Depth32F: return DXGI_FORMAT_R32_TYPELESS;
            case TextureFormat::RGBA8:
            default: return DXGI_FORMAT_R8G8B8A8_UNORM;
            }
        }

        Microsoft::WRL::ComPtr<ID3D11Device> g_device;
        // Eşzamansız okumalar: bilet -> staging buffer.
        struct PendingReadback { Microsoft::WRL::ComPtr<ID3D11Buffer> staging; uint32_t size = 0; };
        std::unordered_map<uint32_t, PendingReadback> g_readbacks;
        uint32_t g_nextReadbackTicket = 1;
        Microsoft::WRL::ComPtr<ID3D11DeviceContext> g_context;
        Microsoft::WRL::ComPtr<IDXGISwapChain> g_swapChain;
        Microsoft::WRL::ComPtr<ID3D11RenderTargetView> g_backBufferView;
        Microsoft::WRL::ComPtr<ID3D11Texture2D> g_depthTexture;
        Microsoft::WRL::ComPtr<ID3D11DepthStencilView> g_depthView;
        Microsoft::WRL::ComPtr<ID3D11Buffer> g_constantBuffer;
        Microsoft::WRL::ComPtr<ID3D11Buffer> g_frameConstantBuffer;   // b1: kare sabitleri (kamera, ışıklar)
        Microsoft::WRL::ComPtr<ID3D11SamplerState> g_linearClampSampler; // s0: post-process
        Microsoft::WRL::ComPtr<ID3D11SamplerState> g_materialSampler;    // s1: malzeme dokuları (sarmalı, yönsüz 16×)
        Microsoft::WRL::ComPtr<ID3D11SamplerState> g_shadowSampler;      // s2: gölge karşılaştırması (donanım 2×2 PCF)
        Microsoft::WRL::ComPtr<ID3D11SamplerState> g_materialClampSampler; // s3: malzeme, kenara sıkıştırma (öbek başına dokular)
        std::shared_ptr<RenderTarget> g_frameShadowMap;                   // t8
        std::shared_ptr<Texture> g_frameAtmosphere;                       // t9
        std::shared_ptr<RenderTarget> g_frameExposure;                    // t10
        std::shared_ptr<Texture> g_frameClouds;                           // t11
        std::shared_ptr<RenderTarget> g_frameCloudLayer;                  // t15
        std::shared_ptr<RenderTarget> g_frameAerial;                      // t16
        std::shared_ptr<RenderTarget> g_frameEnvironment;                 // t12
        std::shared_ptr<RenderTarget> g_frameEnvironmentSpecular;         // t13

        // [aa][depthBias][cull]
        Microsoft::WRL::ComPtr<ID3D11RasterizerState> g_rasterizerStates[2][2][3];
        // DepthMode sırasıyla: TestWrite, TestOnly, Disabled, Occluded
        Microsoft::WRL::ComPtr<ID3D11DepthStencilState> g_depthStates[2][4];   // [örtülü işareti yazar][DepthMode]
        Microsoft::WRL::ComPtr<ID3D11DepthStencilState> g_uncoveredState;       // derinlik yok, yalnız işaretsiz örnekler
        // BlendMode sırasıyla: Opaque, Alpha, Additive, Multiply, Premultiplied, DualSource
        Microsoft::WRL::ComPtr<ID3D11BlendState> g_blendStates[6];

        // Aktif render pass'in hedefi (ImGui gibi katmanlar durumu değiştirse de geri yüklenebilsin diye).
        ID3D11RenderTargetView* g_currentRtv = nullptr;
        ID3D11DepthStencilView* g_currentDsv = nullptr;
        D3D11_VIEWPORT g_currentViewport{};

        void CreatePipelineStates()
        {
            for (int aa = 0; aa < 2; ++aa)
            {
                for (int bias = 0; bias < 2; ++bias)
                for (int cull = 0; cull < 3; ++cull)
                {
                    D3D11_RASTERIZER_DESC rs{};
                    rs.FillMode = D3D11_FILL_SOLID;
                    rs.CullMode = cull == 0 ? D3D11_CULL_NONE : (cull == 1 ? D3D11_CULL_BACK : D3D11_CULL_FRONT);
                    // Kırpma uzayı OpenGL kuralıyla aynı (yalnız z yeniden eşlenir): ekranda CCW ön yüzdür.
                    rs.FrontCounterClockwise = TRUE;
                    rs.DepthClipEnable = TRUE;
                    // MSAA hedefte MultisampleEnable=TRUE: çizgiler dörtgen olarak örneklenir ve yumuşar.
                    rs.MultisampleEnable = aa ? TRUE : FALSE;
                    rs.AntialiasedLineEnable = FALSE;
                    if (bias)
                    {
                        rs.DepthBias = 2000;
                        rs.SlopeScaledDepthBias = 1.5f;
                        rs.DepthBiasClamp = 0.0f;
                    }
                    ThrowIfFailed(g_device->CreateRasterizerState(&rs, &g_rasterizerStates[aa][bias][cull]),
                        "ID3D11Device::CreateRasterizerState failed.");
                }
            }

            const struct { BOOL depthEnable; D3D11_DEPTH_WRITE_MASK writeMask; D3D11_COMPARISON_FUNC func; } depthModes[4] = {
                { TRUE, D3D11_DEPTH_WRITE_MASK_ALL, D3D11_COMPARISON_LESS_EQUAL },
                { TRUE, D3D11_DEPTH_WRITE_MASK_ZERO, D3D11_COMPARISON_LESS_EQUAL },
                { FALSE, D3D11_DEPTH_WRITE_MASK_ZERO, D3D11_COMPARISON_LESS_EQUAL },
                { TRUE, D3D11_DEPTH_WRITE_MASK_ZERO, D3D11_COMPARISON_GREATER },
            };
            for (int mark = 0; mark < 2; ++mark)
            for (int i = 0; i < 4; ++i)
            {
                D3D11_DEPTH_STENCIL_DESC ds{};
                ds.DepthEnable = depthModes[i].depthEnable;
                ds.DepthWriteMask = depthModes[i].writeMask;
                ds.DepthFunc = depthModes[i].func;
                if (mark)   // başvuru değeri 1 (OMSetDepthStencilState)
                {
                    ds.StencilEnable = TRUE;
                    ds.StencilReadMask = 0xFF;
                    ds.StencilWriteMask = 0xFF;
                    ds.FrontFace = { D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_REPLACE, D3D11_COMPARISON_ALWAYS };
                    ds.BackFace = ds.FrontFace;
                }
                ThrowIfFailed(g_device->CreateDepthStencilState(&ds, &g_depthStates[mark][i]),
                    "ID3D11Device::CreateDepthStencilState failed.");
            }
            {
                D3D11_DEPTH_STENCIL_DESC ds{};
                ds.DepthEnable = FALSE;
                ds.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
                ds.DepthFunc = D3D11_COMPARISON_ALWAYS;
                ds.StencilEnable = TRUE;
                ds.StencilReadMask = 0xFF;
                ds.StencilWriteMask = 0;
                ds.FrontFace = { D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_KEEP, D3D11_STENCIL_OP_KEEP, D3D11_COMPARISON_EQUAL };
                ds.BackFace = ds.FrontFace;
                ThrowIfFailed(g_device->CreateDepthStencilState(&ds, &g_uncoveredState), "ID3D11Device::CreateDepthStencilState failed.");
            }

            for (int i = 0; i < 6; ++i)
            {
                D3D11_BLEND_DESC bd{};
                auto& rt = bd.RenderTarget[0];
                rt.RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
                rt.BlendEnable = i == 0 ? FALSE : TRUE;
                rt.BlendOp = D3D11_BLEND_OP_ADD;
                rt.BlendOpAlpha = D3D11_BLEND_OP_ADD;
                rt.SrcBlendAlpha = D3D11_BLEND_ONE;
                rt.DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
                rt.SrcBlend = D3D11_BLEND_SRC_ALPHA;
                rt.DestBlend = i == 1 ? D3D11_BLEND_INV_SRC_ALPHA : D3D11_BLEND_ONE;
                if (i == 3)
                {
                    rt.SrcBlend = D3D11_BLEND_ZERO;
                    rt.DestBlend = D3D11_BLEND_SRC_COLOR;
                    rt.SrcBlendAlpha = D3D11_BLEND_ZERO;
                    rt.DestBlendAlpha = D3D11_BLEND_ONE;
                }
                if (i == 4)
                {
                    rt.SrcBlend = D3D11_BLEND_ONE;
                    rt.DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
                }
                if (i == 5)
                {
                    rt.SrcBlend = D3D11_BLEND_ONE;
                    rt.DestBlend = D3D11_BLEND_SRC1_COLOR;
                    rt.DestBlendAlpha = D3D11_BLEND_ZERO;
                }
                ThrowIfFailed(g_device->CreateBlendState(&bd, &g_blendStates[i]),
                    "ID3D11Device::CreateBlendState failed.");
            }

            D3D11_BUFFER_DESC cb{};
            cb.ByteWidth = static_cast<UINT>(sizeof(DrawConstants::data));
            cb.Usage = D3D11_USAGE_DYNAMIC;
            cb.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
            cb.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
            ThrowIfFailed(g_device->CreateBuffer(&cb, nullptr, &g_constantBuffer),
                "ID3D11Device::CreateBuffer failed for constant buffer.");

            D3D11_SAMPLER_DESC sd{};
            sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
            sd.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
            sd.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
            sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
            sd.ComparisonFunc = D3D11_COMPARISON_NEVER;
            sd.MaxLOD = D3D11_FLOAT32_MAX;
            ThrowIfFailed(g_device->CreateSamplerState(&sd, &g_linearClampSampler), "CreateSamplerState failed.");

            D3D11_SAMPLER_DESC md{};
            md.Filter = D3D11_FILTER_ANISOTROPIC;
            md.MaxAnisotropy = 16;
            md.AddressU = md.AddressV = md.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
            md.ComparisonFunc = D3D11_COMPARISON_NEVER;
            md.MaxLOD = D3D11_FLOAT32_MAX;
            ThrowIfFailed(g_device->CreateSamplerState(&md, &g_materialSampler), "CreateSamplerState failed (material).");
            md.AddressU = md.AddressV = md.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
            ThrowIfFailed(g_device->CreateSamplerState(&md, &g_materialClampSampler), "CreateSamplerState failed (material clamp).");

            D3D11_SAMPLER_DESC sh{};
            sh.Filter = D3D11_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT;
            sh.AddressU = sh.AddressV = sh.AddressW = D3D11_TEXTURE_ADDRESS_BORDER;
            sh.BorderColor[0] = sh.BorderColor[1] = sh.BorderColor[2] = sh.BorderColor[3] = 1.0f; // harita dışı: ışıkta
            sh.ComparisonFunc = D3D11_COMPARISON_LESS_EQUAL;
            sh.MaxLOD = 0.0f;
            ThrowIfFailed(g_device->CreateSamplerState(&sh, &g_shadowSampler), "CreateSamplerState failed (shadow).");

            D3D11_BUFFER_DESC fb{};
            fb.ByteWidth = static_cast<UINT>(sizeof(FrameConstants::data));
            fb.Usage = D3D11_USAGE_DYNAMIC;
            fb.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
            fb.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
            ThrowIfFailed(g_device->CreateBuffer(&fb, nullptr, &g_frameConstantBuffer), "CreateBuffer failed for frame constants.");
        }

        void UploadConstants(const DrawConstants& constants)
        {
            D3D11_MAPPED_SUBRESOURCE mapped{};
            if (SUCCEEDED(g_context->Map(g_constantBuffer.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)))
            {
                std::memcpy(mapped.pData, constants.data.data(), sizeof(constants.data));
                g_context->Unmap(g_constantBuffer.Get(), 0);
            }
        }

        // Piksel shader'ın tüm doku yuvaları (malzeme t0..t5, gölge t8, atmosfer t9) çözülür: bir doku aynı anda okunup yazılamaz.
        void UnbindShaderResources()
        {
            ID3D11ShaderResourceView* nullViews[AerialSlot + 1] = {};
            g_context->PSSetShaderResources(0, AerialSlot + 1, nullViews);
        }

        void BindCurrentTarget()
        {
            g_context->OMSetRenderTargets(g_currentRtv ? 1 : 0, g_currentRtv ? &g_currentRtv : nullptr, g_currentDsv);
            g_context->RSSetViewports(1, &g_currentViewport);
        }

        D3D11_VIEWPORT MakeViewport(uint32_t width, uint32_t height)
        {
            D3D11_VIEWPORT viewport{};
            viewport.Width = static_cast<FLOAT>(width);
            viewport.Height = static_cast<FLOAT>(height);
            viewport.MinDepth = 0.0f;
            viewport.MaxDepth = 1.0f;
            return viewport;
        }

        std::string BlobText(ID3DBlob* blob)
        {
            if (!blob) return {};
            return std::string(static_cast<const char*>(blob->GetBufferPointer()), blob->GetBufferSize());
        }
    }
#endif

    BackendType DirectX11Backend::GetType() const
    {
        return BackendType::DirectX11;
    }

    void DirectX11Backend::Initialize(const BackendInitInfo& initInfo)
    {
        m_antialiasingEnabled = initInfo.antialiasingEnabled;
        m_vsyncEnabled = initInfo.vsyncEnabled;
#if defined(_WIN32) && defined(NEBULA_ENABLE_D3D11)
        if (!initInfo.nativeWindow)
        {
            throw std::invalid_argument("DirectX11Backend requires a valid HWND in BackendInitInfo::nativeWindow.");
        }

        const UINT deviceFlags = initInfo.enableDebugLayer ? D3D11_CREATE_DEVICE_DEBUG : 0;
        const D3D_FEATURE_LEVEL levels[] = { D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0 };
        HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, deviceFlags, levels, 2,
            D3D11_SDK_VERSION, &g_device, nullptr, &g_context);
        if (hr == E_INVALIDARG) // 11.1'i tanımayan eski çalışma zamanları
        {
            hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, deviceFlags, levels + 1, 1,
                D3D11_SDK_VERSION, &g_device, nullptr, &g_context);
        }
        ThrowIfFailed(hr, "D3D11CreateDevice failed (feature level 11_0 gerekli).");

        // fp64 compute: isteğe bağlı donanım özelliği (D3D11_FEATURE_DATA_DOUBLES).
        {
            D3D11_FEATURE_DATA_DOUBLES doubles{};
            m_supportsDoubles = SUCCEEDED(g_device->CheckFeatureSupport(D3D11_FEATURE_DOUBLES, &doubles, sizeof(doubles))) &&
                doubles.DoublePrecisionFloatShaderOps;
        }

        // HDR (RGBA16F) render target'ları ve derinlik için ortak desteklenen en yüksek MSAA seviyesi.
        m_maxSampleCount = 1;
        for (UINT count : { 8u, 4u, 2u })
        {
            UINT colorQuality = 0, depthQuality = 0;
            if (SUCCEEDED(g_device->CheckMultisampleQualityLevels(DXGI_FORMAT_R16G16B16A16_FLOAT, count, &colorQuality)) && colorQuality > 0 &&
                SUCCEEDED(g_device->CheckMultisampleQualityLevels(DepthFormat, count, &depthQuality)) && depthQuality > 0)
            {
                m_maxSampleCount = count;
                break;
            }
        }

        Microsoft::WRL::ComPtr<IDXGIDevice> dxgiDevice;
        Microsoft::WRL::ComPtr<IDXGIAdapter> adapter;
        Microsoft::WRL::ComPtr<IDXGIFactory2> factory;
        ThrowIfFailed(g_device.As(&dxgiDevice), "QueryInterface IDXGIDevice failed.");
        ThrowIfFailed(dxgiDevice->GetAdapter(&adapter), "IDXGIDevice::GetAdapter failed.");
        ThrowIfFailed(adapter->GetParent(__uuidof(IDXGIFactory2), reinterpret_cast<void**>(factory.GetAddressOf())),
            "IDXGIAdapter::GetParent(IDXGIFactory2) failed.");

        {
            DXGI_ADAPTER_DESC adapterDesc{};
            adapter->GetDesc(&adapterDesc);
            const int length = WideCharToMultiByte(CP_UTF8, 0, adapterDesc.Description, -1, nullptr, 0, nullptr, nullptr);
            std::string name(static_cast<size_t>(std::max(length, 1)) - 1, '\0');
            WideCharToMultiByte(CP_UTF8, 0, adapterDesc.Description, -1, name.data(), length, nullptr, nullptr);
            const D3D_FEATURE_LEVEL level = g_device->GetFeatureLevel();
            m_deviceDescription = name + " | D3D11 FL " + (level >= D3D_FEATURE_LEVEL_11_1 ? "11_1" : "11_0");
        }

        // Flip modeli swap chain (Windows 10+ önerilen yol). Sahne MSAA'lı ekran dışı hedefte çizildiği için
        // back buffer'ın kendisi tek örneklidir.
        DXGI_SWAP_CHAIN_DESC1 sd{};
        sd.Width = initInfo.width;
        sd.Height = initInfo.height;
        sd.Format = BackBufferFormat;
        sd.SampleDesc.Count = 1;
        sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        sd.BufferCount = 2;
        sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        sd.Scaling = DXGI_SCALING_STRETCH;
        sd.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
        Microsoft::WRL::ComPtr<IDXGISwapChain1> swapChain1;
        const HWND hwnd = static_cast<HWND>(initInfo.nativeWindow);
        ThrowIfFailed(factory->CreateSwapChainForHwnd(g_device.Get(), hwnd, &sd, nullptr, nullptr, &swapChain1),
            "IDXGIFactory2::CreateSwapChainForHwnd failed.");
        ThrowIfFailed(swapChain1.As(&g_swapChain), "QueryInterface IDXGISwapChain failed.");
        factory->MakeWindowAssociation(hwnd, DXGI_MWA_NO_ALT_ENTER);

        CreatePipelineStates();
        CreateSizeDependentResources(initInfo.width, initInfo.height);
#else
        (void)initInfo;
#endif
        m_initialized = true;
    }

    void DirectX11Backend::CreateSizeDependentResources(uint32_t width, uint32_t height)
    {
        m_backBufferWidth = width;
        m_backBufferHeight = height;
#if defined(_WIN32) && defined(NEBULA_ENABLE_D3D11)
        Microsoft::WRL::ComPtr<ID3D11Texture2D> backBuffer;
        ThrowIfFailed(g_swapChain->GetBuffer(0, __uuidof(ID3D11Texture2D), reinterpret_cast<void**>(backBuffer.GetAddressOf())),
            "IDXGISwapChain::GetBuffer failed.");
        ThrowIfFailed(g_device->CreateRenderTargetView(backBuffer.Get(), nullptr, &g_backBufferView),
            "ID3D11Device::CreateRenderTargetView failed.");

        D3D11_TEXTURE2D_DESC dd{};
        dd.Width = width;
        dd.Height = height;
        dd.MipLevels = 1;
        dd.ArraySize = 1;
        dd.Format = DepthFormat;
        dd.SampleDesc.Count = 1;
        dd.Usage = D3D11_USAGE_DEFAULT;
        dd.BindFlags = D3D11_BIND_DEPTH_STENCIL;
        ThrowIfFailed(g_device->CreateTexture2D(&dd, nullptr, &g_depthTexture), "CreateTexture2D failed for depth buffer.");
        ThrowIfFailed(g_device->CreateDepthStencilView(g_depthTexture.Get(), nullptr, &g_depthView),
            "CreateDepthStencilView failed.");
#else
        (void)width;
        (void)height;
#endif
    }

    void DirectX11Backend::ReleaseSizeDependentResources()
    {
#if defined(_WIN32) && defined(NEBULA_ENABLE_D3D11)
        if (g_context)
        {
            g_context->OMSetRenderTargets(0, nullptr, nullptr);
            UnbindShaderResources();
        }
        g_currentRtv = nullptr;
        g_currentDsv = nullptr;
        g_backBufferView.Reset();
        g_depthView.Reset();
        g_depthTexture.Reset();
#endif
    }

    void DirectX11Backend::Resize(uint32_t width, uint32_t height)
    {
#if defined(_WIN32) && defined(NEBULA_ENABLE_D3D11)
        if (!g_swapChain || width == 0 || height == 0)
        {
            return;
        }
        ReleaseSizeDependentResources();
        g_context->Flush();
        ThrowIfFailed(g_swapChain->ResizeBuffers(0, width, height, DXGI_FORMAT_UNKNOWN, 0), "IDXGISwapChain::ResizeBuffers failed.");
        CreateSizeDependentResources(width, height);
#else
        (void)width;
        (void)height;
#endif
    }

    void DirectX11Backend::BeginFrame(float clearR, float clearG, float clearB, float clearA)
    {
        const float clearColor[] = { clearR, clearG, clearB, clearA };
        BeginRenderPass(nullptr, clearColor, true);
    }

    uint32_t DirectX11Backend::GetMaxSampleCount() const
    {
        return m_maxSampleCount;
    }

    std::shared_ptr<RenderTarget> DirectX11Backend::CreateRenderTarget(const RenderTargetDescription& description)
    {
        auto resource = std::make_shared<DirectX11RenderTargetResource>();
        resource->width = description.width;
        resource->height = description.height;
#if defined(_WIN32) && defined(NEBULA_ENABLE_D3D11)
        const UINT samples = std::max(1u, std::min(description.sampleCount, m_maxSampleCount));
        resource->format = ToDxgiFormat(description.format);

        if (IsDepthFormat(description.format))
        {
            // Yalnız derinlik: R32 tipsiz doku, yazarken D32_FLOAT (DSV), okurken R32_FLOAT (SRV).
            D3D11_TEXTURE2D_DESC dd{};
            dd.Width = std::max(1u, description.width);
            dd.Height = std::max(1u, description.height);
            dd.MipLevels = 1;
            dd.ArraySize = 1;
            dd.Format = DXGI_FORMAT_R32_TYPELESS;
            dd.SampleDesc.Count = 1;
            dd.Usage = D3D11_USAGE_DEFAULT;
            dd.BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE;
            ThrowIfFailed(g_device->CreateTexture2D(&dd, nullptr, &resource->depth), "CreateTexture2D failed for depth target.");
            D3D11_DEPTH_STENCIL_VIEW_DESC dsvd{};
            dsvd.Format = DXGI_FORMAT_D32_FLOAT;
            dsvd.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D;
            ThrowIfFailed(g_device->CreateDepthStencilView(resource->depth.Get(), &dsvd, &resource->dsv), "CreateDepthStencilView failed (depth target).");
            D3D11_SHADER_RESOURCE_VIEW_DESC srvd{};
            srvd.Format = DXGI_FORMAT_R32_FLOAT;
            srvd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
            srvd.Texture2D.MipLevels = 1;
            ThrowIfFailed(g_device->CreateShaderResourceView(resource->depth.Get(), &srvd, &resource->depthSrv), "CreateShaderResourceView failed (depth target).");
            RenderTargetDescription actual = description;
            actual.sampleCount = 1;
            actual.withDepth = true;
            return std::make_shared<RenderTarget>(actual, resource);
        }

        D3D11_TEXTURE2D_DESC td{};
        td.Width = std::max(1u, description.width);
        td.Height = std::max(1u, description.height);
        td.MipLevels = 1;
        td.ArraySize = 1;
        td.Format = resource->format;
        td.SampleDesc.Count = samples;
        td.Usage = D3D11_USAGE_DEFAULT;
        td.BindFlags = D3D11_BIND_RENDER_TARGET | (samples == 1 ? D3D11_BIND_SHADER_RESOURCE : 0);
        ThrowIfFailed(g_device->CreateTexture2D(&td, nullptr, &resource->color), "CreateTexture2D failed for render target.");
        ThrowIfFailed(g_device->CreateRenderTargetView(resource->color.Get(), nullptr, &resource->rtv), "CreateRenderTargetView failed.");
        if (samples == 1)
        {
            ThrowIfFailed(g_device->CreateShaderResourceView(resource->color.Get(), nullptr, &resource->srv), "CreateShaderResourceView failed.");
        }

        if (description.withDepth)
        {
            D3D11_TEXTURE2D_DESC dd = td;
            dd.Format = DepthFormat;
            dd.BindFlags = D3D11_BIND_DEPTH_STENCIL;
            ThrowIfFailed(g_device->CreateTexture2D(&dd, nullptr, &resource->depth), "CreateTexture2D failed for render target depth.");
            ThrowIfFailed(g_device->CreateDepthStencilView(resource->depth.Get(), nullptr, &resource->dsv), "CreateDepthStencilView failed.");
        }

        RenderTargetDescription actual = description;
        actual.sampleCount = samples;
        return std::make_shared<RenderTarget>(actual, resource);
#else
        return std::make_shared<RenderTarget>(description, resource);
#endif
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

#if defined(_WIN32) && defined(NEBULA_ENABLE_D3D11)
        // Zaman damgaları (GpuProfiler): yuva = bir kare. TIMESTAMP_DISJOINT saat frekansını ve ölçümün geçerliliğini verir.
        class TimestampQueries final : public GpuTimestampSource
        {
        public:
            void BeginSlot(size_t slot) override
            {
                Slot& s = m_slots[slot];
                if (!s.disjoint)
                {
                    const D3D11_QUERY_DESC d{ D3D11_QUERY_TIMESTAMP_DISJOINT, 0 };
                    ThrowIfFailed(g_device->CreateQuery(&d, &s.disjoint), "ID3D11Device::CreateQuery (timestamp disjoint) failed.");
                }
                g_context->Begin(s.disjoint.Get());
            }
            void Stamp(size_t slot, size_t index) override
            {
                Slot& s = m_slots[slot];
                while (s.stamps.size() <= index)
                {
                    const D3D11_QUERY_DESC d{ D3D11_QUERY_TIMESTAMP, 0 };
                    Microsoft::WRL::ComPtr<ID3D11Query> q;
                    ThrowIfFailed(g_device->CreateQuery(&d, &q), "ID3D11Device::CreateQuery (timestamp) failed.");
                    s.stamps.push_back(std::move(q));
                }
                g_context->End(s.stamps[index].Get());
            }
            void EndSlot(size_t slot) override { g_context->End(m_slots[slot].disjoint.Get()); }
            bool Read(size_t slot, size_t count, std::vector<double>& milliseconds) override
            {
                Slot& s = m_slots[slot];
                D3D11_QUERY_DATA_TIMESTAMP_DISJOINT clock{};
                if (count > s.stamps.size() || !Wait(s.disjoint.Get(), &clock, sizeof(clock)) || clock.Disjoint || clock.Frequency == 0) return false;
                milliseconds.resize(count);
                UINT64 first = 0;
                for (size_t i = 0; i < count; ++i)
                {
                    UINT64 t = 0;
                    if (!Wait(s.stamps[i].Get(), &t, sizeof(t))) return false;
                    if (i == 0) first = t;
                    milliseconds[i] = double(t - first) * 1000.0 / double(clock.Frequency);
                }
                return true;
            }
            void Release() { for (Slot& s : m_slots) { s.disjoint.Reset(); s.stamps.clear(); } }

        private:
            static bool Wait(ID3D11Query* query, void* data, UINT size)
            {
                HRESULT hr;
                while ((hr = g_context->GetData(query, data, size, 0)) == S_FALSE) std::this_thread::yield();
                return hr == S_OK;   // aygıt kaybında hata döner, döngü biter
            }
            struct Slot { Microsoft::WRL::ComPtr<ID3D11Query> disjoint; std::vector<Microsoft::WRL::ComPtr<ID3D11Query>> stamps; };
            Slot m_slots[GpuProfiler::RingSize];
        };
        TimestampQueries g_timestamps;
#endif
    }

    void DirectX11Backend::ClearDepth()
    {
#if defined(_WIN32) && defined(NEBULA_ENABLE_D3D11)
        if (g_currentDsv) g_context->ClearDepthStencilView(g_currentDsv, D3D11_CLEAR_DEPTH, 1.0f, 0);
#endif
    }

    void DirectX11Backend::BeginRenderPass(const std::shared_ptr<RenderTarget>& target, const float* clearColor, bool clearDepth)
    {
#if defined(_WIN32) && defined(NEBULA_ENABLE_D3D11)
        // Bir doku aynı anda hem okunup (SRV) hem yazılamaz (RTV); önce tüm girdileri çöz.
        UnbindShaderResources();
        if (target)
        {
            const auto rt = std::static_pointer_cast<DirectX11RenderTargetResource>(target->GetNativeResource());
            g_currentRtv = rt->rtv.Get();
            g_currentDsv = rt->dsv.Get();
            g_currentViewport = MakeViewport(rt->width, rt->height);
        }
        else
        {
            g_currentRtv = g_backBufferView.Get();
            g_currentDsv = g_depthView.Get();
            g_currentViewport = MakeViewport(m_backBufferWidth, m_backBufferHeight);
        }
        BindCurrentTarget();
        if (clearColor && g_currentRtv)
        {
            g_context->ClearRenderTargetView(g_currentRtv, clearColor);
        }
        if (clearDepth && g_currentDsv)
        {
            g_context->ClearDepthStencilView(g_currentDsv, D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 1.0f, 0);
        }
#else
        (void)target;
        (void)clearColor;
        (void)clearDepth;
#endif
    }

    void DirectX11Backend::ResolveRenderTarget(const std::shared_ptr<RenderTarget>& source, const std::shared_ptr<RenderTarget>& destination)
    {
#if defined(_WIN32) && defined(NEBULA_ENABLE_D3D11)
        const auto src = std::static_pointer_cast<DirectX11RenderTargetResource>(source->GetNativeResource());
        const auto dst = std::static_pointer_cast<DirectX11RenderTargetResource>(destination->GetNativeResource());
        if (src->width != dst->width || src->height != dst->height || src->format != dst->format)
        {
            throw std::invalid_argument("ResolveRenderTarget: kaynak ve hedef ayni boyut/formatta olmali.");
        }
        m_profiler.Mark("ekran", "MSAA çözme");
        UnbindShaderResources();
        if (source->GetDescription().sampleCount > 1)
        {
            g_context->ResolveSubresource(dst->color.Get(), 0, src->color.Get(), 0, src->format);
        }
        else
        {
            g_context->CopyResource(dst->color.Get(), src->color.Get());
        }
#else
        (void)source;
        (void)destination;
#endif
    }

    void DirectX11Backend::DrawFullscreen(const FullscreenPass& pass)
    {
#if defined(_WIN32) && defined(NEBULA_ENABLE_D3D11)
        const auto shaderResource = std::static_pointer_cast<DirectX11ShaderResource>(pass.shader->GetNativeResource());

        m_profiler.Mark("ekran", pass.shader->GetDescription().debugName);
        m_profiler.Count(1, 1);
        // Tam ekran geçişte derinlik kullanılmaz: hedef derinliksiz bağlanır. Şablon testi (uncoveredOnly) tamponu ister.
        const bool uncovered = pass.uncoveredOnly && g_currentDsv;
        g_context->OMSetRenderTargets(1, &g_currentRtv, uncovered ? g_currentDsv : nullptr);
        g_context->RSSetViewports(1, &g_currentViewport);

        UploadConstants(pass.constants);
        const float blendFactor[4] = { 0, 0, 0, 0 };
        g_context->OMSetBlendState(g_blendStates[static_cast<int>(pass.blend)].Get(), blendFactor, 0xFFFFFFFF);
        g_context->OMSetDepthStencilState(uncovered ? g_uncoveredState.Get() : g_depthStates[0][static_cast<int>(DepthMode::Disabled)].Get(), 0);
        g_context->RSSetState(g_rasterizerStates[0][0][0].Get());

        ID3D11ShaderResourceView* views[FullscreenPass::MaxInputs] = {};
        for (size_t i = 0; i < FullscreenPass::MaxInputs; ++i)
        {
            if (pass.inputs[i])
            {
                const auto rt = std::static_pointer_cast<DirectX11RenderTargetResource>(pass.inputs[i]->GetNativeResource());
                if (!rt->srv) throw std::invalid_argument("DrawFullscreen: MSAA hedef dogrudan okunamaz, once resolve edin.");
                views[i] = rt->srv.Get();
            }
        }

        g_context->IASetInputLayout(nullptr);
        g_context->IASetVertexBuffers(0, 0, nullptr, nullptr, nullptr);
        g_context->IASetIndexBuffer(nullptr, DXGI_FORMAT_UNKNOWN, 0);
        g_context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        g_context->VSSetShader(shaderResource->vertexShader.Get(), nullptr, 0);
        g_context->PSSetShader(shaderResource->pixelShader.Get(), nullptr, 0);
        g_context->VSSetConstantBuffers(0, 1, g_constantBuffer.GetAddressOf());
        g_context->PSSetConstantBuffers(0, 1, g_constantBuffer.GetAddressOf());
        g_context->PSSetShaderResources(0, FullscreenPass::MaxInputs, views);
        ID3D11ShaderResourceView* extraView = pass.texture
            ? std::static_pointer_cast<DirectX11TextureResource>(pass.texture->GetNativeResource())->shaderResourceView.Get() : nullptr;
        g_context->PSSetShaderResources(FullscreenPass::MaxInputs, 1, &extraView);   // t3
        ID3D11ShaderResourceView* moreViews[2] = {};   // t4, t5
        for (size_t i = 0; i < pass.extraTextures.size(); ++i)
            if (pass.extraTextures[i]) moreViews[i] = std::static_pointer_cast<DirectX11TextureResource>(pass.extraTextures[i]->GetNativeResource())->shaderResourceView.Get();
        g_context->PSSetShaderResources(FullscreenPass::MaxInputs + 1, 2, moreViews);
        g_context->PSSetSamplers(0, 1, g_linearClampSampler.GetAddressOf());
        g_context->Draw(3, 0);

        UnbindShaderResources();
        g_context->OMSetRenderTargets(1, &g_currentRtv, g_currentDsv);
#else
        (void)pass;
#endif
    }

    bool DirectX11Backend::SupportsCompute() const
    {
        return true; // feature level 11_0 zorunlu tutuluyor: cs_5_0 her zaman mevcut
    }

    bool DirectX11Backend::SupportsDoublePrecisionCompute() const
    {
        return m_supportsDoubles;
    }

    uint64_t DirectX11Backend::GetRenderTargetUITexture(const std::shared_ptr<RenderTarget>& target) const
    {
        if (!target) return 0;
#if defined(_WIN32) && defined(NEBULA_ENABLE_D3D11)
        const auto rt = std::static_pointer_cast<DirectX11RenderTargetResource>(target->GetNativeResource());
        return reinterpret_cast<uint64_t>(rt->srv.Get());
#else
        return 0;
#endif
    }

    bool DirectX11Backend::IsRenderTargetBottomUp() const { return false; }

    namespace
    {
        // IEEE 754 binary16 -> binary32 (DXGI_FORMAT_R16G16B16A16_FLOAT okuması).
        float HalfToFloat(uint16_t h)
        {
            const uint32_t sign = (h & 0x8000u) << 16, exponent = (h >> 10) & 0x1Fu, mantissa = h & 0x3FFu;
            uint32_t bits;
            if (exponent == 0)
            {
                if (mantissa == 0) bits = sign;
                else
                {
                    // Alt normal: normalleştir.
                    int e = -1;
                    uint32_t m = mantissa;
                    do { m <<= 1; ++e; } while ((m & 0x400u) == 0);
                    bits = sign | (uint32_t(127 - 15 - e) << 23) | ((m & 0x3FFu) << 13);
                }
            }
            else if (exponent == 31) bits = sign | 0x7F800000u | (mantissa << 13);
            else bits = sign | ((exponent + 127 - 15) << 23) | (mantissa << 13);
            float f;
            std::memcpy(&f, &bits, sizeof(f));
            return f;
        }
    }

    bool DirectX11Backend::ReadRenderTarget(const std::shared_ptr<RenderTarget>& target, std::vector<float>& rgba, uint32_t& width, uint32_t& height)
    {
#if defined(_WIN32) && defined(NEBULA_ENABLE_D3D11)
        Microsoft::WRL::ComPtr<ID3D11Texture2D> source;
        if (target)
        {
            if (target->GetDescription().sampleCount > 1) return false;
            const auto rt = std::static_pointer_cast<DirectX11RenderTargetResource>(target->GetNativeResource());
            source = rt->color;
        }
        else if (g_swapChain)
        {
            if (FAILED(g_swapChain->GetBuffer(0, __uuidof(ID3D11Texture2D), reinterpret_cast<void**>(source.GetAddressOf())))) return false;
        }
        if (!source) return false;
        D3D11_TEXTURE2D_DESC td{};
        source->GetDesc(&td);
        if (td.SampleDesc.Count > 1) return false;
        const DXGI_FORMAT f = td.Format;
        const bool unorm8 = f == DXGI_FORMAT_R8G8B8A8_UNORM || f == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
        if (!unorm8 && f != DXGI_FORMAT_R16G16B16A16_FLOAT && f != DXGI_FORMAT_R32G32B32A32_FLOAT) return false;
        D3D11_TEXTURE2D_DESC sd = td;
        sd.Usage = D3D11_USAGE_STAGING;
        sd.BindFlags = 0;
        sd.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        sd.MiscFlags = 0;
        Microsoft::WRL::ComPtr<ID3D11Texture2D> staging;
        if (FAILED(g_device->CreateTexture2D(&sd, nullptr, &staging))) return false;
        g_context->CopyResource(staging.Get(), source.Get());
        D3D11_MAPPED_SUBRESOURCE mapped{};
        if (FAILED(g_context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return false;
        width = td.Width;
        height = td.Height;
        rgba.resize(size_t(width) * height * 4);
        for (uint32_t y = 0; y < height; ++y)
        {
            const uint8_t* row = static_cast<const uint8_t*>(mapped.pData) + size_t(y) * mapped.RowPitch;
            float* out = rgba.data() + size_t(y) * width * 4;
            for (uint32_t i = 0; i < width * 4; ++i)
            {
                if (unorm8) out[i] = row[i] / 255.0f;
                else if (f == DXGI_FORMAT_R16G16B16A16_FLOAT) { uint16_t h; std::memcpy(&h, row + i * 2, 2); out[i] = HalfToFloat(h); }
                else std::memcpy(out + i, row + i * 4, 4);
            }
        }
        g_context->Unmap(staging.Get(), 0);
        return true;
#else
        (void)target; (void)rgba; (void)width; (void)height;
        return false;
#endif
    }

    std::string DirectX11Backend::GetDeviceDescription() const
    {
        return m_deviceDescription;
    }

    std::shared_ptr<GpuBuffer> DirectX11Backend::CreateGpuBuffer(const GpuBufferDescription& description)
    {
        auto resource = std::make_shared<DirectX11BufferResource>();
#if defined(_WIN32) && defined(NEBULA_ENABLE_D3D11)
        D3D11_BUFFER_DESC bd{};
        bd.ByteWidth = description.elementSize * description.elementCount;
        bd.Usage = D3D11_USAGE_DEFAULT;
        bd.BindFlags = D3D11_BIND_SHADER_RESOURCE | (description.unorderedAccess ? D3D11_BIND_UNORDERED_ACCESS : 0);
        bd.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
        bd.StructureByteStride = description.elementSize;
        D3D11_SUBRESOURCE_DATA init{};
        init.pSysMem = description.initialData;
        ThrowIfFailed(g_device->CreateBuffer(&bd, description.initialData ? &init : nullptr, &resource->buffer),
            "CreateBuffer failed for structured buffer.");

        D3D11_SHADER_RESOURCE_VIEW_DESC sd{};
        sd.Format = DXGI_FORMAT_UNKNOWN;
        sd.ViewDimension = D3D11_SRV_DIMENSION_BUFFER;
        sd.Buffer.FirstElement = 0;
        sd.Buffer.NumElements = description.elementCount;
        ThrowIfFailed(g_device->CreateShaderResourceView(resource->buffer.Get(), &sd, &resource->srv), "CreateShaderResourceView failed for buffer.");

        if (description.unorderedAccess)
        {
            D3D11_UNORDERED_ACCESS_VIEW_DESC ud{};
            ud.Format = DXGI_FORMAT_UNKNOWN;
            ud.ViewDimension = D3D11_UAV_DIMENSION_BUFFER;
            ud.Buffer.FirstElement = 0;
            ud.Buffer.NumElements = description.elementCount;
            ThrowIfFailed(g_device->CreateUnorderedAccessView(resource->buffer.Get(), &ud, &resource->uav), "CreateUnorderedAccessView failed.");
        }
#endif
        return std::make_shared<GpuBuffer>(description, resource);
    }

    std::shared_ptr<ComputeShader> DirectX11Backend::CreateComputeShader(const ComputeShaderDescription& description)
    {
        if (description.language != ShaderLanguage::HLSL)
        {
            throw std::invalid_argument("DirectX11Backend only accepts HLSL compute shaders.");
        }
        auto resource = std::make_shared<DirectX11ComputeShaderResource>();
#if defined(_WIN32) && defined(NEBULA_ENABLE_D3D11)
        Microsoft::WRL::ComPtr<ID3DBlob> blob;
        Microsoft::WRL::ComPtr<ID3DBlob> errors;
        if (FAILED(D3DCompile(description.source.data(), description.source.size(), description.debugName.c_str(), nullptr, nullptr,
            "CSMain", "cs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &blob, &errors)))
        {
            throw std::runtime_error("D3DCompile failed for compute shader (" + description.debugName + "):\n" + BlobText(errors.Get()));
        }
        ThrowIfFailed(g_device->CreateComputeShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, &resource->shader),
            "CreateComputeShader failed.");
#endif
        return std::make_shared<ComputeShader>(description, resource);
    }

    void DirectX11Backend::Dispatch(const ComputeDispatch& dispatch)
    {
#if defined(_WIN32) && defined(NEBULA_ENABLE_D3D11)
        const auto cs = std::static_pointer_cast<DirectX11ComputeShaderResource>(dispatch.shader->GetNativeResource());
        m_profiler.Mark("hesap", dispatch.shader->GetDescription().debugName);
        m_profiler.Count(1, 0);

        // Vertex shader'a okunmak üzere bağlı kalmış buffer'lar UAV olarak bağlanamaz: önce çöz.
        ID3D11ShaderResourceView* nullSrvs[MaxBufferBindings] = {};
        g_context->VSSetShaderResources(0, MaxBufferBindings, nullSrvs);

        ID3D11ShaderResourceView* srvs[MaxBufferBindings] = {};
        ID3D11UnorderedAccessView* uavs[MaxBufferBindings] = {};
        for (size_t i = 0; i < MaxBufferBindings; ++i)
        {
            if (dispatch.readBuffers[i])
                srvs[i] = std::static_pointer_cast<DirectX11BufferResource>(dispatch.readBuffers[i]->GetNativeResource())->srv.Get();
            if (dispatch.writeBuffers[i])
            {
                const auto b = std::static_pointer_cast<DirectX11BufferResource>(dispatch.writeBuffers[i]->GetNativeResource());
                if (!b->uav) throw std::invalid_argument("Dispatch: yazilan buffer unorderedAccess ile olusturulmali.");
                uavs[i] = b->uav.Get();
            }
        }

        UploadConstants(dispatch.constants);
        g_context->CSSetShader(cs->shader.Get(), nullptr, 0);
        g_context->CSSetConstantBuffers(0, 1, g_constantBuffer.GetAddressOf());
        g_context->CSSetShaderResources(0, MaxBufferBindings, srvs);
        g_context->CSSetUnorderedAccessViews(0, MaxBufferBindings, uavs, nullptr);
        g_context->Dispatch(dispatch.groupsX, dispatch.groupsY, dispatch.groupsZ);

        // D3D11 sürücüsü UAV yazma -> okuma bağımlılıklarını kendisi sıralar; bağları çözmek yeterli.
        ID3D11UnorderedAccessView* nullUavs[MaxBufferBindings] = {};
        g_context->CSSetShaderResources(0, MaxBufferBindings, nullSrvs);
        g_context->CSSetUnorderedAccessViews(0, MaxBufferBindings, nullUavs, nullptr);
        g_context->CSSetShader(nullptr, nullptr, 0);
#else
        (void)dispatch;
#endif
    }

    void DirectX11Backend::WriteGpuBuffer(const std::shared_ptr<GpuBuffer>& buffer, uint32_t firstElement, uint32_t elementCount, const void* source)
    {
#if defined(_WIN32) && defined(NEBULA_ENABLE_D3D11)
        const uint32_t stride = buffer->GetDescription().elementSize;
        const auto target = std::static_pointer_cast<DirectX11BufferResource>(buffer->GetNativeResource());
        const D3D11_BOX box{ firstElement * stride, 0, 0, (firstElement + elementCount) * stride, 1, 1 };
        g_context->UpdateSubresource(target->buffer.Get(), 0, &box, source, 0, 0);
#else
        (void)buffer; (void)firstElement; (void)elementCount; (void)source;
#endif
    }

    void DirectX11Backend::ReadGpuBuffer(const std::shared_ptr<GpuBuffer>& buffer, uint32_t firstElement, uint32_t elementCount, void* destination)
    {
#if defined(_WIN32) && defined(NEBULA_ENABLE_D3D11)
        const uint32_t stride = buffer->GetDescription().elementSize;
        const auto source = std::static_pointer_cast<DirectX11BufferResource>(buffer->GetNativeResource());
        D3D11_BUFFER_DESC sd{};
        sd.ByteWidth = stride * elementCount;
        sd.Usage = D3D11_USAGE_STAGING;
        sd.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        Microsoft::WRL::ComPtr<ID3D11Buffer> staging;
        ThrowIfFailed(g_device->CreateBuffer(&sd, nullptr, &staging), "CreateBuffer failed for staging buffer.");
        const D3D11_BOX box{ firstElement * stride, 0, 0, (firstElement + elementCount) * stride, 1, 1 };
        g_context->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0, source->buffer.Get(), 0, &box);
        D3D11_MAPPED_SUBRESOURCE mapped{};
        ThrowIfFailed(g_context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped), "Map failed for staging buffer.");
        std::memcpy(destination, mapped.pData, sd.ByteWidth);
        g_context->Unmap(staging.Get(), 0);
#else
        (void)buffer; (void)firstElement; (void)elementCount; (void)destination;
#endif
    }

    uint32_t DirectX11Backend::BeginReadback(const std::shared_ptr<GpuBuffer>& buffer, uint32_t firstElement, uint32_t elementCount)
    {
#if defined(_WIN32) && defined(NEBULA_ENABLE_D3D11)
        const uint32_t stride = buffer->GetDescription().elementSize;
        const auto source = std::static_pointer_cast<DirectX11BufferResource>(buffer->GetNativeResource());
        PendingReadback pending;
        pending.size = stride * elementCount;
        D3D11_BUFFER_DESC sd{};
        sd.ByteWidth = pending.size;
        sd.Usage = D3D11_USAGE_STAGING;
        sd.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        ThrowIfFailed(g_device->CreateBuffer(&sd, nullptr, &pending.staging), "CreateBuffer failed for readback staging buffer.");
        const D3D11_BOX box{ firstElement * stride, 0, 0, (firstElement + elementCount) * stride, 1, 1 };
        g_context->CopySubresourceRegion(pending.staging.Get(), 0, 0, 0, 0, source->buffer.Get(), 0, &box);
        const uint32_t ticket = g_nextReadbackTicket++;
        if (g_nextReadbackTicket == 0) g_nextReadbackTicket = 1;
        g_readbacks[ticket] = std::move(pending);
        return ticket;
#else
        (void)buffer; (void)firstElement; (void)elementCount;
        return 0;
#endif
    }

    bool DirectX11Backend::TryCompleteReadback(uint32_t ticket, void* destination)
    {
#if defined(_WIN32) && defined(NEBULA_ENABLE_D3D11)
        const auto it = g_readbacks.find(ticket);
        if (it == g_readbacks.end()) return false;
        D3D11_MAPPED_SUBRESOURCE mapped{};
        // DO_NOT_WAIT: GPU kopyayı henüz bitirmediyse DXGI_ERROR_WAS_STILL_DRAWING döner, CPU beklemez.
        const HRESULT hr = g_context->Map(it->second.staging.Get(), 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &mapped);
        if (hr == DXGI_ERROR_WAS_STILL_DRAWING) return false;
        ThrowIfFailed(hr, "Map failed for readback staging buffer.");
        std::memcpy(destination, mapped.pData, it->second.size);
        g_context->Unmap(it->second.staging.Get(), 0);
        g_readbacks.erase(it);
        return true;
#else
        (void)ticket; (void)destination;
        return false;
#endif
    }

    void DirectX11Backend::DrawProcedural(const ProceduralDraw& draw)
    {
#if defined(_WIN32) && defined(NEBULA_ENABLE_D3D11)
        const auto shaderResource = std::static_pointer_cast<DirectX11ShaderResource>(draw.shader->GetNativeResource());
        m_profiler.Mark("efekt", draw.shader->GetDescription().debugName);
        m_profiler.Count(1, draw.topology == PrimitiveTopology::Triangles ? draw.vertexCount / 3 : 0);
        BindCurrentTarget();
        UploadConstants(draw.constants);

        const float blendFactor[4] = { 0, 0, 0, 0 };
        g_context->OMSetBlendState(g_blendStates[static_cast<int>(draw.state.blend)].Get(), blendFactor, 0xFFFFFFFF);
        g_context->OMSetDepthStencilState(g_depthStates[draw.state.markCovered ? 1 : 0][static_cast<int>(draw.state.depth)].Get(), 1);
        g_context->RSSetState(g_rasterizerStates[m_antialiasingEnabled ? 1 : 0][draw.state.depthBias ? 1 : 0][static_cast<int>(draw.state.cull)].Get());

        ID3D11ShaderResourceView* srvs[MaxBufferBindings] = {};
        for (size_t i = 0; i < MaxBufferBindings; ++i)
        {
            if (draw.buffers[i])
                srvs[i] = std::static_pointer_cast<DirectX11BufferResource>(draw.buffers[i]->GetNativeResource())->srv.Get();
        }

        D3D11_PRIMITIVE_TOPOLOGY topology = D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST;
        if (draw.topology == PrimitiveTopology::Lines) topology = D3D11_PRIMITIVE_TOPOLOGY_LINELIST;
        else if (draw.topology == PrimitiveTopology::Points) topology = D3D11_PRIMITIVE_TOPOLOGY_POINTLIST;

        g_context->IASetInputLayout(nullptr);
        g_context->IASetVertexBuffers(0, 0, nullptr, nullptr, nullptr);
        g_context->IASetIndexBuffer(nullptr, DXGI_FORMAT_UNKNOWN, 0);
        g_context->IASetPrimitiveTopology(topology);
        g_context->VSSetShader(shaderResource->vertexShader.Get(), nullptr, 0);
        g_context->PSSetShader(shaderResource->pixelShader.Get(), nullptr, 0);
        g_context->VSSetConstantBuffers(0, 1, g_constantBuffer.GetAddressOf());
        g_context->PSSetConstantBuffers(0, 1, g_constantBuffer.GetAddressOf());
        // Buffer'lar hem vertex hem pixel shader'a bağlanır (GL'de SSBO'lar tüm aşamalarda görünür).
        g_context->VSSetShaderResources(0, MaxBufferBindings, srvs);
        g_context->PSSetShaderResources(0, MaxBufferBindings, srvs);
        g_context->Draw(draw.vertexCount, 0);

        ID3D11ShaderResourceView* nullSrvs[MaxBufferBindings] = {};
        g_context->VSSetShaderResources(0, MaxBufferBindings, nullSrvs);
        g_context->PSSetShaderResources(0, MaxBufferBindings, nullSrvs);
#else
        (void)draw;
#endif
    }

    void DirectX11Backend::Execute(const CommandBuffer& commandBuffer)
    {
#if defined(_WIN32) && defined(NEBULA_ENABLE_D3D11)
        BindCurrentTarget();
        ID3D11Buffer* constantBuffers[2] = { g_constantBuffer.Get(), g_frameConstantBuffer.Get() };
        g_context->VSSetConstantBuffers(0, 2, constantBuffers);
        g_context->PSSetConstantBuffers(0, 2, constantBuffers);
        ID3D11SamplerState* samplers[4] = { g_linearClampSampler.Get(), g_materialSampler.Get(), g_shadowSampler.Get(), g_materialClampSampler.Get() };
        g_context->PSSetSamplers(0, 4, samplers);
        // Gölge haritası, o anda yazılan hedef değilse bağlanır (gölge geçişinde kendi derinliğine çizilir).
        ID3D11ShaderResourceView* shadowView = nullptr;
        if (g_frameShadowMap)
        {
            const auto rt = std::static_pointer_cast<DirectX11RenderTargetResource>(g_frameShadowMap->GetNativeResource());
            if (rt->dsv.Get() != g_currentDsv) shadowView = rt->depthSrv.Get();
        }
        g_context->PSSetShaderResources(ShadowMapSlot, 1, &shadowView);
        ID3D11ShaderResourceView* atmosphereView = g_frameAtmosphere
            ? std::static_pointer_cast<DirectX11TextureResource>(g_frameAtmosphere->GetNativeResource())->shaderResourceView.Get() : nullptr;
        g_context->PSSetShaderResources(AtmosphereSlot, 1, &atmosphereView);
        ID3D11ShaderResourceView* exposureView = nullptr;
        if (g_frameExposure)
        {
            const auto rt = std::static_pointer_cast<DirectX11RenderTargetResource>(g_frameExposure->GetNativeResource());
            if (rt->rtv.Get() != g_currentRtv) exposureView = rt->srv.Get();
        }
        g_context->PSSetShaderResources(ExposureSlot, 1, &exposureView);
        ID3D11ShaderResourceView* cloudView = g_frameClouds
            ? std::static_pointer_cast<DirectX11TextureResource>(g_frameClouds->GetNativeResource())->shaderResourceView.Get() : nullptr;
        g_context->PSSetShaderResources(CloudSlot, 1, &cloudView);
        ID3D11ShaderResourceView* environmentView = nullptr;
        if (g_frameEnvironment)
        {
            const auto rt = std::static_pointer_cast<DirectX11RenderTargetResource>(g_frameEnvironment->GetNativeResource());
            if (rt->rtv.Get() != g_currentRtv) environmentView = rt->srv.Get();
        }
        g_context->PSSetShaderResources(EnvironmentSlot, 1, &environmentView);
        ID3D11ShaderResourceView* specularView = nullptr;
        if (g_frameEnvironmentSpecular)
        {
            const auto rt = std::static_pointer_cast<DirectX11RenderTargetResource>(g_frameEnvironmentSpecular->GetNativeResource());
            if (rt->rtv.Get() != g_currentRtv) specularView = rt->srv.Get();
        }
        g_context->PSSetShaderResources(EnvironmentSpecularSlot, 1, &specularView);
        ID3D11ShaderResourceView* layerView = nullptr;
        if (g_frameCloudLayer)
        {
            const auto rt = std::static_pointer_cast<DirectX11RenderTargetResource>(g_frameCloudLayer->GetNativeResource());
            if (rt->rtv.Get() != g_currentRtv) layerView = rt->srv.Get();
        }
        g_context->PSSetShaderResources(CloudLayerSlot, 1, &layerView);
        ID3D11ShaderResourceView* aerialView = nullptr;
        if (g_frameAerial)
        {
            const auto rt = std::static_pointer_cast<DirectX11RenderTargetResource>(g_frameAerial->GetNativeResource());
            if (rt->rtv.Get() != g_currentRtv) aerialView = rt->srv.Get();
        }
        g_context->PSSetShaderResources(AerialSlot, 1, &aerialView);
#endif
        for (const DrawCommand& command : commandBuffer.GetCommands())
        {
            const auto meshResource = std::static_pointer_cast<DirectX11MeshResource>(command.mesh->GetNativeResource());
            const auto shaderResource = std::static_pointer_cast<DirectX11ShaderResource>(command.material->GetShader()->GetNativeResource());
            if (!meshResource || meshResource->indexCount == 0)
            {
                continue;
            }

#if defined(_WIN32) && defined(NEBULA_ENABLE_D3D11)
            MarkDraw(m_profiler, command, command.indexCount > 0 ? command.indexCount : meshResource->indexCount);
            UploadConstants(command.constants);

            const float blendFactor[4] = { 0, 0, 0, 0 };
            g_context->OMSetBlendState(g_blendStates[static_cast<int>(command.state.blend)].Get(), blendFactor, 0xFFFFFFFF);
            g_context->OMSetDepthStencilState(g_depthStates[command.state.markCovered ? 1 : 0][static_cast<int>(command.state.depth)].Get(), 1);
            g_context->RSSetState(g_rasterizerStates[m_antialiasingEnabled ? 1 : 0][command.state.depthBias ? 1 : 0][static_cast<int>(command.state.cull)].Get());

            ID3D11ShaderResourceView* textureViews[MaxMaterialTextures] = {};
            for (size_t t = 0; t < MaxMaterialTextures; ++t)
                if (command.textures[t])
                    textureViews[t] = std::static_pointer_cast<DirectX11TextureResource>(command.textures[t]->GetNativeResource())->shaderResourceView.Get();
            g_context->PSSetShaderResources(0, static_cast<UINT>(MaxMaterialTextures), textureViews);
            ID3D11ShaderResourceView* detailView = command.detail
                ? std::static_pointer_cast<DirectX11TextureResource>(command.detail->GetNativeResource())->shaderResourceView.Get() : nullptr;
            g_context->PSSetShaderResources(DetailSlot, 1, &detailView);

            const UINT stride = meshResource->vertexStrideBytes;
            const UINT offset = 0;
            ID3D11Buffer* vertexBuffer = meshResource->vertexBuffer.Get();

            g_context->IASetInputLayout(shaderResource->inputLayout.Get());
            D3D11_PRIMITIVE_TOPOLOGY topology = D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST;
            if (command.mesh->GetDescription().topology == PrimitiveTopology::Lines) topology = D3D11_PRIMITIVE_TOPOLOGY_LINELIST;
            else if (command.mesh->GetDescription().topology == PrimitiveTopology::Points) topology = D3D11_PRIMITIVE_TOPOLOGY_POINTLIST;
            g_context->IASetPrimitiveTopology(topology);
            g_context->IASetVertexBuffers(0, 1, &vertexBuffer, &stride, &offset);
            g_context->IASetIndexBuffer(meshResource->indexBuffer.Get(), DXGI_FORMAT_R32_UINT, 0);
            g_context->VSSetShader(shaderResource->vertexShader.Get(), nullptr, 0);
            g_context->PSSetShader(shaderResource->pixelShader.Get(), nullptr, 0);
            if (command.instanceCount > 0 && command.instances)
            {
                ID3D11ShaderResourceView* instanceView =
                    std::static_pointer_cast<DirectX11BufferResource>(command.instances->GetNativeResource())->srv.Get();
                g_context->VSSetShaderResources(0, 1, &instanceView);
                const UINT first = std::min(command.firstIndex, meshResource->indexCount), rest = meshResource->indexCount - first;
                g_context->DrawIndexedInstanced(command.indexCount > 0 ? std::min(command.indexCount, rest) : rest, command.instanceCount, first, 0, 0);
                ID3D11ShaderResourceView* none = nullptr;
                g_context->VSSetShaderResources(0, 1, &none);
            }
            else if (command.indexCount > 0)
                g_context->DrawIndexed(std::min(command.indexCount, meshResource->indexCount - std::min(command.firstIndex, meshResource->indexCount)),
                    command.firstIndex, 0);
            else
                g_context->DrawIndexed(meshResource->indexCount, 0, 0);
#else
            (void)shaderResource;
#endif
        }
#if defined(_WIN32) && defined(NEBULA_ENABLE_D3D11)
        UnbindShaderResources();
#endif
    }

    void DirectX11Backend::SetFrameConstants(const FrameConstants& frame)
    {
#if defined(_WIN32) && defined(NEBULA_ENABLE_D3D11)
        D3D11_MAPPED_SUBRESOURCE mapped{};
        if (SUCCEEDED(g_context->Map(g_frameConstantBuffer.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)))
        {
            std::memcpy(mapped.pData, frame.data.data(), sizeof(frame.data));
            g_context->Unmap(g_frameConstantBuffer.Get(), 0);
        }
        g_frameShadowMap = frame.shadowMap;
        g_frameAtmosphere = frame.atmosphere;
        g_frameExposure = frame.exposure;
        g_frameClouds = frame.clouds;
        g_frameEnvironment = frame.environment;
        g_frameEnvironmentSpecular = frame.environmentSpecular;
        g_frameCloudLayer = frame.cloudLayer;
        g_frameAerial = frame.aerial;
#else
        (void)frame;
#endif
    }

    void DirectX11Backend::EndFrame()
    {
#if defined(_WIN32) && defined(NEBULA_ENABLE_D3D11)
        m_profiler.EndFrame();
        // Dikey eşitleme bekçisi. İkili GPU'lu dizüstülerde (çizim ayrık GPU'da, ekran tümleşik GPU'da) açılışta dikey
        // tarama bildirimi kaybolabiliyor; o zaman her eşitlemeli Present sürücünün 2 s'lik zaman aşımıyla döner (ölçüldü:
        // GTX 950M + HD 530, Windows 11). Art arda iki yavaş sunumdan sonra oturum boyunca eşitlemesiz sunuma geçilir ve
        // kare süresi ekranın yenileme hızına CPU'da tamamlanır. Flip modelinde eşitlemesiz sunum yırtılmaz (DWM birleştirir).
        using Clock = std::chrono::steady_clock;
        auto seconds = [] { return std::chrono::duration<double>(Clock::now().time_since_epoch()).count(); };
        if (m_vsyncEnabled && !m_vsyncStalled)
        {
            const double t0 = seconds();
            g_swapChain->Present(1, 0);
            const double t1 = seconds();
            m_slowPresents = t1 - t0 > 0.5 ? m_slowPresents + 1 : 0;
            if (m_slowPresents >= 2)
            {
                // Önce sunum yolu sıfırlanır (tamponlar yeniden kurulur); iki denemeden sonra eşitlemesiz kipe geçilir.
                m_slowPresents = 0;
                if (m_presentRecoveries < 2)
                {
                    ++m_presentRecoveries;
                    std::fprintf(stderr, "[D3D11] Dikey eşitleme takıldı (Present %.2f s): tamponlar yeniden kuruluyor (%d).\n", t1 - t0, m_presentRecoveries);
                    Resize(m_backBufferWidth, m_backBufferHeight);
                }
                else
                {
                    m_vsyncStalled = true;
                    std::fprintf(stderr, "[D3D11] Dikey eşitleme takıldı (Present %.2f s): eşitlemesiz sunum + yenileme hızında bekleme.\n", t1 - t0);
                }
            }
            m_lastPresent = t1;
        }
        else if (m_vsyncEnabled)
        {
            DEVMODEW mode{};
            mode.dmSize = sizeof(mode);
            const DWORD hz = EnumDisplaySettingsW(nullptr, ENUM_CURRENT_SETTINGS, &mode) && mode.dmDisplayFrequency > 1 ? mode.dmDisplayFrequency : 60;
            const double period = 1.0 / double(hz);
            const double wake = m_lastPresent + period;
            for (double now = seconds(); now < wake; now = seconds())
            {
                if (wake - now > 0.002) std::this_thread::sleep_for(std::chrono::duration<double>(wake - now - 0.0015));
            }
            g_swapChain->Present(0, 0);
            const double now = seconds();
            m_lastPresent = now - m_lastPresent > 2.0 * period ? now : m_lastPresent + period;   // geride kalınca yeniden hizala
        }
        else
        {
            g_swapChain->Present(0, 0);
        }
#endif
    }

    void DirectX11Backend::Shutdown()
    {
#if defined(_WIN32) && defined(NEBULA_ENABLE_D3D11)
        ReleaseSizeDependentResources();
        g_readbacks.clear();
        if (g_context) g_context->ClearState();
        for (auto& a : g_rasterizerStates) for (auto& b : a) for (auto& s : b) s.Reset();
        g_frameShadowMap.reset();
        g_frameAtmosphere.reset();
        g_frameExposure.reset();
        g_frameClouds.reset();
        g_frameEnvironment.reset();
        g_frameEnvironmentSpecular.reset();
        g_frameCloudLayer.reset();
        g_frameAerial.reset();
        g_frameConstantBuffer.Reset();
        g_materialSampler.Reset();
        g_shadowSampler.Reset();
        g_materialClampSampler.Reset();
        SetGpuProfiling(false);
        for (auto& a : g_depthStates) for (auto& s : a) s.Reset();
        g_uncoveredState.Reset();
        for (auto& s : g_blendStates) s.Reset();
        g_linearClampSampler.Reset();
        g_constantBuffer.Reset();
        g_swapChain.Reset();
        g_context.Reset();
        g_device.Reset();
#endif
        m_initialized = false;
    }

    void DirectX11Backend::SetGpuProfiling(bool enabled)
    {
#if defined(_WIN32) && defined(NEBULA_ENABLE_D3D11)
        if (enabled == m_profiler.Active()) return;
        if (!enabled) g_timestamps.Release();
        m_profiler.SetSource(enabled ? &g_timestamps : nullptr);
#else
        (void)enabled;
#endif
    }

    void DirectX11Backend::SetAntiAliasingEnabled(bool enabled)
    {
        m_antialiasingEnabled = enabled;
    }

    void DirectX11Backend::SetVSyncEnabled(bool enabled)
    {
        m_vsyncEnabled = enabled;
        m_slowPresents = 0;
    }

    BackendNativeHandles DirectX11Backend::GetNativeHandles() const
    {
        BackendNativeHandles handles{};
#if defined(_WIN32) && defined(NEBULA_ENABLE_D3D11)
        handles.device = g_device.Get();
        handles.context = g_context.Get();
#endif
        return handles;
    }

    std::shared_ptr<Mesh> DirectX11Backend::CreateMesh(const MeshDescription& description)
    {
        auto resource = std::make_shared<DirectX11MeshResource>();
        resource->vertexStrideBytes = description.vertexStrideBytes;
        resource->indexCount = static_cast<uint32_t>(description.indices.size());

#if defined(_WIN32) && defined(NEBULA_ENABLE_D3D11)
        // Boş buffer (ByteWidth = 0) D3D11'de hata verir; boş mesh çizilmeden geçilir.
        if (description.vertices.empty() || description.indices.empty())
        {
            resource->indexCount = 0;
            return std::make_shared<Mesh>(description, resource);
        }

        D3D11_BUFFER_DESC vertexBufferDescription{};
        vertexBufferDescription.ByteWidth = static_cast<UINT>(description.vertices.size() * sizeof(float));
        vertexBufferDescription.Usage = D3D11_USAGE_IMMUTABLE;
        vertexBufferDescription.BindFlags = D3D11_BIND_VERTEX_BUFFER;

        D3D11_SUBRESOURCE_DATA vertexData{};
        vertexData.pSysMem = description.vertices.data();
        ThrowIfFailed(g_device->CreateBuffer(&vertexBufferDescription, &vertexData, &resource->vertexBuffer),
            "ID3D11Device::CreateBuffer failed for vertex buffer.");

        D3D11_BUFFER_DESC indexBufferDescription{};
        indexBufferDescription.ByteWidth = static_cast<UINT>(description.indices.size() * sizeof(uint32_t));
        indexBufferDescription.Usage = D3D11_USAGE_IMMUTABLE;
        indexBufferDescription.BindFlags = D3D11_BIND_INDEX_BUFFER;

        D3D11_SUBRESOURCE_DATA indexData{};
        indexData.pSysMem = description.indices.data();
        ThrowIfFailed(g_device->CreateBuffer(&indexBufferDescription, &indexData, &resource->indexBuffer),
            "ID3D11Device::CreateBuffer failed for index buffer.");
#endif

        return std::make_shared<Mesh>(description, resource);
    }

    std::shared_ptr<Texture> DirectX11Backend::CreateTexture(const TextureDescription& description)
    {
        auto resource = std::make_shared<DirectX11TextureResource>();

#if defined(_WIN32) && defined(NEBULA_ENABLE_D3D11)
        if (IsDepthFormat(description.format)) throw std::invalid_argument("CreateTexture: derinlik dokusu icin CreateRenderTarget kullanin.");
        if (description.format == TextureFormat::BC7_SRGB)
        {
            // Hazır mip zinciri (BlockCompression.h): düzeyler arka arkaya.
            std::vector<D3D11_SUBRESOURCE_DATA> levels;
            size_t offset = 0;
            for (uint32_t w = description.width, h = description.height;; w = std::max(1u, w / 2), h = std::max(1u, h / 2))
            {
                if (offset + BC7LevelBytes(w, h) > description.pixels.size()) throw std::invalid_argument("CreateTexture: BC7 verisi eksik.");
                levels.push_back({ description.pixels.data() + offset, (w + 3) / 4 * 16, 0 });
                offset += BC7LevelBytes(w, h);
                if (!description.generateMips || (w == 1 && h == 1)) break;
            }
            D3D11_TEXTURE2D_DESC bc{};
            bc.Width = description.width;
            bc.Height = description.height;
            bc.MipLevels = static_cast<UINT>(levels.size());
            bc.ArraySize = 1;
            bc.Format = ToDxgiFormat(description.format);
            bc.SampleDesc.Count = 1;
            bc.Usage = D3D11_USAGE_IMMUTABLE;
            bc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            ThrowIfFailed(g_device->CreateTexture2D(&bc, levels.data(), &resource->texture), "CreateTexture2D failed (BC7).");
            ThrowIfFailed(g_device->CreateShaderResourceView(resource->texture.Get(), nullptr, &resource->shaderResourceView), "CreateShaderResourceView failed (BC7).");
            return std::make_shared<Texture>(description, resource);
        }
        const bool mips = description.generateMips && !description.pixels.empty() && (description.width > 1 || description.height > 1);
        const UINT pitch = description.width * (description.format == TextureFormat::RGBA32F ? 16 : description.format == TextureFormat::RGBA16F ? 8 : description.format == TextureFormat::R8 ? 1 : 4);
        D3D11_TEXTURE2D_DESC textureDescription{};
        textureDescription.Width = std::max(1u, description.width);
        textureDescription.Height = std::max(1u, description.height);
        textureDescription.MipLevels = mips ? 0 : 1; // 0: tam zincir
        textureDescription.ArraySize = 1;
        textureDescription.Format = ToDxgiFormat(description.format);
        textureDescription.SampleDesc.Count = 1;
        textureDescription.BindFlags = D3D11_BIND_SHADER_RESOURCE | (mips ? D3D11_BIND_RENDER_TARGET : 0);
        textureDescription.MiscFlags = mips ? D3D11_RESOURCE_MISC_GENERATE_MIPS : 0;

        D3D11_SUBRESOURCE_DATA pixelData{};
        pixelData.pSysMem = description.pixels.empty() ? nullptr : description.pixels.data();
        pixelData.SysMemPitch = pitch;

        ThrowIfFailed(g_device->CreateTexture2D(&textureDescription, (description.pixels.empty() || mips) ? nullptr : &pixelData, &resource->texture),
            "ID3D11Device::CreateTexture2D failed.");
        ThrowIfFailed(g_device->CreateShaderResourceView(resource->texture.Get(), nullptr, &resource->shaderResourceView),
            "ID3D11Device::CreateShaderResourceView failed.");
        if (mips)
        {
            g_context->UpdateSubresource(resource->texture.Get(), 0, nullptr, description.pixels.data(), pitch, 0);
            g_context->GenerateMips(resource->shaderResourceView.Get());
        }
#endif

        return std::make_shared<Texture>(description, resource);
    }

    std::shared_ptr<Shader> DirectX11Backend::CreateShader(const ShaderDescription& description)
    {
        if (description.language != ShaderLanguage::HLSL)
        {
            throw std::invalid_argument("DirectX11Backend only accepts HLSL shaders.");
        }

        auto resource = std::make_shared<DirectX11ShaderResource>();

#if defined(_WIN32) && defined(NEBULA_ENABLE_D3D11)
        Microsoft::WRL::ComPtr<ID3DBlob> vertexBlob;
        Microsoft::WRL::ComPtr<ID3DBlob> pixelBlob;
        Microsoft::WRL::ComPtr<ID3DBlob> errors;
        if (FAILED(D3DCompile(description.vertexSource.data(), description.vertexSource.size(), description.debugName.c_str(), nullptr, nullptr,
            "VSMain", "vs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &vertexBlob, &errors)))
        {
            throw std::runtime_error("D3DCompile failed for vertex shader (" + description.debugName + "):\n" + BlobText(errors.Get()));
        }
        errors.Reset();
        if (FAILED(D3DCompile(description.fragmentOrPixelSource.data(), description.fragmentOrPixelSource.size(), description.debugName.c_str(), nullptr, nullptr,
            "PSMain", "ps_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &pixelBlob, &errors)))
        {
            throw std::runtime_error("D3DCompile failed for pixel shader (" + description.debugName + "):\n" + BlobText(errors.Get()));
        }

        ThrowIfFailed(g_device->CreateVertexShader(vertexBlob->GetBufferPointer(), vertexBlob->GetBufferSize(), nullptr, &resource->vertexShader),
            "ID3D11Device::CreateVertexShader failed.");
        ThrowIfFailed(g_device->CreatePixelShader(pixelBlob->GetBufferPointer(), pixelBlob->GetBufferSize(), nullptr, &resource->pixelShader),
            "ID3D11Device::CreatePixelShader failed.");

        if (description.usesVertexInput)
        {
            std::vector<VertexAttribute> layout = description.inputLayout;
            if (layout.empty()) layout.push_back({ VertexAttributeSemantic::Position, 0, 0, 3 });
            std::vector<D3D11_INPUT_ELEMENT_DESC> inputElements;
            for (const VertexAttribute& a : layout)
            {
                D3D11_INPUT_ELEMENT_DESC e{};
                switch (a.semantic)
                {
                case VertexAttributeSemantic::Position: e.SemanticName = "POSITION"; break;
                case VertexAttributeSemantic::Normal: e.SemanticName = "NORMAL"; break;
                case VertexAttributeSemantic::TexCoord0: e.SemanticName = "TEXCOORD"; break;
                case VertexAttributeSemantic::Color0: e.SemanticName = "COLOR"; break;
                case VertexAttributeSemantic::Tangent: e.SemanticName = "TANGENT"; break;
                case VertexAttributeSemantic::TexCoord1: e.SemanticName = "TEXCOORD"; e.SemanticIndex = 1; break;
                case VertexAttributeSemantic::TexCoord2: e.SemanticName = "TEXCOORD"; e.SemanticIndex = 2; break;
                }
                static const DXGI_FORMAT formats[] = { DXGI_FORMAT_R32_FLOAT, DXGI_FORMAT_R32G32_FLOAT, DXGI_FORMAT_R32G32B32_FLOAT, DXGI_FORMAT_R32G32B32A32_FLOAT };
                e.Format = formats[std::clamp(a.componentCount, 1u, 4u) - 1];
                e.AlignedByteOffset = a.offset;
                e.InputSlotClass = D3D11_INPUT_PER_VERTEX_DATA;
                inputElements.push_back(e);
            }
            ThrowIfFailed(g_device->CreateInputLayout(inputElements.data(), static_cast<UINT>(inputElements.size()), vertexBlob->GetBufferPointer(),
                vertexBlob->GetBufferSize(), &resource->inputLayout), "ID3D11Device::CreateInputLayout failed.");
        }
#endif

        return std::make_shared<Shader>(description, resource);
    }

    std::shared_ptr<Material> DirectX11Backend::CreateMaterial(std::shared_ptr<Shader> shader)
    {
        if (!shader || shader->GetDescription().language != ShaderLanguage::HLSL)
        {
            throw std::invalid_argument("DirectX 11 material requires an HLSL shader.");
        }

        return std::make_shared<Material>(std::move(shader));
    }
}
