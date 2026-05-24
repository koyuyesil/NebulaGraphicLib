#include "PrimitiveFactory.h"

#include <algorithm>
#include <cmath>
#include <random>
#include <vector>
#include <unordered_map>

namespace Nebula::Geometry {
    namespace {
        constexpr float kPi = 3.14159265358979323846f;
        constexpr float k2Pi = 2.0f * kPi;

        Vec3 Normalize(Vec3 v) {
            const float m = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
            return m > 1e-6f ? Vec3{ v.x / m, v.y / m, v.z / m } : Vec3{};
        }

        Vec3 Cross(const Vec3& a, const Vec3& b) {
            return { a.y * b.z - a.z * b.y,
                     a.z * b.x - a.x * b.z,
                     a.x * b.y - a.y * b.x };
        }

        void AddTriLines(const std::vector<uint32_t>& triangles, std::vector<uint32_t>& lines) {
            for (size_t i = 0; i + 2 < triangles.size(); i += 3) {
                lines.insert(lines.end(), { triangles[i], triangles[i + 1],
                                            triangles[i + 1], triangles[i + 2],
                                            triangles[i + 2], triangles[i] });
            }
        }

        // Helper: subdivide triangle (for IcoSphere)
        struct TriIndices { uint32_t v0, v1, v2; };
        std::vector<Vec3> SubdivideIcosahedron(const std::vector<Vec3>& vertices,
            const std::vector<TriIndices>& tris,
            int subdivisions,
            std::vector<TriIndices>& outTris) {
            if (subdivisions == 0) {
                outTris = tris;
                return vertices;
            }
            std::unordered_map<uint64_t, uint32_t> midCache;
            auto getMid = [&](uint32_t i1, uint32_t i2, std::vector<Vec3>& verts) -> uint32_t {
                uint64_t key = (uint64_t)std::min(i1, i2) << 32 | std::max(i1, i2);
                auto it = midCache.find(key);
                if (it != midCache.end()) return it->second;
                Vec3 mid = { (verts[i1].x + verts[i2].x) * 0.5f,
                             (verts[i1].y + verts[i2].y) * 0.5f,
                             (verts[i1].z + verts[i2].z) * 0.5f };
                mid = Normalize(mid);
                verts.push_back(mid);
                uint32_t idx = (uint32_t)verts.size() - 1;
                midCache[key] = idx;
                return idx;
                };
            std::vector<Vec3> newVerts = vertices;
            std::vector<TriIndices> newTris;
            for (const auto& tri : tris) {
                uint32_t a = tri.v0, b = tri.v1, c = tri.v2;
                uint32_t ab = getMid(a, b, newVerts);
                uint32_t bc = getMid(b, c, newVerts);
                uint32_t ca = getMid(c, a, newVerts);
                newTris.push_back({ a, ab, ca });
                newTris.push_back({ b, bc, ab });
                newTris.push_back({ c, ca, bc });
                newTris.push_back({ ab, bc, ca });
            }
            return SubdivideIcosahedron(newVerts, newTris, subdivisions - 1, outTris);
        }

        // ---------- Platonic Solids ----------
        PrimitiveData BuildCube() {
            PrimitiveData d;
            d.vertices = {
                {-1,-1, 1}, { 1,-1, 1}, { 1, 1, 1}, {-1, 1, 1}, // front
                {-1,-1,-1}, { 1,-1,-1}, { 1, 1,-1}, {-1, 1,-1}  // back
            };
            d.triangles = {
                0,1,2, 0,2,3, // front
                5,4,7, 5,7,6, // back
                4,0,3, 4,3,7, // left
                1,5,6, 1,6,2, // right
                3,2,6, 3,6,7, // top
                4,5,1, 4,1,0  // bottom
            };
            AddTriLines(d.triangles, d.lines);
            return d;
        }

