#pragma once

#include "../Graphics/Renderer/Renderer.h"

namespace Nebula::Engine
{
    struct RenderFrameSettings
    {
        float clearR = 0.0f;
        float clearG = 0.0f;
        float clearB = 0.0f;
        float clearA = 1.0f;
    };

    class RenderPipeline
    {
    public:
        explicit RenderPipeline(Renderer& renderer);

        void BeginFrame(const RenderFrameSettings& settings);
        void Submit(std::shared_ptr<Mesh> mesh, std::shared_ptr<Material> material);
        void BuildRenderQueue();
        void Draw();
        void EndFrame();

    private:
        Renderer& m_renderer;
    };
}
