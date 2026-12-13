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
			for (auto& v : d.vertices)
				v = Normalize(v);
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

		PrimitiveData BuildIcosahedron() {
			PrimitiveData d;
			float p = (1 + std::sqrt(5.0f)) * 0.5f;
			float a = 1.0f / p, b = 1.0f;
			d.vertices = {
				{-a, 0,  b}, { a, 0,  b}, {-a, 0, -b}, { a, 0, -b},
				{ 0,  b,  a}, { 0,  b, -a}, { 0, -b,  a}, { 0, -b, -a},
				{ b,  a,  0}, {-b,  a,  0}, { b, -a,  0}, {-b, -a,  0}
			};
			for (auto& v : d.vertices) v = Normalize(v);
			d.triangles = {
				0,1,4, 0,4,9, 9,4,5, 4,8,5,
				4,1,8, 8,1,10, 8,10,3, 5,8,3,
				5,3,2, 2,3,7, 7,3,10, 7,10,6,
				7,6,11, 11,6,0, 0,6,1, 6,10,1,
				9,5,2, 9,2,11, 9,11,0, 11,2,7
			};
			AddTriLines(d.triangles, d.lines);
			return d;
		}

		// Dodecahedron = ikosahedronun duali:
		//  - her ikosahedron yüzünün merkezi bir dodecahedron köşesidir (20 köşe),
		//  - her ikosahedron köşesinin etrafındaki 5 yüz merkezi bir beşgen yüz oluşturur (12 yüz).
		// Böylece köşe/yüz tablosu elle yazılmaz, sıralama hatası oluşamaz.
		PrimitiveData BuildDodecahedron(float radius = 1.0f)
		{
			const PrimitiveData ico = BuildIcosahedron();
			const size_t faceCount = ico.triangles.size() / 3;

			PrimitiveData d;
			d.vertices.reserve(faceCount);
			for (size_t f = 0; f < faceCount; ++f)
			{
				const Vec3& a = ico.vertices[ico.triangles[f * 3 + 0]];
				const Vec3& b = ico.vertices[ico.triangles[f * 3 + 1]];
				const Vec3& c = ico.vertices[ico.triangles[f * 3 + 2]];
				Vec3 centroid = Normalize({ a.x + b.x + c.x, a.y + b.y + c.y, a.z + b.z + c.z });
				d.vertices.push_back({ centroid.x * radius, centroid.y * radius, centroid.z * radius });
			}

			auto dot = [](const Vec3& u, const Vec3& v) { return u.x * v.x + u.y * v.y + u.z * v.z; };

			for (uint32_t v = 0; v < static_cast<uint32_t>(ico.vertices.size()); ++v)
			{
				std::vector<uint32_t> ring;
				for (size_t f = 0; f < faceCount; ++f)
				{
					if (ico.triangles[f * 3] == v || ico.triangles[f * 3 + 1] == v || ico.triangles[f * 3 + 2] == v)
						ring.push_back(static_cast<uint32_t>(f));
				}
				if (ring.size() < 3) continue;

				// Yüz merkezlerini, köşe normalinin etrafında açıya göre sırala.
				const Vec3 n = Normalize(ico.vertices[v]);
				const Vec3& p0 = d.vertices[ring[0]];
				const float k = dot(p0, n);
				const Vec3 u = Normalize({ p0.x - n.x * k, p0.y - n.y * k, p0.z - n.z * k });
				const Vec3 w = Cross(n, u);
				std::sort(ring.begin(), ring.end(), [&](uint32_t lhs, uint32_t rhs) {
					const Vec3& pl = d.vertices[lhs];
					const Vec3& pr = d.vertices[rhs];
					return std::atan2(dot(pl, w), dot(pl, u)) < std::atan2(dot(pr, w), dot(pr, u));
				});

				// Beşgeni fan ile üçgenle; kenar olarak sadece beşgen çevresini ekle.
				for (size_t i = 1; i + 1 < ring.size(); ++i)
				{
					d.triangles.insert(d.triangles.end(), { ring[0], ring[i], ring[i + 1] });
				}
				for (size_t i = 0; i < ring.size(); ++i)
				{
					const uint32_t a = ring[i];
					const uint32_t b = ring[(i + 1) % ring.size()];
					if (a < b) d.lines.insert(d.lines.end(), { a, b }); // her kenar iki beşgende geçer; birini al
				}
			}

			return d;
		}

		// ---------- Prismatic Shapes ----------
		PrimitiveData BuildNGonPrism(int n, float height = 1.0f, float radius = 1.0f) {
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
		PrimitiveData BuildSquarePrism() { return BuildNGonPrism(4); }
		PrimitiveData BuildPentagonalPrism() { return BuildNGonPrism(5); }
		PrimitiveData BuildHexagonalPrism() { return BuildNGonPrism(6); }

		// ---------- Pyramid Family ----------
		PrimitiveData BuildNGonPyramid(int n, float height = 1.0f, float radius = 1.0f) {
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
			// side triangles (apex with each base edge); taban kenarını ters yönde geçer: yönelim tutarlı, dışa dönük
			for (int i = 0; i < n; ++i) {
				int next = (i + 1) % n;
				d.triangles.push_back(i); d.triangles.push_back((uint32_t)n); d.triangles.push_back(next);
			}
			AddTriLines(d.triangles, d.lines);
			return d;
		}

		PrimitiveData BuildSquarePyramid() { return BuildNGonPyramid(4); }
		PrimitiveData BuildPentagonalPyramid() { return BuildNGonPyramid(5); }
		PrimitiveData BuildHexagonalPyramid() { return BuildNGonPyramid(6); }

		// ---------- Round / Curved Primitives ----------
		PrimitiveData BuildUvSphere() {
			PrimitiveData d;
			constexpr int lat = 12, lon = 24;
			for (int y = 0; y <= lat; ++y) {
				float v = float(y) / lat;
				float th = v * kPi;
				for (int x = 0; x <= lon; ++x) {
					float u = float(x) / lon;
					float ph = u * 2 * kPi;
					d.vertices.push_back({
						std::sin(th) * std::cos(ph),
						std::cos(th),
						std::sin(th) * std::sin(ph)
						});
				}
			}
			for (int y = 0; y < lat; ++y) {
				for (int x = 0; x < lon; ++x) {
					uint32_t i = y * (lon + 1) + x;
					uint32_t n = i + lon + 1;
					d.triangles.insert(d.triangles.end(), {
						i, n, i + 1,
						i + 1, n, n + 1
						});
				}
			}
			AddTriLines(d.triangles, d.lines);
			return d;
		}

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
		PrimitiveData BuildPlane(float size = 1.0f) {
			PrimitiveData d;
			float h = size * 0.5f;
			d.vertices = {
				{-h, 0, -h}, { h, 0, -h}, { h, 0,  h}, {-h, 0,  h}
			};
			d.triangles = { 0,1,2, 0,2,3 };
			d.lines = { 0,1, 1,2, 2,3, 3,0 };
			return d;
		}

		PrimitiveData BuildGridPlane(int divisions = 10, float size = 1.0f) {
			PrimitiveData d;
			d.pointCloud = false;
			float step = size / divisions;
			float half = size * 0.5f;

			// Köşeleri oluştur
			for (int i = 0; i <= divisions; ++i) {
				float x = -half + i * step;
				for (int j = 0; j <= divisions; ++j) {
					float z = -half + j * step;
					d.vertices.push_back({ x, 0, z });
				}
			}

			// Çizgileri oluştur (sadece geçerli indeksler)
			for (int i = 0; i <= divisions; ++i) {
				for (int j = 0; j <= divisions; ++j) {
					int idx = i * (divisions + 1) + j;
					// Sağa yatay çizgi (son sütunda yok)
					if (j < divisions) {
						d.lines.push_back(idx);
						d.lines.push_back(idx + 1);
					}
					// Aşağı dikey çizgi (son satırda yok)
					if (i < divisions) {
						d.lines.push_back(idx);
						d.lines.push_back(idx + divisions + 1);
					}
				}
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

		PrimitiveData BuildRing(float innerRadius = 0.8f, float outerRadius = 1.0f, int segments = 64) {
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

		PrimitiveData BuildGridPointCloud(int divisions = 20, float size = 1.0f) {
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

		PrimitiveData BuildFibonacci() {
			PrimitiveData d;
			d.pointCloud = true;
			constexpr int c = 600;
			float ga = kPi * (3 - std::sqrt(5.0f));
			for (int i = 0; i < c; ++i) {
				float y = 1 - (2.0f * i) / (c - 1);
				float r = std::sqrt(std::max(0.0f, 1 - y * y));
				float t = ga * i;
				d.vertices.push_back({
					std::cos(t) * r,
					y,
					std::sin(t) * r
					});
			}
			return d;
		}


		class StaticGenerator final : public IPrimitiveGenerator {
		public:
			StaticGenerator(std::string name, PrimitiveData data) : m_name(std::move(name)), m_data(std::move(data)) {}
			std::string Name() const override { return m_name; }
			PrimitiveData Generate() const override { return m_data; }
		private:
			std::string m_name;
			PrimitiveData m_data;
		};

		// Gezegen yüzeyi: birim kürenin tepe noktası (0,0,0) çevresindeki küresel başlık; küre merkezi (0,-1,0).
		// Nesne ölçeği = gezegen yarıçapı (m). Köşeler tam küre üzerindedir; halkalar tepe noktasından geometrik dizi
		// ile açılır (Δθ / θ sabit), böylece kameraya yakın yerde ince, uzakta kaba ağ olur (yerel çözünürlük ∝ uzaklık:
		// sabit ekran-uzayı hatası, Cozzi & Ring, "3D Engine Design for Virtual Globes", §12 "Terrain LOD").
		// Kiriş sapması h ≈ s² / (8R): Ay'da (R = 1737,4 km) 1 km uzakta ~0,1 mm, 70 km uzakta ~0,6 m.
		// Yerel koordinatlar tepe noktasına göre olduğundan float duyarlığı yakında korunur (orijin kaydırma).
		// Normaller analitiktir (küre normali); cos θ − 1 = −2 sin²(θ/2) biçimiyle sayısal iptal önlenir.
		class PlanetSurfaceGenerator final : public IPrimitiveGenerator {
		public:
			std::string Name() const override { return "Planet Surface"; }
			PrimitiveData Generate() const override {
				constexpr double ThetaMin = 4.0e-7;   // rad: ilk halka (Ay'da ~0,7 m)
				constexpr double ThetaMax = 0.04;     // rad: başlığın açısal yarıçapı (Ay'da ~70 km; ufuk 600 m irtifada ~46 km)
				constexpr int Segments = 160;
				const double ratio = 1.0 + 2.0 * 3.14159265358979323846 / Segments; // halka aralığı ≈ çevresel aralık
				PrimitiveData d;
				auto vertex = [&](double theta, double phi) {
					const double st = std::sin(theta), half = std::sin(theta * 0.5);
					d.vertices.push_back({ float(st * std::cos(phi)), float(-2.0 * half * half), float(st * std::sin(phi)) });
					d.normals.push_back({ float(st * std::cos(phi)), float(std::cos(theta)), float(st * std::sin(phi)) });
				};
				vertex(0.0, 0.0); // tepe
				int rings = 0;
				for (double theta = ThetaMin; theta <= ThetaMax * 1.0000001; theta *= ratio, ++rings)
					for (int j = 0; j < Segments; ++j) vertex(theta, 2.0 * 3.14159265358979323846 * j / Segments);
				auto at = [&](int ring, int j) { return uint32_t(1 + ring * Segments + (j % Segments)); };
				// Dışa (+y) bakan, saat yönü tersine üçgenler.
				for (int j = 0; j < Segments; ++j) { d.triangles.push_back(0); d.triangles.push_back(at(0, j + 1)); d.triangles.push_back(at(0, j)); }
				for (int i = 0; i + 1 < rings; ++i)
					for (int j = 0; j < Segments; ++j) {
						const uint32_t a = at(i, j), b = at(i, j + 1), c = at(i + 1, j), e = at(i + 1, j + 1);
						d.triangles.insert(d.triangles.end(), { a, b, c, b, e, c });
					}
				// Tel kafes: her 8. halka ve her 8. ışın (tüm kenarlar çok yoğun).
				for (int i = 0; i < rings; i += 8)
					for (int j = 0; j < Segments; ++j) { d.lines.push_back(at(i, j)); d.lines.push_back(at(i, j + 1)); }
				for (int j = 0; j < Segments; j += 8) {
					d.lines.push_back(0); d.lines.push_back(at(0, j));
					for (int i = 0; i + 1 < rings; ++i) { d.lines.push_back(at(i, j)); d.lines.push_back(at(i + 1, j)); }
				}
				return d;
			}
		};

	} // anonymous namespace

	std::vector<std::shared_ptr<IPrimitiveGenerator>> CreateDefaultPrimitivePipeline() {
		std::vector<std::shared_ptr<IPrimitiveGenerator>> pipeline;

		// Platonic solids
		pipeline.push_back(std::make_shared<StaticGenerator>("Cube", BuildCube()));
		pipeline.push_back(std::make_shared<StaticGenerator>("Tetrahedron", BuildTetrahedron()));
		pipeline.push_back(std::make_shared<StaticGenerator>("Octahedron", BuildOctahedron()));
		pipeline.push_back(std::make_shared<StaticGenerator>("Icosahedron", BuildIcosahedron()));
		pipeline.push_back(std::make_shared<StaticGenerator>("Dodecahedron", BuildDodecahedron()));

		// Prismatic shapes
		pipeline.push_back(std::make_shared<StaticGenerator>("Triangular Prism", BuildTriangularPrism()));
		pipeline.push_back(std::make_shared<StaticGenerator>("Square Prism", BuildSquarePrism()));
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
		pipeline.push_back(std::make_shared<StaticGenerator>("Grid Plane", BuildGridPlane()));
		pipeline.push_back(std::make_shared<StaticGenerator>("Circle", BuildCircle()));
		pipeline.push_back(std::make_shared<StaticGenerator>("Ring", BuildRing()));
		pipeline.push_back(std::make_shared<PlanetSurfaceGenerator>()); // ölçek = gezegen yarıçapı

		// Point-based primitives
		pipeline.push_back(std::make_shared<StaticGenerator>("Fibonacci Distribution", BuildFibonacci()));
		pipeline.push_back(std::make_shared<StaticGenerator>("Random Point Cloud", BuildRandomPointCloud(600)));
		pipeline.push_back(std::make_shared<StaticGenerator>("Grid Point Cloud", BuildGridPointCloud(15)));

		return pipeline;
	}

	std::vector<uint32_t> ExtractFeatureEdges(const PrimitiveData& data, float creaseAngleDegrees) {
		if (data.triangles.empty()) return data.lines;

		struct EdgeInfo { Vec3 normal{}; int faceCount = 0; bool crease = false; bool longestInFace = false; };
		std::unordered_map<uint64_t, EdgeInfo> edges;
		std::vector<uint64_t> order; // kararlı (deterministik) çıktı sırası
		const float cosThreshold = std::cos(creaseAngleDegrees * kPi / 180.0f);

		for (size_t i = 0; i + 2 < data.triangles.size(); i += 3) {
			const uint32_t idx[3] = { data.triangles[i], data.triangles[i + 1], data.triangles[i + 2] };
			const Vec3& a = data.vertices[idx[0]];
			const Vec3& b = data.vertices[idx[1]];
			const Vec3& c = data.vertices[idx[2]];
			const Vec3 n = Normalize(Cross({ b.x - a.x, b.y - a.y, b.z - a.z }, { c.x - a.x, c.y - a.y, c.z - a.z }));
			float edgeLength[3];
			for (int e = 0; e < 3; ++e) {
				const Vec3& p0 = data.vertices[idx[e]];
				const Vec3& p1 = data.vertices[idx[(e + 1) % 3]];
				const Vec3 dv{ p1.x - p0.x, p1.y - p0.y, p1.z - p0.z };
				edgeLength[e] = std::sqrt(dv.x * dv.x + dv.y * dv.y + dv.z * dv.z);
			}
			const float longest = std::max({ edgeLength[0], edgeLength[1], edgeLength[2] });
			for (int e = 0; e < 3; ++e) {
				const uint32_t v0 = std::min(idx[e], idx[(e + 1) % 3]);
				const uint32_t v1 = std::max(idx[e], idx[(e + 1) % 3]);
				const uint64_t key = (static_cast<uint64_t>(v0) << 32) | v1;
				auto [it, inserted] = edges.try_emplace(key);
				EdgeInfo& info = it->second;
				if (inserted) { order.push_back(key); info.normal = n; }
				else {
					// Normal yönü (winding) tutarsız olabilir: mutlak değer ile karşılaştır.
					const float d = std::fabs(info.normal.x * n.x + info.normal.y * n.y + info.normal.z * n.z);
					if (d < cosThreshold) info.crease = true;
				}
				++info.faceCount;
				if (edgeLength[e] >= longest * 0.999f) info.longestInFace = true;
			}
		}

		std::vector<uint32_t> lines;
		for (uint64_t key : order) {
			const EdgeInfo& info = edges[key];
			// Gizlenen kenar = iki yüzün paylaştığı, neredeyse düzlemsel ve en az bir üçgenin
			// en uzun kenarı olan kenar (dörtgen / çokgen köşegeni). Izgara çizgileri, sınırlar
			// ve keskin kenarlar korunur.
			const bool isDiagonal = info.faceCount == 2 && !info.crease && info.longestInFace;
			if (!isDiagonal) {
				lines.push_back(static_cast<uint32_t>(key >> 32));
				lines.push_back(static_cast<uint32_t>(key & 0xFFFFFFFFu));
			}
		}
		return lines;
	}

	Bounds ComputeBounds(const PrimitiveData& data) {
		Bounds b{};
		if (data.vertices.empty()) return b;
		b.min = b.max = data.vertices.front();
		for (const Vec3& v : data.vertices) {
			b.min = { std::min(b.min.x, v.x), std::min(b.min.y, v.y), std::min(b.min.z, v.z) };
			b.max = { std::max(b.max.x, v.x), std::max(b.max.y, v.y), std::max(b.max.z, v.z) };
			b.radius = std::max(b.radius, std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z));
		}
		return b;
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