        PrimitiveData BuildTetrahedron() {
            PrimitiveData d;
            float a = 1.0f;
            d.vertices = {
                { a, a, a}, { a,-a,-a}, {-a, a,-a}, {-a,-a, a}
            };
            for (auto& v : d.vertices) v = Normalize(v);
            d.triangles = { 0,1,2, 0,2,3, 0,3,1, 1,3,2 };
            AddTriLines(d.triangles, d.lines);
            return d;
        }

        PrimitiveData BuildOctahedron() {
            PrimitiveData d;
            d.vertices = {
                { 1, 0, 0}, {-1, 0, 0}, { 0, 1, 0}, { 0,-1, 0}, { 0, 0, 1}, { 0, 0,-1}
            };
            d.triangles = {
                0,2,4, 0,4,3, 0,3,5, 0,5,2,
                1,4,2, 1,2,5, 1,5,3, 1,3,4
            };
            AddTriLines(d.triangles, d.lines);
            return d;
        }

        PrimitiveData BuildDodecahedron() {
            PrimitiveData d;
            // Based on cube + golden rectangles method
            float phi = (1.0f + std::sqrt(5.0f)) * 0.5f;
            float a = 1.0f / phi;
            float b = 1.0f;
            std::vector<Vec3> raw = {
                {-a,-a, a}, { a,-a, a}, { a,-a,-a}, {-a,-a,-a}, // bottom
                {-a, a, a}, { a, a, a}, { a, a,-a}, {-a, a,-a}, // top
                {-b, a, 0}, { b, a, 0}, { b,-a, 0}, {-b,-a, 0},
                { 0,-b, a}, { 0, b, a}, { 0, b,-a}, { 0,-b,-a},
                { a, 0, b}, { a, 0,-b}, {-a, 0,-b}, {-a, 0, b}
            };
            for (auto& v : raw) v = Normalize(v);
            // Reorder to avoid duplicate vertices; we'll just use raw and create faces manually.
            // For brevity, known indices for dodecahedron (20 vertices, 12 pentagonal faces)
            // Using standard indexing from https://en.wikipedia.org/wiki/Regular_dodecahedron
            // But raw order differs; better to provide a fixed set. I'll use known normalized coords.
            static const Vec3 verts[] = {
                { 0.5773502691896258f,  0.5773502691896258f,  0.5773502691896258f},
                { 0.5773502691896258f,  0.5773502691896258f, -0.5773502691896258f},
                { 0.5773502691896258f, -0.5773502691896258f,  0.5773502691896258f},
                { 0.5773502691896258f, -0.5773502691896258f, -0.5773502691896258f},
                {-0.5773502691896258f,  0.5773502691896258f,  0.5773502691896258f},
                {-0.5773502691896258f,  0.5773502691896258f, -0.5773502691896258f},
                {-0.5773502691896258f, -0.5773502691896258f,  0.5773502691896258f},
                {-0.5773502691896258f, -0.5773502691896258f, -0.5773502691896258f},
                { 0.3568220897730899f,  0.9341723589627159f,  0.0f},
                {-0.3568220897730899f,  0.9341723589627159f,  0.0f},
                { 0.9341723589627159f,  0.3568220897730899f,  0.0f},
                { 0.9341723589627159f, -0.3568220897730899f,  0.0f},
                {-0.9341723589627159f,  0.3568220897730899f,  0.0f},
                {-0.9341723589627159f, -0.3568220897730899f,  0.0f},
                { 0.0f,  0.3568220897730899f,  0.9341723589627159f},
                { 0.0f, -0.3568220897730899f,  0.9341723589627159f},
                { 0.0f,  0.9341723589627159f,  0.3568220897730899f},
                { 0.0f,  0.9341723589627159f, -0.3568220897730899f},
                { 0.0f, -0.9341723589627159f,  0.3568220897730899f},
                { 0.0f, -0.9341723589627159f, -0.3568220897730899f}
            };
            d.vertices.assign(std::begin(verts), std::end(verts));
            // 12 pentagonal faces (each 5 indices)
            static const uint32_t faces[12][5] = {
                {0,14,15,2,10}, {0,10,11,3,1}, {0,1,17,16,14},
                {1,3,19,18,17}, {2,15,20,13,11}, {3,11,13,22,19},
                {4,6,21,9,8}, {4,8,12,7,5}, {4,5,16,20,6},
                {5,7,22,18,16}, {6,20,21,9,7}, {8,9,21,22,12}
            };
            // Convert to triangles (fan from first vertex)
            for (auto& face : faces) {
                uint32_t v0 = face[0];
                for (int i = 1; i < 4; ++i) {
                    d.triangles.push_back(v0);
                    d.triangles.push_back(face[i]);
                    d.triangles.push_back(face[i + 1]);
                }
            }
            AddTriLines(d.triangles, d.lines);
            return d;
        }

