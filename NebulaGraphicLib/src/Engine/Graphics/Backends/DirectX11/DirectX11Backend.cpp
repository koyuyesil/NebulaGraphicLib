#include "DirectX11Backend.h"

#include <stdexcept>
#include <utility>

#if defined(_WIN32) && defined(NEBULA_ENABLE_D3D11)
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#pragma comment(lib, "d3d11.lib")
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

        Microsoft::WRL::ComPtr<ID3D11Device> g_device;
        Microsoft::WRL::ComPtr<ID3D11DeviceContext> g_context;
        Microsoft::WRL::ComPtr<IDXGISwapChain> g_swapChain;
        Microsoft::WRL::ComPtr<ID3D11RenderTargetView> g_backBufferView;
        Microsoft::WRL::ComPtr<ID3D11RasterizerState> g_rasterizerStateAAOn;
        Microsoft::WRL::ComPtr<ID3D11RasterizerState> g_rasterizerStateAAOff;
    }
#endif

    BackendType DirectX11Backend::GetType() const
    {
        return BackendType::DirectX11;
    }

    void DirectX11Backend::Initialize(const BackendInitInfo& initInfo)
    {
#if defined(_WIN32) && defined(NEBULA_ENABLE_D3D11)
        if (!initInfo.nativeWindow)
        {
            throw std::invalid_argument("DirectX11Backend requires a valid HWND in BackendInitInfo::nativeWindow.");
        }

        DXGI_SWAP_CHAIN_DESC swapChainDescription{};
        swapChainDescription.BufferCount = 1;
        swapChainDescription.BufferDesc.Width = initInfo.width;
        swapChainDescription.BufferDesc.Height = initInfo.height;
        swapChainDescription.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        swapChainDescription.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        swapChainDescription.OutputWindow = static_cast<HWND>(initInfo.nativeWindow);
        swapChainDescription.SampleDesc.Count = 1;
        swapChainDescription.Windowed = TRUE;

        const UINT deviceFlags = initInfo.enableDebugLayer ? D3D11_CREATE_DEVICE_DEBUG : 0;
        ThrowIfFailed(D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, deviceFlags, nullptr, 0,
            D3D11_SDK_VERSION, &swapChainDescription, &g_swapChain, &g_device, nullptr, &g_context),
            "D3D11CreateDeviceAndSwapChain failed.");

        Microsoft::WRL::ComPtr<ID3D11Texture2D> backBuffer;
        ThrowIfFailed(g_swapChain->GetBuffer(0, __uuidof(ID3D11Texture2D), reinterpret_cast<void**>(backBuffer.GetAddressOf())),
            "IDXGISwapChain::GetBuffer failed.");
        ThrowIfFailed(g_device->CreateRenderTargetView(backBuffer.Get(), nullptr, &g_backBufferView),
            "ID3D11Device::CreateRenderTargetView failed.");

        D3D11_VIEWPORT viewport{};
        viewport.TopLeftX = 0.0f;
        viewport.TopLeftY = 0.0f;
        viewport.Width = static_cast<FLOAT>(initInfo.width);
        viewport.Height = static_cast<FLOAT>(initInfo.height);
        viewport.MinDepth = 0.0f;
        viewport.MaxDepth = 1.0f;
        g_context->RSSetViewports(1, &viewport);

        D3D11_RASTERIZER_DESC rsDesc{};
        rsDesc.FillMode = D3D11_FILL_SOLID;
        rsDesc.CullMode = D3D11_CULL_NONE;
        rsDesc.DepthClipEnable = TRUE;
        rsDesc.MultisampleEnable = TRUE;
        rsDesc.AntialiasedLineEnable = TRUE;
        ThrowIfFailed(g_device->CreateRasterizerState(&rsDesc, &g_rasterizerStateAAOn),
            "ID3D11Device::CreateRasterizerState failed for AA on.");

        rsDesc.MultisampleEnable = FALSE;
        rsDesc.AntialiasedLineEnable = FALSE;
        ThrowIfFailed(g_device->CreateRasterizerState(&rsDesc, &g_rasterizerStateAAOff),
            "ID3D11Device::CreateRasterizerState failed for AA off.");

        g_context->RSSetState(initInfo.antialiasingEnabled ? g_rasterizerStateAAOn.Get() : g_rasterizerStateAAOff.Get());
#else
        (void)initInfo;
