#include "RenderPipeline.h"

namespace Nebula::Engine
{
    RenderPipeline::RenderPipeline(Renderer& renderer)
        : m_renderer(renderer)
    {
    }

    void RenderPipeline::BeginFrame(const RenderFrameSettings& settings)
    {
        m_renderer.BeginFrame(settings.clearR, settings.clearG, settings.clearB, settings.clearA);
    }

    void RenderPipeline::Submit(std::shared_ptr<Mesh> mesh, std::shared_ptr<Material> material)
    {
        m_renderer.Submit(std::move(mesh), std::move(material));
    }

    void RenderPipeline::BuildRenderQueue()
    {
        // Visibility/queue stage placeholder for future scene culling.
    }

    void RenderPipeline::Draw()
    {
        m_renderer.Flush();
    }

    void RenderPipeline::EndFrame()
    {
        m_renderer.EndFrame();
    }
}