        // ---------- Prismatic Shapes ----------
        PrimitiveData BuildNGonPrism(int n, float height = 2.0f, float radius = 1.0f) {
            PrimitiveData d;
            if (n < 3) n = 3;
            std::vector<Vec3> bottom, top;
            for (int i = 0; i < n; ++i) {
                float angle = k2Pi * i / n;
                float x = radius * std::cos(angle);
                float z = radius * std::sin(angle);
                bottom.push_back({ x, -height * 0.5f, z });
                top.push_back({ x,  height * 0.5f, z });
            }
            d.vertices.insert(d.vertices.end(), bottom.begin(), bottom.end());
            d.vertices.insert(d.vertices.end(), top.begin(), top.end());
            // side quads as two triangles
            for (int i = 0; i < n; ++i) {
                int next = (i + 1) % n;
                uint32_t bi = i, bj = next;
                uint32_t ti = n + i, tj = n + next;
                d.triangles.push_back(bi); d.triangles.push_back(ti); d.triangles.push_back(bj);
                d.triangles.push_back(ti); d.triangles.push_back(tj); d.triangles.push_back(bj);
            }
            // bottom and top caps (triangulated fan)
            for (int i = 1; i < n - 1; ++i) {
                d.triangles.push_back(0); d.triangles.push_back(i); d.triangles.push_back(i + 1);
                d.triangles.push_back(n); d.triangles.push_back(n + i + 1); d.triangles.push_back(n + i);
            }
            AddTriLines(d.triangles, d.lines);
            return d;
        }

        PrimitiveData BuildTriangularPrism() { return BuildNGonPrism(3); }
        PrimitiveData BuildSquarePrism() { return BuildCube(); } // cube is a square prism
        PrimitiveData BuildPentagonalPrism() { return BuildNGonPrism(5); }
        PrimitiveData BuildHexagonalPrism() { return BuildNGonPrism(6); }

        // ---------- Pyramid Family ----------
        PrimitiveData BuildNGonPyramid(int n, float height = 2.0f, float radius = 1.0f) {
            PrimitiveData d;
            if (n < 3) n = 3;
            std::vector<Vec3> base;
            for (int i = 0; i < n; ++i) {
                float angle = k2Pi * i / n;
                float x = radius * std::cos(angle);
                float z = radius * std::sin(angle);
                base.push_back({ x, -height * 0.5f, z });
            }
            Vec3 apex = { 0.0f, height * 0.5f, 0.0f };
            d.vertices = base;
            d.vertices.push_back(apex);
            // base triangles
            for (int i = 1; i < n - 1; ++i) {
                d.triangles.push_back(0); d.triangles.push_back(i); d.triangles.push_back(i + 1);
            }
            // side triangles (apex with each base edge)
            for (int i = 0; i < n; ++i) {
                int next = (i + 1) % n;
                d.triangles.push_back(i); d.triangles.push_back(next); d.triangles.push_back((uint32_t)n);
            }
            AddTriLines(d.triangles, d.lines);
            return d;
        }

