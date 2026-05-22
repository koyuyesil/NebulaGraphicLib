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

    class IShape
    {
    public:
        virtual ~IShape() = default;
        virtual void generateMesh() = 0;
        virtual void draw() = 0;
        virtual void update() = 0;
        virtual const std::vector<Vertex>& GetVertices() const = 0;
        virtual const std::vector<uint32_t>& GetIndices() const = 0;
    };

    using ShapePtr = std::shared_ptr<IShape>;

    class IcosphereL1 final : public IShape
    {
    public:
        void generateMesh() override;
        void draw() override {}
        void update() override {}
        const std::vector<Vertex>& GetVertices() const override { return m_vertices; }
        const std::vector<uint32_t>& GetIndices() const override { return m_indices; }
    private:
        std::vector<Vertex> m_vertices;
        std::vector<uint32_t> m_indices;
    };

    class UVSphere final : public IShape
    {
    public:
        UVSphere(int stacks, int slices);
        void generateMesh() override;
        void draw() override {}
        void update() override {}
        const std::vector<Vertex>& GetVertices() const override { return m_vertices; }
        const std::vector<uint32_t>& GetIndices() const override { return m_indices; }
    private:
        int m_stacks;
        int m_slices;
        std::vector<Vertex> m_vertices;
        std::vector<uint32_t> m_indices;
    };

    class Cube final : public IShape
    {
    public:
        void generateMesh() override;
        void draw() override {}
        void update() override {}
        const std::vector<Vertex>& GetVertices() const override { return m_vertices; }
        const std::vector<uint32_t>& GetIndices() const override { return m_indices; }
    private:
        std::vector<Vertex> m_vertices;
        std::vector<uint32_t> m_indices;
    };

    class GeometryFactory
    {
    public:
        ShapePtr CreateIcosphereL1();
        ShapePtr CreateUVSphere(int stacks, int slices);
        ShapePtr CreateCube();
    private:
        std::unordered_map<std::string, ShapePtr> m_cache;
    };
}