#endif
        m_initialized = true;
    }

    void DirectX11Backend::BeginFrame(float clearR, float clearG, float clearB, float clearA)
    {
#if defined(_WIN32) && defined(NEBULA_ENABLE_D3D11)
        const float clearColor[] = { clearR, clearG, clearB, clearA };
        g_context->OMSetRenderTargets(1, g_backBufferView.GetAddressOf(), nullptr);
        g_context->ClearRenderTargetView(g_backBufferView.Get(), clearColor);
#else
        (void)clearR;
        (void)clearG;
        (void)clearB;
        (void)clearA;
#endif
    }

    void DirectX11Backend::Execute(const CommandBuffer& commandBuffer)
    {
        for (const DrawCommand& command : commandBuffer.GetCommands())
        {
            const auto meshResource = std::static_pointer_cast<DirectX11MeshResource>(command.mesh->GetNativeResource());
            const auto shaderResource = std::static_pointer_cast<DirectX11ShaderResource>(command.material->GetShader()->GetNativeResource());

#if defined(_WIN32) && defined(NEBULA_ENABLE_D3D11)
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
            g_context->DrawIndexed(meshResource->indexCount, 0, 0);
#else
            (void)meshResource;
            (void)shaderResource;
#endif
        }
    }

    void DirectX11Backend::EndFrame()
    {
#if defined(_WIN32) && defined(NEBULA_ENABLE_D3D11)
        g_swapChain->Present(1, 0);
#endif
    }

    void DirectX11Backend::Shutdown()
    {
#if defined(_WIN32) && defined(NEBULA_ENABLE_D3D11)
        g_rasterizerStateAAOn.Reset();
        g_rasterizerStateAAOff.Reset();
        g_backBufferView.Reset();
        g_swapChain.Reset();
        g_context.Reset();
        g_device.Reset();
#endif
        m_initialized = false;
    }

    void DirectX11Backend::SetAntiAliasingEnabled(bool enabled)
    {
#if defined(_WIN32) && defined(NEBULA_ENABLE_D3D11)
        if (!g_context) { return; }
        g_context->RSSetState(enabled ? g_rasterizerStateAAOn.Get() : g_rasterizerStateAAOff.Get());
#else
        (void)enabled;
#endif
    }

    std::shared_ptr<Mesh> DirectX11Backend::CreateMesh(const MeshDescription& description)
    {
        auto resource = std::make_shared<DirectX11MeshResource>();
        resource->vertexStrideBytes = description.vertexStrideBytes;
        resource->indexCount = static_cast<uint32_t>(description.indices.size());

#if defined(_WIN32) && defined(NEBULA_ENABLE_D3D11)
        D3D11_BUFFER_DESC vertexBufferDescription{};
        vertexBufferDescription.ByteWidth = static_cast<UINT>(description.vertices.size() * sizeof(float));
        vertexBufferDescription.Usage = D3D11_USAGE_DEFAULT;
        vertexBufferDescription.BindFlags = D3D11_BIND_VERTEX_BUFFER;

        D3D11_SUBRESOURCE_DATA vertexData{};
        vertexData.pSysMem = description.vertices.data();
        ThrowIfFailed(g_device->CreateBuffer(&vertexBufferDescription, &vertexData, &resource->vertexBuffer),
            "ID3D11Device::CreateBuffer failed for vertex buffer.");

        D3D11_BUFFER_DESC indexBufferDescription{};
        indexBufferDescription.ByteWidth = static_cast<UINT>(description.indices.size() * sizeof(uint32_t));
        indexBufferDescription.Usage = D3D11_USAGE_DEFAULT;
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
        D3D11_TEXTURE2D_DESC textureDescription{};
        textureDescription.Width = description.width;
        textureDescription.Height = description.height;
        textureDescription.MipLevels = 1;
        textureDescription.ArraySize = 1;
        textureDescription.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        textureDescription.SampleDesc.Count = 1;
        textureDescription.BindFlags = D3D11_BIND_SHADER_RESOURCE;

        D3D11_SUBRESOURCE_DATA pixelData{};
        pixelData.pSysMem = description.pixels.empty() ? nullptr : description.pixels.data();
        pixelData.SysMemPitch = description.width * 4;

        ThrowIfFailed(g_device->CreateTexture2D(&textureDescription, description.pixels.empty() ? nullptr : &pixelData, &resource->texture),
            "ID3D11Device::CreateTexture2D failed.");
        ThrowIfFailed(g_device->CreateShaderResourceView(resource->texture.Get(), nullptr, &resource->shaderResourceView),
            "ID3D11Device::CreateShaderResourceView failed.");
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
        ThrowIfFailed(D3DCompile(description.vertexSource.data(), description.vertexSource.size(), nullptr, nullptr, nullptr,
            "VSMain", "vs_5_0", 0, 0, &vertexBlob, nullptr),
            "D3DCompile failed for vertex shader.");
        ThrowIfFailed(D3DCompile(description.fragmentOrPixelSource.data(), description.fragmentOrPixelSource.size(), nullptr, nullptr, nullptr,
            "PSMain", "ps_5_0", 0, 0, &pixelBlob, nullptr),
            "D3DCompile failed for pixel shader.");

        ThrowIfFailed(g_device->CreateVertexShader(vertexBlob->GetBufferPointer(), vertexBlob->GetBufferSize(), nullptr, &resource->vertexShader),
            "ID3D11Device::CreateVertexShader failed.");
        ThrowIfFailed(g_device->CreatePixelShader(pixelBlob->GetBufferPointer(), pixelBlob->GetBufferSize(), nullptr, &resource->pixelShader),
            "ID3D11Device::CreatePixelShader failed.");

        const D3D11_INPUT_ELEMENT_DESC inputElements[] = {
            { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 }
        };
        ThrowIfFailed(g_device->CreateInputLayout(inputElements, 1, vertexBlob->GetBufferPointer(), vertexBlob->GetBufferSize(), &resource->inputLayout),
            "ID3D11Device::CreateInputLayout failed.");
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