        PrimitiveData BuildSquarePyramid() { return BuildNGonPyramid(4); }
        PrimitiveData BuildPentagonalPyramid() { return BuildNGonPyramid(5); }
        PrimitiveData BuildHexagonalPyramid() { return BuildNGonPyramid(6); }

        // ---------- Round / Curved Primitives ----------
        PrimitiveData BuildIcoSphere(int subdivisions = 2) {
            // Start from base icosahedron
            float p = (1 + std::sqrt(5.0f)) * 0.5f;
            float a = 1.0f / p, b = 1.0f;
            std::vector<Vec3> verts = {
                {-a,0,b},{a,0,b},{-a,0,-b},{a,0,-b},
                {0,b,a},{0,b,-a},{0,-b,a},{0,-b,-a},
                {b,a,0},{-b,a,0},{b,-a,0},{-b,-a,0}
            };
            for (auto& v : verts) v = Normalize(v);
            std::vector<TriIndices> tris = {
                {0,1,4},{0,4,9},{9,4,5},{4,8,5},{4,1,8},
                {8,1,10},{8,10,3},{5,8,3},{5,3,2},{2,3,7},
                {7,3,10},{7,10,6},{7,6,11},{11,6,0},{0,6,1},
                {6,10,1},{9,5,2},{9,2,11},{9,11,0},{11,2,7}
            };
            std::vector<TriIndices> finalTris;
            verts = SubdivideIcosahedron(verts, tris, subdivisions, finalTris);
            PrimitiveData d;
            d.vertices = verts;
            for (const auto& tri : finalTris) {
                d.triangles.push_back(tri.v0);
                d.triangles.push_back(tri.v1);
                d.triangles.push_back(tri.v2);
            }
            AddTriLines(d.triangles, d.lines);
            return d;
        }

        PrimitiveData BuildHemisphere(int latBands = 12, int lonBands = 24) {
            PrimitiveData d;
            for (int y = 0; y <= latBands / 2; ++y) {
                float v = float(y) / (latBands / 2);
                float th = v * kPi / 2.0f; // 0 to pi/2
                for (int x = 0; x <= lonBands; ++x) {
                    float u = float(x) / lonBands;
                    float ph = u * k2Pi;
                    d.vertices.push_back({ std::sin(th) * std::cos(ph), std::cos(th), std::sin(th) * std::sin(ph) });
                }
            }
            int rows = latBands / 2;
            for (int y = 0; y < rows; ++y) {
                for (int x = 0; x < lonBands; ++x) {
                    uint32_t i = y * (lonBands + 1) + x;
                    uint32_t n = i + lonBands + 1;
                    d.triangles.insert(d.triangles.end(), { i, n, i + 1, i + 1, n, n + 1 });
                }
            }
            // bottom cap? simple disc? skip for now
            AddTriLines(d.triangles, d.lines);
            return d;
        }

        PrimitiveData BuildCylinder(int segments = 32, float height = 2.0f, float radius = 1.0f) {
            PrimitiveData d;
            std::vector<Vec3> bottomRing, topRing;
            for (int i = 0; i <= segments; ++i) {
                float angle = k2Pi * i / segments;
                float x = radius * std::cos(angle);
                float z = radius * std::sin(angle);
                bottomRing.push_back({ x, -height * 0.5f, z });
                topRing.push_back({ x,  height * 0.5f, z });
            }
            d.vertices.insert(d.vertices.end(), bottomRing.begin(), bottomRing.end());
            d.vertices.insert(d.vertices.end(), topRing.begin(), topRing.end());
            // sides
            for (int i = 0; i < segments; ++i) {
                uint32_t b1 = i, b2 = i + 1;
                uint32_t t1 = segments + 1 + i, t2 = segments + 1 + i + 1;
                d.triangles.push_back(b1); d.triangles.push_back(t1); d.triangles.push_back(b2);
                d.triangles.push_back(t1); d.triangles.push_back(t2); d.triangles.push_back(b2);
            }
            // bottom cap (fan from center)
            uint32_t bottomCenter = (uint32_t)d.vertices.size();
            d.vertices.push_back({ 0, -height * 0.5f, 0 });
            for (int i = 0; i < segments; ++i) {
                d.triangles.push_back(bottomCenter); d.triangles.push_back(i); d.triangles.push_back(i + 1);
            }
            uint32_t topCenter = (uint32_t)d.vertices.size();
            d.vertices.push_back({ 0, height * 0.5f, 0 });
            int offset = segments + 1;
            for (int i = 0; i < segments; ++i) {
                d.triangles.push_back(topCenter); d.triangles.push_back(offset + i + 1); d.triangles.push_back(offset + i);
            }
            AddTriLines(d.triangles, d.lines);
            return d;
        }

