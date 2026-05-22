#pragma once

#include "MathTypes.h"

#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace Nebula::App
{
    struct Vertex { Vec3 position{}; };

    class IMesh
    {
    public:
        virtual ~IMesh() = default;
        virtual void Build() = 0;
        virtual const std::vector<Vertex>& GetVertices() const = 0;
        virtual const std::vector<uint32_t>& GetIndices() const = 0;
    };

    using MeshPtr = std::shared_ptr<IMesh>;

    class IcosphereMesh final : public IMesh
    {
    public:
        explicit IcosphereMesh(int level);
        void Build() override;
        const std::vector<Vertex>& GetVertices() const override { return m_vertices; }
        const std::vector<uint32_t>& GetIndices() const override { return m_indices; }
    private:
        int m_level = 1;
        std::vector<Vertex> m_vertices;
        std::vector<uint32_t> m_indices;
    };

class UVSphereMesh final : public IMesh
    {
    public:
        UVSphereMesh(int stacks, int slices);
        void Build() override;
        const std::vector<Vertex>& GetVertices() const override { return m_vertices; }
        const std::vector<uint32_t>& GetIndices() const override { return m_indices; }
    private:
        int m_stacks;
        int m_slices;
        std::vector<Vertex> m_vertices;
        std::vector<uint32_t> m_indices;
    };

    class CubeMesh final : public IMesh
    {
    public:
        void Build() override;
        const std::vector<Vertex>& GetVertices() const override { return m_vertices; }
        const std::vector<uint32_t>& GetIndices() const override { return m_indices; }
    private:
        std::vector<Vertex> m_vertices;
        std::vector<uint32_t> m_indices;
    };

    class GeometryFactory
    {
    public:
        MeshPtr CreateIcosphere(int level = 1);
        MeshPtr CreateUVSphere(int stacks, int slices);
        MeshPtr CreateCube();
    private:
        std::unordered_map<std::string, MeshPtr> m_cache;
    };
}