        PrimitiveData BuildCone(int segments = 32, float height = 2.0f, float radius = 1.0f) {
            PrimitiveData d;
            std::vector<Vec3> baseRing;
            for (int i = 0; i <= segments; ++i) {
                float angle = k2Pi * i / segments;
                float x = radius * std::cos(angle);
                float z = radius * std::sin(angle);
                baseRing.push_back({ x, -height * 0.5f, z });
            }
            d.vertices = baseRing;
            Vec3 apex = { 0, height * 0.5f, 0 };
            d.vertices.push_back(apex);
            // sides
            for (int i = 0; i < segments; ++i) {
                d.triangles.push_back(i); d.triangles.push_back(i + 1); d.triangles.push_back((uint32_t)segments + 1);
            }
            // base cap
            uint32_t centerIdx = (uint32_t)d.vertices.size();
            d.vertices.push_back({ 0, -height * 0.5f, 0 });
            for (int i = 0; i < segments; ++i) {
                d.triangles.push_back(centerIdx); d.triangles.push_back(i + 1); d.triangles.push_back(i);
            }
            AddTriLines(d.triangles, d.lines);
            return d;
        }

        PrimitiveData BuildTorus(float majorRadius = 1.0f, float minorRadius = 0.3f, int majorSeg = 48, int minorSeg = 24) {
            PrimitiveData d;
            for (int i = 0; i <= majorSeg; ++i) {
                float u = (float)i / majorSeg;
                float theta = u * k2Pi;
                float cosTheta = std::cos(theta);
                float sinTheta = std::sin(theta);
                for (int j = 0; j <= minorSeg; ++j) {
                    float v = (float)j / minorSeg;
                    float phi = v * k2Pi;
                    float cosPhi = std::cos(phi);
                    float sinPhi = std::sin(phi);
                    float x = (majorRadius + minorRadius * cosPhi) * cosTheta;
                    float y = (majorRadius + minorRadius * cosPhi) * sinTheta;
                    float z = minorRadius * sinPhi;
                    d.vertices.push_back({ x, y, z });
                }
            }
            for (int i = 0; i < majorSeg; ++i) {
                for (int j = 0; j < minorSeg; ++j) {
                    uint32_t i0 = i * (minorSeg + 1) + j;
                    uint32_t i1 = i0 + 1;
                    uint32_t i2 = (i + 1) * (minorSeg + 1) + j;
                    uint32_t i3 = i2 + 1;
                    d.triangles.push_back(i0); d.triangles.push_back(i1); d.triangles.push_back(i2);
                    d.triangles.push_back(i1); d.triangles.push_back(i3); d.triangles.push_back(i2);
                }
            }
            AddTriLines(d.triangles, d.lines);
            return d;
        }

        // ---------- Basic Analytic Shapes ----------
        PrimitiveData BuildPlane(float size = 2.0f) {
            PrimitiveData d;
            float h = size * 0.5f;
            d.vertices = {
                {-h, 0, -h}, { h, 0, -h}, { h, 0,  h}, {-h, 0,  h}
            };
            d.triangles = { 0,1,2, 0,2,3 };
            d.lines = { 0,1, 1,2, 2,3, 3,0 };
            return d;
        }

        PrimitiveData BuildGridPlane(int divisions = 10, float size = 10.0f) {
            PrimitiveData d;
            d.pointCloud = false;
            float step = size / divisions;
            float half = size * 0.5f;
            for (int i = 0; i <= divisions; ++i) {
                float x = -half + i * step;
                for (int j = 0; j <= divisions; ++j) {
                    float z = -half + j * step;
                    d.vertices.push_back({ x, 0, z });
                }
            }
            // indices for lines: grid lines
            for (int i = 0; i <= divisions; ++i) {
                for (int j = 0; j < divisions; ++j) {
                    int idx = i * (divisions + 1) + j;
                    d.lines.push_back(idx); d.lines.push_back(idx + 1); // horizontal
                    d.lines.push_back(idx); d.lines.push_back(idx + divisions + 1); // vertical
                }
            }
            // last vertical line for the last column
            for (int i = 0; i < divisions; ++i) {
                int idx = i * (divisions + 1) + divisions;
                d.lines.push_back(idx); d.lines.push_back(idx + divisions + 1);
            }
            return d;
        }

        PrimitiveData BuildCircle(float radius = 1.0f, int segments = 64) {
            PrimitiveData d;
            d.pointCloud = false;
            for (int i = 0; i <= segments; ++i) {
                float angle = k2Pi * i / segments;
                float x = radius * std::cos(angle);
                float z = radius * std::sin(angle);
                d.vertices.push_back({ x, 0, z });
            }
            for (int i = 0; i < segments; ++i) {
                d.lines.push_back(i); d.lines.push_back(i + 1);
            }
            return d;
        }

        PrimitiveData BuildRing(float innerRadius = 0.8f, float outerRadius = 1.2f, int segments = 64) {
            PrimitiveData d;
            for (int i = 0; i <= segments; ++i) {
                float angle = k2Pi * i / segments;
                float cosA = std::cos(angle);
                float sinA = std::sin(angle);
                d.vertices.push_back({ innerRadius * cosA, 0, innerRadius * sinA });
                d.vertices.push_back({ outerRadius * cosA, 0, outerRadius * sinA });
            }
            // ring as quads (2 triangles per segment)
            for (int i = 0; i < segments; ++i) {
                uint32_t i0 = 2 * i;
                uint32_t i1 = i0 + 1;
                uint32_t i2 = 2 * (i + 1);
                uint32_t i3 = i2 + 1;
                d.triangles.push_back(i0); d.triangles.push_back(i2); d.triangles.push_back(i1);
                d.triangles.push_back(i1); d.triangles.push_back(i2); d.triangles.push_back(i3);
            }
            AddTriLines(d.triangles, d.lines);
            return d;
        }

        // ---------- Point-based Primitives ----------
        PrimitiveData BuildRandomPointCloud(int count = 500) {
            PrimitiveData d;
            d.pointCloud = true;
            std::random_device rd;
            std::mt19937 gen(rd());
            std::uniform_real_distribution<float> dist(-1.0f, 1.0f);
            for (int i = 0; i < count; ++i) {
                d.vertices.push_back({ dist(gen), dist(gen), dist(gen) });
            }
            return d;
        }

        PrimitiveData BuildGridPointCloud(int divisions = 20, float size = 2.0f) {
            PrimitiveData d;
            d.pointCloud = true;
            float step = size / divisions;
            float half = size * 0.5f;
            for (int i = 0; i <= divisions; ++i) {
                float x = -half + i * step;
                for (int j = 0; j <= divisions; ++j) {
                    float y = -half + j * step;
                    for (int k = 0; k <= divisions; ++k) {
                        float z = -half + k * step;
                        d.vertices.push_back({ x, y, z });
                    }
                }
            }
            return d;
        }
        PrimitiveData BuildIcosahedron() { PrimitiveData d; float p = (1 + std::sqrt(5.0f)) * 0.5f; float a = 1.0f / p, b = 1.0f; d.vertices = { {-a,0,b},{a,0,b},{-a,0,-b},{a,0,-b},{0,b,a},{0,b,-a},{0,-b,a},{0,-b,-a},{b,a,0},{-b,a,0},{b,-a,0},{-b,-a,0} }; for (auto& v : d.vertices) v = Normalize(v); d.triangles = { 0,1,4,0,4,9,9,4,5,4,8,5,4,1,8,8,1,10,8,10,3,5,8,3,5,3,2,2,3,7,7,3,10,7,10,6,7,6,11,11,6,0,0,6,1,6,10,1,9,5,2,9,2,11,9,11,0,11,2,7 }; AddTriLines(d.triangles, d.lines); return d; }
        PrimitiveData BuildUvSphere() { PrimitiveData d; constexpr int lat = 12, lon = 24; for (int y = 0; y <= lat; ++y) { float v = float(y) / lat; float th = v * kPi; for (int x = 0; x <= lon; ++x) { float u = float(x) / lon; float ph = u * 2 * kPi; d.vertices.push_back({ std::sin(th) * std::cos(ph),std::cos(th),std::sin(th) * std::sin(ph) }); } } for (int y = 0; y < lat; ++y) for (int x = 0; x < lon; ++x) { uint32_t i = y * (lon + 1) + x, n = i + lon + 1; d.triangles.insert(d.triangles.end(), { i,n,i + 1,i + 1,n,n + 1 }); } AddTriLines(d.triangles, d.lines); return d; }
        PrimitiveData BuildFibonacci() { PrimitiveData d; d.pointCloud = true; constexpr int c = 600; float ga = kPi * (3 - std::sqrt(5.0f)); for (int i = 0; i < c; ++i) { float y = 1 - (2.0f * i) / (c - 1); float r = std::sqrt(std::max(0.0f, 1 - y * y)); float t = ga * i; d.vertices.push_back({ std::cos(t) * r,y,std::sin(t) * r }); } return d; };
        class StaticGenerator final : public IPrimitiveGenerator {
        public:
            StaticGenerator(std::string name, PrimitiveData data) : m_name(std::move(name)), m_data(std::move(data)) {}
            std::string Name() const override { return m_name; }
            PrimitiveData Generate() const override { return m_data; }
        private:
            std::string m_name;
            PrimitiveData m_data;
        };

    } // anonymous namespace

    std::vector<std::shared_ptr<IPrimitiveGenerator>> CreateDefaultPrimitivePipeline() {
        std::vector<std::shared_ptr<IPrimitiveGenerator>> pipeline;

        // Platonic solids
        pipeline.push_back(std::make_shared<StaticGenerator>("Cube", BuildCube()));
        pipeline.push_back(std::make_shared<StaticGenerator>("Tetrahedron", BuildTetrahedron()));
        pipeline.push_back(std::make_shared<StaticGenerator>("Octahedron", BuildOctahedron()));
        pipeline.push_back(std::make_shared<StaticGenerator>("Icosahedron", BuildIcosahedron()));
        pipeline.push_back(std::make_shared<StaticGenerator>("Dodecahedron", BuildDodecahedron()));//hatalu

        // Prismatic shapes
        pipeline.push_back(std::make_shared<StaticGenerator>("Triangular Prism", BuildTriangularPrism()));
        pipeline.push_back(std::make_shared<StaticGenerator>("Pentagonal Prism", BuildPentagonalPrism()));
        pipeline.push_back(std::make_shared<StaticGenerator>("Hexagonal Prism", BuildHexagonalPrism()));

        // Pyramid family
        pipeline.push_back(std::make_shared<StaticGenerator>("Square Pyramid", BuildSquarePyramid()));
        pipeline.push_back(std::make_shared<StaticGenerator>("Pentagonal Pyramid", BuildPentagonalPyramid()));
        pipeline.push_back(std::make_shared<StaticGenerator>("Hexagonal Pyramid", BuildHexagonalPyramid()));

        // Round / curved primitives
        pipeline.push_back(std::make_shared<StaticGenerator>("UV Sphere", BuildUvSphere()));
        pipeline.push_back(std::make_shared<StaticGenerator>("Ico Sphere", BuildIcoSphere(2)));
        pipeline.push_back(std::make_shared<StaticGenerator>("Hemisphere", BuildHemisphere()));
        pipeline.push_back(std::make_shared<StaticGenerator>("Cylinder", BuildCylinder()));
        pipeline.push_back(std::make_shared<StaticGenerator>("Cone", BuildCone()));
        pipeline.push_back(std::make_shared<StaticGenerator>("Torus", BuildTorus()));

        // Basic analytic shapes
        pipeline.push_back(std::make_shared<StaticGenerator>("Plane", BuildPlane()));
        pipeline.push_back(std::make_shared<StaticGenerator>("Grid Plane", BuildGridPlane()));//hatalý
        pipeline.push_back(std::make_shared<StaticGenerator>("Circle", BuildCircle()));
        pipeline.push_back(std::make_shared<StaticGenerator>("Ring", BuildRing()));

        // Point-based primitives
        pipeline.push_back(std::make_shared<StaticGenerator>("Fibonacci Distribution", BuildFibonacci()));
        pipeline.push_back(std::make_shared<StaticGenerator>("Random Point Cloud", BuildRandomPointCloud(600)));
        pipeline.push_back(std::make_shared<StaticGenerator>("Grid Point Cloud", BuildGridPointCloud(15)));

        return pipeline;
    }

    // The rest of the file (BuildMeshDescription, TransformPrimitive) remains unchanged
    // ... (their implementations are as in the original code)

    MeshDescription BuildMeshDescription(const PrimitiveData& data, PrimitiveBuildOptions options) {
        MeshDescription m;
        m.layout = { {VertexAttributeSemantic::Position,0,0,3} };
        m.vertexStrideBytes = 3 * sizeof(float);
        for (const auto& v : data.vertices) { m.vertices.insert(m.vertices.end(), { v.x,v.y,v.z }); }
        if (options.asPoints || data.pointCloud) { m.topology = PrimitiveTopology::Points; m.indices.resize(data.vertices.size()); for (uint32_t i = 0; i < data.vertices.size(); ++i) m.indices[i] = i; return m; }
        if (options.wireframe) { m.indices = data.lines; m.topology = PrimitiveTopology::Lines; }
        else { m.indices = data.triangles; m.topology = PrimitiveTopology::Triangles; }
        return m;
    }

    PrimitiveData TransformPrimitive(const PrimitiveData& source, const Vec3& position, const Vec3& rotation, const Vec3& scale) {
        auto rotX = [&](Vec3 p) { float s = std::sin(rotation.x), c = std::cos(rotation.x); return Vec3{ p.x,p.y * c - p.z * s,p.y * s + p.z * c }; };
        auto rotY = [&](Vec3 p) { float s = std::sin(rotation.y), c = std::cos(rotation.y); return Vec3{ p.x * c + p.z * s,p.y,-p.x * s + p.z * c }; };
        auto rotZ = [&](Vec3 p) { float s = std::sin(rotation.z), c = std::cos(rotation.z); return Vec3{ p.x * c - p.y * s,p.x * s + p.y * c,p.z }; };
        PrimitiveData out = source;
        for (auto& v : out.vertices) { Vec3 p{ v.x,v.y,v.z }; p = rotZ(rotY(rotX(p))); p.x *= scale.x; p.y *= scale.y; p.z *= scale.z; p.x += position.x; p.y += position.y; p.z += position.z; v = { p.x,p.y,p.z }; }
        return out;
    }

} // namespace Nebula::Geometry