#include "PilotHud.h"
#include "../../Engine/Orbital/OrbitSelection.h"
#include "../../Engine/Control/KeyLayout.h"
#include "HudDock.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <cstring>
#include <string>
#include <vector>

// Pilot HUD'u. Bütün göstergeler vektör çizimdir (ImDrawList), DPI ölçeklidir. Veriler motordan gelir:
// PilotAssist (yörünge özeti, hedef, buluşma geometrisi, otonom yaklaşma) ve Orbital/RelativeMotion (CW öngörüsü).
//  - Seyir küresi (jiroskop): yerel ufuk çerçevesi (yukarı = baskın cisimden radyal, kuzey = cismin dönme kutbunun ufka
//    izdüşümü) aracın gövde eksenlerine göre dik izdüşümle çizilir. Merkez = gövde +Y (itki/burun), ekran yukarısı = gövde −Z.
//  - Dönme hızı (rate gyro) göstergesi: ardışık iki karenin yönelim matrisinden ω ≈ vee(ΔR − ΔRᵀ)/(2Δt), ΔR = R₀ᵀR₁.
//  - LVLH çizimleri: Clohessy–Wiltshire durum geçişiyle itkisiz öngörü (Curtis §7.5) ve otopilotun hedef hızıyla planlı yol.
namespace NebulaApp
{
    namespace
    {
        constexpr double Pi = 3.14159265358979323846;

        // ---- Tema: ince çizgili, yarı saydam koyu paneller, camgöbeği vurgu ----
        const ImU32 Accent = IM_COL32(90, 220, 255, 240);
        const ImU32 AccentDim = IM_COL32(90, 220, 255, 90);
        const ImU32 Text = IM_COL32(232, 240, 248, 255);
        const ImU32 Muted = IM_COL32(150, 170, 190, 220);
        const ImU32 Good = IM_COL32(90, 235, 140, 240);
        const ImU32 Warn = IM_COL32(255, 196, 70, 240);
        const ImU32 Bad = IM_COL32(255, 95, 85, 245);
        const ImU32 Prograde = IM_COL32(255, 220, 90, 240);
        const ImU32 NormalC = IM_COL32(220, 120, 255, 240);
        const ImU32 RadialC = IM_COL32(110, 200, 255, 240);
        const ImU32 TargetC = IM_COL32(220, 130, 255, 245);
        const ImU32 ManeuverC = IM_COL32(80, 170, 255, 245);
        const ImU32 GuidanceC = IM_COL32(90, 255, 200, 245);
        const ImU32 RBarC = IM_COL32(255, 150, 80, 235);    // radyal (yukarı/aşağı)
        const ImU32 VBarC = IM_COL32(110, 235, 130, 235);   // gidiş (ileri/geri)
        const ImU32 HBarC = IM_COL32(200, 140, 255, 235);   // yörünge normali

        struct Projector
        {
            ImVec2 origin, size;
            const FrameContext* frame;
            double tanX = 1.0, tanY = 1.0;

            // Dünya yönünden (göze göre) ekran noktası; arkadaysa false.
            bool Direction(const double d[3], ImVec2& out) const
            {
                double c[3];
                for (int r = 0; r < 3; ++r) c[r] = frame->view.At(r, 0) * d[0] + frame->view.At(r, 1) * d[1] + frame->view.At(r, 2) * d[2];
                if (c[2] >= -1e-9) return false;
                const double sx = c[0] / (-c[2]) / tanX, sy = c[1] / (-c[2]) / tanY;
                out = ImVec2(origin.x + float(0.5 + 0.5 * sx) * size.x, origin.y + float(0.5 - 0.5 * sy) * size.y);
                return std::fabs(sx) < 4.0 && std::fabs(sy) < 4.0;
            }
            bool Point(const Nebula::Geometry::DVec3& p, ImVec2& out) const
            {
                const double d[3] = { p.x - frame->origin.x, p.y - frame->origin.y, p.z - frame->origin.z };
                return Direction(d, out);
            }
        };

        double Dot(const double a[3], const double b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
        double Len(const double a[3]) { return std::sqrt(Dot(a, a)); }
        void Cross(const double a[3], const double b[3], double o[3])
        {
            o[0] = a[1] * b[2] - a[2] * b[1];
            o[1] = a[2] * b[0] - a[0] * b[2];
            o[2] = a[0] * b[1] - a[1] * b[0];
        }
        bool Normalize(double a[3])
        {
            const double l = Len(a);
            if (!(l > 1e-12)) return false;
            for (int k = 0; k < 3; ++k) a[k] /= l;
            return true;
        }

        std::string Distance(double m)
        {
            char b[48];
            const double a = std::fabs(m);
            if (a < 10.0) std::snprintf(b, sizeof(b), "%.2f m", m);
            else if (a < 10000.0) std::snprintf(b, sizeof(b), "%.0f m", m);
            else std::snprintf(b, sizeof(b), "%.1f km", m / 1000.0);
            return b;
        }

        std::string Clock(double s)
        {
            char b[32];
            if (!(s < 1e9)) return "—";
            if (s < 0.0) s = 0.0;
            const long long t = static_cast<long long>(s + 0.5);
            if (t >= 86400) std::snprintf(b, sizeof(b), "%lldg %02lld:%02lld", t / 86400, (t / 3600) % 24, (t / 60) % 60);
            else if (t >= 3600) std::snprintf(b, sizeof(b), "%lld:%02lld:%02lld", t / 3600, (t / 60) % 60, t % 60);
            else std::snprintf(b, sizeof(b), "%lld:%02lld", t / 60, t % 60);
            return b;
        }

        // 1–2–5 dizisinde x'ten büyük ya da eşit en küçük "güzel" sayı
        double NiceCeil(double x)
        {
            if (!(x > 0.0)) return 1.0;
            const double p = std::pow(10.0, std::floor(std::log10(x)));
            for (double m : { 1.0, 2.0, 5.0, 10.0 }) if (m * p >= x) return m * p;
            return 10.0 * p;
        }

        ImU32 Fade(ImU32 c, float a)
        {
            const ImU32 alpha = static_cast<ImU32>(((c >> IM_COL32_A_SHIFT) & 0xFF) * a);
            return (c & ~IM_COL32_A_MASK) | (alpha << IM_COL32_A_SHIFT);
        }

        void BigText(ImDrawList* list, ImVec2 p, ImU32 c, const char* s, float scale)
        {
            list->AddText(ImGui::GetFont(), ImGui::GetFontSize() * scale, ImVec2(p.x + 1, p.y + 1), IM_COL32(0, 0, 0, 170), s);
            list->AddText(ImGui::GetFont(), ImGui::GetFontSize() * scale, p, c, s);
        }
        void SmallText(ImDrawList* list, ImVec2 p, ImU32 c, const char* s) { BigText(list, p, c, s, 0.85f); }
        ImVec2 TextSize(const char* s, float scale) { const ImVec2 t = ImGui::CalcTextSize(s); return ImVec2(t.x * scale, t.y * scale); }
        // Metni kelime sınırlarından genişliğe (piksel) göre satırlara böler.
        std::vector<std::string> WrapText(const char* s, float scale, float width)
        {
            std::vector<std::string> lines;
            std::string line, word;
            auto flush = [&]() {
                if (word.empty()) return;
                const std::string tryLine = line.empty() ? word : line + " " + word;
                if (!line.empty() && TextSize(tryLine.c_str(), scale).x > width) { lines.push_back(line); line = word; }
                else line = tryLine;
                word.clear();
            };
            for (const char* c = s; *c; ++c)
            {
                if (*c == ' ') flush();
                else word += *c;
            }
            flush();
            if (!line.empty()) lines.push_back(line);
            return lines;
        }

        // Köşeleri kesik panel (fütüristik çerçeve) ve başlık
        void Panel(ImDrawList* list, ImVec2 a, ImVec2 b, float dpi, const char* title)
        {
            const float c = 9.0f * dpi;
            const ImVec2 pts[6] = { ImVec2(a.x + c, a.y), ImVec2(b.x, a.y), ImVec2(b.x, b.y - c), ImVec2(b.x - c, b.y), ImVec2(a.x, b.y), ImVec2(a.x, a.y + c) };
            list->AddConvexPolyFilled(pts, 6, IM_COL32(4, 12, 22, 175));
            list->AddPolyline(pts, 6, AccentDim, ImDrawFlags_Closed, 1.0f * dpi);
            // köşe vurguları
            list->AddLine(ImVec2(a.x + c, a.y), ImVec2(a.x + c + 28.0f * dpi, a.y), Accent, 2.0f * dpi);
            list->AddLine(ImVec2(b.x - c, b.y), ImVec2(b.x - c - 28.0f * dpi, b.y), Accent, 2.0f * dpi);
            if (title && *title)
            {
                SmallText(list, ImVec2(a.x + c + 4.0f * dpi, a.y + 3.0f * dpi), Accent, title);
            }
        }

        // Yön işaretleri (seyir küresi tarzı): 0 ileri, 1 geri, 2 manevra, 3 normal (üçgen), 4 karşı normal, 5 radyal dış,
        // 6 radyal iç, 7 hedef, 8 hedeften, 9 güdüm (v_g)
        void Symbol(ImDrawList* list, ImVec2 p, int style, ImU32 color, float r, float dpi)
        {
            const float w = std::max(1.5f, 1.8f * dpi);
            switch (style)
            {
            case 0:
                list->AddCircle(p, r, color, 20, w);
                list->AddLine(ImVec2(p.x - 2.0f * r, p.y), ImVec2(p.x - r, p.y), color, w);
                list->AddLine(ImVec2(p.x + r, p.y), ImVec2(p.x + 2.0f * r, p.y), color, w);
                list->AddLine(ImVec2(p.x, p.y - r), ImVec2(p.x, p.y - 2.0f * r), color, w);
                list->AddCircleFilled(p, 1.6f * dpi, color);
                break;
            case 1:
            {
                list->AddCircle(p, r, color, 20, w);
                const float k = r * 0.7f;
                list->AddLine(ImVec2(p.x - k, p.y - k), ImVec2(p.x + k, p.y + k), color, w);
                list->AddLine(ImVec2(p.x - k, p.y + k), ImVec2(p.x + k, p.y - k), color, w);
                break;
            }
            case 2:
                list->AddRect(ImVec2(p.x - r, p.y - r), ImVec2(p.x + r, p.y + r), color, 2.0f * dpi, 0, w);
                list->AddCircleFilled(p, 2.2f * dpi, color);
                break;
            case 3:
                list->AddTriangle(ImVec2(p.x, p.y - r), ImVec2(p.x - r, p.y + 0.7f * r), ImVec2(p.x + r, p.y + 0.7f * r), color, w);
                list->AddCircleFilled(p, 1.6f * dpi, color);
                break;
            case 4:
                list->AddTriangle(ImVec2(p.x, p.y + r), ImVec2(p.x - r, p.y - 0.7f * r), ImVec2(p.x + r, p.y - 0.7f * r), color, w);
                list->AddLine(ImVec2(p.x, p.y - 0.7f * r), ImVec2(p.x, p.y + r), color, w);
                break;
            case 5:
                list->AddCircle(p, r, color, 20, w);
                for (int i = 0; i < 4; ++i)
                {
                    const float a = float(i) * 1.5707963f + 0.785398f;
                    list->AddLine(ImVec2(p.x + std::cos(a) * r * 0.45f, p.y + std::sin(a) * r * 0.45f), ImVec2(p.x + std::cos(a) * r * 1.6f, p.y + std::sin(a) * r * 1.6f), color, w);
                }
                break;
            case 6:
                list->AddCircle(p, r, color, 20, w);
                for (int i = 0; i < 4; ++i)
                {
                    const float a = float(i) * 1.5707963f + 0.785398f;
                    list->AddLine(ImVec2(p.x + std::cos(a) * r * 0.2f, p.y + std::sin(a) * r * 0.2f), ImVec2(p.x + std::cos(a) * r, p.y + std::sin(a) * r), color, w);
                }
                break;
            case 7:
                list->AddCircle(p, r * 0.55f, color, 16, w);
                list->AddLine(ImVec2(p.x - 1.6f * r, p.y), ImVec2(p.x - 0.8f * r, p.y), color, w);
                list->AddLine(ImVec2(p.x + 0.8f * r, p.y), ImVec2(p.x + 1.6f * r, p.y), color, w);
                list->AddLine(ImVec2(p.x, p.y - 1.6f * r), ImVec2(p.x, p.y - 0.8f * r), color, w);
                list->AddLine(ImVec2(p.x, p.y + 0.8f * r), ImVec2(p.x, p.y + 1.6f * r), color, w);
                break;
            case 8:
            {
                list->AddCircle(p, r * 0.55f, color, 16, w);
                const float k = r * 1.2f;
                list->AddLine(ImVec2(p.x - k, p.y - k), ImVec2(p.x - 0.4f * k, p.y - 0.4f * k), color, w);
                list->AddLine(ImVec2(p.x + k, p.y + k), ImVec2(p.x + 0.4f * k, p.y + 0.4f * k), color, w);
                list->AddLine(ImVec2(p.x - k, p.y + k), ImVec2(p.x - 0.4f * k, p.y + 0.4f * k), color, w);
                list->AddLine(ImVec2(p.x + k, p.y - k), ImVec2(p.x + 0.4f * k, p.y - 0.4f * k), color, w);
                break;
            }
            default:
            {
                // güdüm: elmas
                const ImVec2 d[4] = { ImVec2(p.x, p.y - r), ImVec2(p.x + r, p.y), ImVec2(p.x, p.y + r), ImVec2(p.x - r, p.y) };
                list->AddPolyline(d, 4, color, ImDrawFlags_Closed, w);
                list->AddCircleFilled(p, 2.0f * dpi, color);
                break;
            }
            }
        }

        // Gövde → dünya dönüşü (sütunlar gövde eksenleri): M = Rz(γ) Ry(β) Rx(α), rotationDeg = (α, β, γ)
        void BodyMatrix(const Nebula::Geometry::Vec3& deg, double m[9])
        {
            const double a = deg.x * Pi / 180.0, b = deg.y * Pi / 180.0, g = deg.z * Pi / 180.0;
            const double ca = std::cos(a), sa = std::sin(a), cb = std::cos(b), sb = std::sin(b), cg = std::cos(g), sg = std::sin(g);
            m[0] = cg * cb; m[1] = cg * sb * sa - sg * ca; m[2] = cg * sb * ca + sg * sa;
            m[3] = sg * cb; m[4] = sg * sb * sa + cg * ca; m[5] = sg * sb * ca - cg * sa;
            m[6] = -sb;     m[7] = cb * sa;                m[8] = cb * ca;
        }

        // Dönme hızı kestirimi: araç başına önceki yönelim
        struct RateMemory { double R[9]; double time; double omega[3]; bool valid; };
        std::map<Nebula::EntityId, RateMemory>& Rates() { static std::map<Nebula::EntityId, RateMemory> m; return m; }

        // ---- Bant gösterge (irtifa, dikey hız): değer ortada, kayan ölçek ----
        void Tape(ImDrawList* list, ImVec2 a, ImVec2 b, double value, const char* title, const char* unitFmt, float dpi, bool rightSide)
        {
            Panel(list, a, b, dpi, nullptr);
            const float h = b.y - a.y, cy = 0.5f * (a.y + b.y);
            const double span = std::max(10.0, NiceCeil(std::fabs(value) * 0.5 + 1.0) * 2.0);   // görünen yarım aralık
            const double step = NiceCeil(span / 4.0);
            const double pxPer = (0.5 * h - 10.0 * dpi) / span;
            list->PushClipRect(a, b, true);
            const double first = std::floor((value - span) / step) * step;
            const bool kilo = std::strstr(unitFmt, "km") != nullptr;   // yalnız "km" biçiminde ≥ 10 000 m kilometreye çevrilir
            for (double t = first; t <= value + span; t += step)
            {
                const float y = cy - float((t - value) * pxPer);
                const float x0 = rightSide ? a.x : b.x;
                const float dir = rightSide ? 1.0f : -1.0f;
                list->AddLine(ImVec2(x0, y), ImVec2(x0 + dir * 10.0f * dpi, y), AccentDim, 1.0f * dpi);
                for (int k = 1; k < 5; ++k)
                {
                    const float ym = cy - float((t + step * k / 5.0 - value) * pxPer);
                    list->AddLine(ImVec2(x0, ym), ImVec2(x0 + dir * 4.0f * dpi, ym), Fade(AccentDim, 0.6f), 1.0f);
                }
                char lb[32];
                std::snprintf(lb, sizeof lb, unitFmt, kilo && std::fabs(t) >= 10000.0 ? t / 1000.0 : t);
                const ImVec2 ts = TextSize(lb, 0.8f);
                SmallText(list, ImVec2(rightSide ? x0 + 13.0f * dpi : x0 - 13.0f * dpi - ts.x, y - 0.5f * ts.y), Muted, lb);
            }
            list->PopClipRect();
            // değer penceresi
            char vb[40];
            std::snprintf(vb, sizeof vb, unitFmt, std::strstr(unitFmt, "km") && std::fabs(value) >= 10000.0 ? value / 1000.0 : value);
            const ImVec2 vs = TextSize(vb, 1.05f);
            const ImVec2 wa(a.x + 3.0f * dpi, cy - 0.5f * vs.y - 3.0f * dpi), wb(b.x - 3.0f * dpi, cy + 0.5f * vs.y + 3.0f * dpi);
            list->AddRectFilled(wa, wb, IM_COL32(0, 0, 0, 220), 3.0f * dpi);
            list->AddRect(wa, wb, Accent, 3.0f * dpi, 0, 1.2f * dpi);
            BigText(list, ImVec2(0.5f * (a.x + b.x) - 0.5f * vs.x, cy - 0.5f * vs.y), Text, vb, 1.05f);
            const ImVec2 ts = TextSize(title, 0.85f);
            SmallText(list, ImVec2(0.5f * (a.x + b.x) - 0.5f * ts.x, a.y - ts.y - 2.0f * dpi), Accent, title);
        }

        // ---- Seyir küresi ----
        struct Navball
        {
            ImVec2 center;
            float radius;
            double B[9];         // gövde → dünya
            // dünya yönü → küre üzerinde ekran noktası; ön yarıkürede değilse false
            bool Project(const double w[3], ImVec2& out, double* depth = nullptr) const
            {
                // gövde = Bᵀ w
                const double bx = B[0] * w[0] + B[3] * w[1] + B[6] * w[2];
                const double by = B[1] * w[0] + B[4] * w[1] + B[7] * w[2];
                const double bz = B[2] * w[0] + B[5] * w[1] + B[8] * w[2];
                const double l = std::sqrt(bx * bx + by * by + bz * bz);
                if (!(l > 0.0)) return false;
                if (depth) *depth = by / l;
                out = ImVec2(center.x + float(bx / l) * radius, center.y + float(bz / l) * radius);   // ekran yukarı = −Z → y = +bz
                return by >= 0.0;
            }
        };

        void DrawNavball(ImDrawList* list, const Navball& nb, const double up[3], const double north[3], float dpi)
        {
            double east[3];
            Cross(north, up, east);
            const float R = nb.radius;
            // Dolgu: kutupsal ızgara, köşe başına renk (gök: yukarı bileşen > 0)
            const int rings = 28, segs = 72;
            const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
            const int vtxCount = (rings + 1) * (segs + 1), idxCount = rings * segs * 6;
            list->PrimReserve(idxCount, vtxCount);
            const ImDrawIdx base = static_cast<ImDrawIdx>(list->_VtxCurrentIdx);
            for (int i = 0; i <= rings; ++i)
            {
                const double rho = double(i) / rings;
                const double z = std::sqrt(std::max(0.0, 1.0 - rho * rho));
                for (int j = 0; j <= segs; ++j)
                {
                    const double phi = 2.0 * Pi * j / segs;
                    const double sx = rho * std::cos(phi), sy = rho * std::sin(phi);
                    // ekran (sx, sy aşağı +) → gövde (x = sx, y = z, z = sy)
                    const double b[3] = { sx, z, sy };
                    double w[3];
                    for (int k = 0; k < 3; ++k) w[k] = nb.B[k * 3] * b[0] + nb.B[k * 3 + 1] * b[1] + nb.B[k * 3 + 2] * b[2];
                    const double e = Dot(w, up);
                    const float shade = float(0.55 + 0.45 * z);
                    ImU32 col;
                    if (e >= 0.0)
                    {
                        const float t = float(std::min(1.0, e));
                        col = IM_COL32(int((30 + 30 * (1 - t)) * shade), int((90 + 60 * (1 - t)) * shade), int((170 + 50 * (1 - t)) * shade), 235);
                    }
                    else
                    {
                        const float t = float(std::min(1.0, -e));
                        col = IM_COL32(int((150 - 40 * t) * shade), int((95 - 30 * t) * shade), int((45 - 15 * t) * shade), 235);
                    }
                    list->PrimWriteVtx(ImVec2(nb.center.x + float(sx) * R, nb.center.y + float(sy) * R), uv, col);
                }
            }
            for (int i = 0; i < rings; ++i)
                for (int j = 0; j < segs; ++j)
                {
                    const ImDrawIdx a = ImDrawIdx(base + i * (segs + 1) + j), b = ImDrawIdx(a + 1), c = ImDrawIdx(a + segs + 1), d = ImDrawIdx(c + 1);
                    list->PrimWriteIdx(a); list->PrimWriteIdx(b); list->PrimWriteIdx(d);
                    list->PrimWriteIdx(a); list->PrimWriteIdx(d); list->PrimWriteIdx(c);
                }

            auto polyline = [&](auto dirAt, int n, ImU32 col, float width) {
                ImVec2 prev{};
                bool havePrev = false;
                for (int i = 0; i <= n; ++i)
                {
                    double w[3];
                    dirAt(i, w);
                    ImVec2 p;
                    const bool ok = nb.Project(w, p);
                    if (ok && havePrev) list->AddLine(prev, p, col, width);
                    prev = p;
                    havePrev = ok;
                }
            };
            list->PushClipRect(ImVec2(nb.center.x - R, nb.center.y - R), ImVec2(nb.center.x + R, nb.center.y + R), true);
            // Yunuslama basamakları (yükseklik 10°'de bir), ufuk kalın
            for (int el = -80; el <= 80; el += 10)
            {
                const double th = el * Pi / 180.0, c = std::cos(th), s = std::sin(th);
                polyline([&](int i, double w[3]) {
                    const double az = 2.0 * Pi * i / 120.0;
                    for (int k = 0; k < 3; ++k) w[k] = c * (std::cos(az) * north[k] + std::sin(az) * east[k]) + s * up[k];
                }, 120, el == 0 ? IM_COL32(255, 255, 255, 235) : IM_COL32(255, 255, 255, el % 30 == 0 ? 120 : 60), el == 0 ? 2.2f * dpi : 1.0f * dpi);
            }
            // Pusula meridyenleri (30°)
            for (int az = 0; az < 360; az += 30)
            {
                const double a = az * Pi / 180.0;
                polyline([&](int i, double w[3]) {
                    const double th = -Pi / 2 + Pi * i / 60.0;
                    for (int k = 0; k < 3; ++k) w[k] = std::cos(th) * (std::cos(a) * north[k] + std::sin(a) * east[k]) + std::sin(th) * up[k];
                }, 60, IM_COL32(255, 255, 255, az % 90 == 0 ? 110 : 55), 1.0f * dpi);
                // ufuk üzerinde yön etiketi
                double w[3];
                for (int k = 0; k < 3; ++k) w[k] = std::cos(a) * north[k] + std::sin(a) * east[k];
                ImVec2 p;
                double depth = 0.0;
                if (nb.Project(w, p, &depth) && depth > 0.15)
                {
                    char lb[8];
                    if (az == 0) std::snprintf(lb, sizeof lb, "K");
                    else if (az == 90) std::snprintf(lb, sizeof lb, "D");
                    else if (az == 180) std::snprintf(lb, sizeof lb, "G");
                    else if (az == 270) std::snprintf(lb, sizeof lb, "B");
                    else std::snprintf(lb, sizeof lb, "%d", az / 10);
                    const ImVec2 ts = TextSize(lb, 0.8f);
                    SmallText(list, ImVec2(p.x - 0.5f * ts.x, p.y - ts.y - 1.0f), IM_COL32(255, 255, 255, 220), lb);
                }
            }
            list->PopClipRect();
            // Kenar halkası ve yatış ölçeği
            list->AddCircle(nb.center, R, Accent, 96, 2.0f * dpi);
            list->AddCircle(nb.center, R + 5.0f * dpi, AccentDim, 96, 1.0f * dpi);
            for (int a = 0; a < 360; a += 15)
            {
                const float t = float(a * Pi / 180.0), l = (a % 45 == 0 ? 9.0f : 5.0f) * dpi;
                list->AddLine(ImVec2(nb.center.x + std::cos(t) * (R + 5.0f * dpi), nb.center.y + std::sin(t) * (R + 5.0f * dpi)),
                    ImVec2(nb.center.x + std::cos(t) * (R + 5.0f * dpi + l), nb.center.y + std::sin(t) * (R + 5.0f * dpi + l)), AccentDim, 1.0f * dpi);
            }
            // Araç burnu (sabit): W işareti
            const float s = 0.16f * R;
            const ImVec2 c = nb.center;
            const ImVec2 wpts[5] = { ImVec2(c.x - 2.2f * s, c.y), ImVec2(c.x - 1.0f * s, c.y), ImVec2(c.x, c.y + 0.7f * s), ImVec2(c.x + 1.0f * s, c.y), ImVec2(c.x + 2.2f * s, c.y) };
            list->AddPolyline(wpts, 5, IM_COL32(0, 0, 0, 200), 0, 4.5f * dpi);
            list->AddPolyline(wpts, 5, IM_COL32(255, 210, 60, 255), 0, 2.5f * dpi);
            list->AddCircleFilled(c, 2.5f * dpi, IM_COL32(255, 210, 60, 255));
        }

        // ---- LVLH çizimi: hedef merkezde; yatay eksen V-bar (+ ileri), düşey eksen R-bar ya da H-bar ----
        struct LvlhPlot
        {
            ImVec2 a, b;
            double scale;          // m: yarım genişlik
            int verticalAxis;      // 0: R-bar (x), 2: H-bar (z)
            ImVec2 Map(const double r[3]) const
            {
                const float cx = 0.5f * (a.x + b.x), cy = 0.5f * (a.y + b.y);
                const float half = 0.5f * std::min(b.x - a.x, b.y - a.y) - 6.0f;
                return ImVec2(cx + float(r[1] / scale) * half, cy - float(r[verticalAxis] / scale) * half);
            }
        };

        void DrawLvlhPlot(ImDrawList* list, const LvlhPlot& pl, const Nebula::RendezvousGeometry& g, const Nebula::RendezvousStatus& rv,
            const double gainLvlh[3], bool haveGain, const Nebula::RendezvousSettings& cfg, const char* title, float dpi)
        {
            using Nebula::RelativeMotion::CwPropagate;
            Panel(list, pl.a, pl.b, dpi, title);
            list->PushClipRect(pl.a, pl.b, true);
            const float cx = 0.5f * (pl.a.x + pl.b.x), cy = 0.5f * (pl.a.y + pl.b.y);
            const float half = 0.5f * std::min(pl.b.x - pl.a.x, pl.b.y - pl.a.y) - 6.0f;
            // ölçek halkaları (1/4, 1/2, 1)
            for (double f : { 0.25, 0.5, 1.0 }) list->AddCircle(ImVec2(cx, cy), float(f) * half, Fade(AccentDim, 0.55f), 64, 1.0f);
            const ImU32 vertCol = pl.verticalAxis == 0 ? RBarC : HBarC;
            list->AddLine(ImVec2(pl.a.x + 4, cy), ImVec2(pl.b.x - 4, cy), Fade(VBarC, 0.5f), 1.0f);
            list->AddLine(ImVec2(cx, pl.a.y + 16 * dpi), ImVec2(cx, pl.b.y - 4), Fade(vertCol, 0.5f), 1.0f);
            SmallText(list, ImVec2(pl.b.x - 46.0f * dpi, cy + 2.0f), VBarC, "ileri");
            SmallText(list, ImVec2(cx + 4.0f, pl.a.y + 16.0f * dpi), vertCol, pl.verticalAxis == 0 ? "yukarı" : "yan (yörünge normali)");
            char sb[40];
            std::snprintf(sb, sizeof sb, "◯ %s", Distance(pl.scale).c_str());
            SmallText(list, ImVec2(pl.a.x + 6.0f * dpi, pl.b.y - 18.0f * dpi), Muted, sb);
            // Gösterge: hedef merkezde sabit; sarı nokta araç (çizgi: 60 s sonraki yeri), açık mavi eğri itkisiz kalınırsa
            // bir turluk göreli yol, yeşil koni yaklaşma koridoru.
            SmallText(list, ImVec2(pl.a.x + 6.0f * dpi, pl.a.y + 16.0f * dpi), Muted, "merkez: hedef");
            SmallText(list, ImVec2(pl.a.x + 6.0f * dpi, pl.a.y + 30.0f * dpi), IM_COL32(255, 210, 60, 255), "\xE2\x97\x8F sen");
            SmallText(list, ImVec2(pl.a.x + 6.0f * dpi, pl.a.y + 44.0f * dpi), Fade(Prograde, 0.85f), "itkisiz yolun");

            // Yaklaşma koridoru: −V-bar boyunca ±10° (yan görünümde) ve bekleme noktası
            if (pl.verticalAxis == 0 || pl.verticalAxis == 2)
            {
                const double len = std::min(pl.scale, cfg.holdDistance * 1.3);
                const double half10 = std::tan(10.0 * Pi / 180.0) * len;
                const double p0[3] = { 0, 0, 0 }, p1[3] = { half10, -len, half10 }, p2[3] = { -half10, -len, -half10 };
                list->AddLine(pl.Map(p0), pl.Map(p1), Fade(Good, 0.35f), 1.0f);
                list->AddLine(pl.Map(p0), pl.Map(p2), Fade(Good, 0.35f), 1.0f);
                const double hold[3] = { 0, -cfg.holdDistance, 0 };
                const ImVec2 h = pl.Map(hold);
                list->AddCircle(h, 4.0f * dpi, Fade(Good, 0.7f), 12, 1.2f);
            }
            // İtkisiz öngörü (CW, bir tur): mevcut duruma göre sapmalı rota
            if (g.meanMotion > 0.0)
            {
                const double period = 2.0 * Pi / g.meanMotion;
                ImVec2 prev = pl.Map(g.lvlh.r);
                for (int i = 1; i <= 160; ++i)
                {
                    const Nebula::RelativeMotion::State s = CwPropagate(g.meanMotion, g.lvlh, period * i / 160.0);
                    const ImVec2 p = pl.Map(s.r);
                    list->AddLine(prev, p, Fade(Prograde, i < 80 ? 0.85f : 0.4f), 1.4f * dpi);
                    prev = p;
                }
            }
            // Otopilot planı: istenen hızla ara noktaya
            if (haveGain && g.meanMotion > 0.0 && rv.timeToWaypoint > 1.0)
            {
                Nebula::RelativeMotion::State s0 = g.lvlh;
                for (int k = 0; k < 3; ++k) s0.v[k] += gainLvlh[k];
                ImVec2 prev = pl.Map(s0.r);
                for (int i = 1; i <= 80; ++i)
                {
                    const Nebula::RelativeMotion::State s = CwPropagate(g.meanMotion, s0, rv.timeToWaypoint * i / 80.0);
                    const ImVec2 p = pl.Map(s.r);
                    list->AddLine(prev, p, GuidanceC, 1.8f * dpi);
                    prev = p;
                }
            }
            if (rv.phase != Nebula::RendezvousPhase::Off)
            {
                const ImVec2 w = pl.Map(rv.waypoint);
                list->AddRect(ImVec2(w.x - 4 * dpi, w.y - 4 * dpi), ImVec2(w.x + 4 * dpi, w.y + 4 * dpi), GuidanceC, 0, 0, 1.5f * dpi);
            }
            // Hedef (merkez)
            list->AddCircleFilled(ImVec2(cx, cy), 4.0f * dpi, TargetC);
            list->AddCircle(ImVec2(cx, cy), 8.0f * dpi, TargetC, 16, 1.2f * dpi);
            // Araç ve hız oku (60 s)
            const ImVec2 me = pl.Map(g.lvlh.r);
            const double ahead[3] = { g.lvlh.r[0] + 60.0 * g.lvlh.v[0], g.lvlh.r[1] + 60.0 * g.lvlh.v[1], g.lvlh.r[2] + 60.0 * g.lvlh.v[2] };
            list->AddLine(me, pl.Map(ahead), Text, 1.5f * dpi);
            list->AddCircleFilled(me, 4.5f * dpi, IM_COL32(255, 210, 60, 255));
            list->AddCircle(me, 7.0f * dpi, IM_COL32(0, 0, 0, 200), 16, 1.0f);
            list->PopClipRect();
        }

        // Bir eşleştirme satırı: etiket, değerler, sapma çubuğu
        void MatchRow(ImDrawList* list, ImVec2& at, float width, const char* label, const std::string& mine, const std::string& theirs,
            double error, double tolerance, float dpi)
        {
            const float lh = ImGui::GetTextLineHeight() * 0.9f + 4.0f * dpi;
            const ImU32 c = std::fabs(error) <= tolerance ? Good : (std::fabs(error) <= 10.0 * tolerance ? Warn : Bad);
            SmallText(list, at, Muted, label);
            SmallText(list, ImVec2(at.x + 0.30f * width, at.y), Text, mine.c_str());
            SmallText(list, ImVec2(at.x + 0.55f * width, at.y), Fade(TargetC, 0.95f), theirs.c_str());
            // çubuk: log ölçekli hata/tolerans
            const float bx = at.x + 0.80f * width, bw = 0.18f * width, by = at.y + 3.0f * dpi, bh = lh - 8.0f * dpi;
            list->AddRect(ImVec2(bx, by), ImVec2(bx + bw, by + bh), Fade(AccentDim, 0.8f), 2.0f, 0, 1.0f);
            const double ratio = std::fabs(error) / std::max(tolerance, 1e-12);
            const float fill = float(std::clamp(ratio <= 1.0 ? 0.25 * ratio : 0.25 + 0.25 * std::log10(ratio), 0.0, 1.0));
            list->AddRectFilled(ImVec2(bx + 1, by + 1), ImVec2(bx + 1 + (bw - 2) * fill, by + bh - 1), c, 2.0f);
            list->AddLine(ImVec2(bx + 0.25f * bw, by - 1), ImVec2(bx + 0.25f * bw, by + bh + 1), Text, 1.0f);
            at.y += lh;
        }
    }

    void DrawPilotHud(ImDrawList* list, ImVec2 origin, ImVec2 size, const Nebula::Scene& scene, const FrameContext& frame,
        const Nebula::PilotAssist& pilot, double physicsTime, float dpi, float leftTop, CockpitDisplays* cockpit)
    {
        const bool inCockpit = cockpit && cockpit->active;
        if (cockpit) cockpit->timelineRect[2] = 0.0f;
        using namespace Nebula;
        const Entity* vehicle = scene.Find(pilot.vehicle);
        if (!vehicle || !pilot.Orbit().valid || size.x < 2.0f || size.y < 2.0f) return;
        list->PushClipRect(origin, ImVec2(origin.x + size.x, origin.y + size.y), true);
        const OrbitSummary& orbit = pilot.Orbit();
        const RendezvousGeometry& geo = pilot.Geometry();
        const RendezvousStatus& rv = pilot.Rendezvous();
        const Entity* target = scene.Find(pilot.target);
        double rOrb[3], vOrb[3];
        pilot.OrbitVectors(rOrb, vOrb);
        double B[9];
        BodyMatrix(vehicle->transform.rotationDeg, B);

        // Dönme hızı kestirimi (gövde ekseni, rad/s)
        double omega[3] = { 0, 0, 0 };
        {
            RateMemory& m = Rates()[pilot.vehicle];
            const double dt = physicsTime - m.time;
            if (m.valid && dt > 1e-4 && dt < 1.0)
            {
                // ΔR = R₀ᵀ R₁ (gövde çerçevesinde), ω ≈ vee(ΔR − ΔRᵀ) / (2 dt)
                double d[9];
                for (int i = 0; i < 3; ++i)
                    for (int j = 0; j < 3; ++j)
                        d[i * 3 + j] = m.R[0 * 3 + i] * B[0 * 3 + j] + m.R[1 * 3 + i] * B[1 * 3 + j] + m.R[2 * 3 + i] * B[2 * 3 + j];
                m.omega[0] = 0.5 * (d[7] - d[5]) / dt;
                m.omega[1] = 0.5 * (d[2] - d[6]) / dt;
                m.omega[2] = 0.5 * (d[3] - d[1]) / dt;
            }
            if (dt != 0.0 || !m.valid)
            {
                std::copy(B, B + 9, m.R);
                m.time = physicsTime;
                m.valid = true;
            }
            std::copy(m.omega, m.omega + 3, omega);
        }

        // Yerel ufuk çerçevesi: yukarı = yerel düşey (basık cisimde elipsoit normali, PilotAssist); kuzey = cismin kutbunun
        // ufka izdüşümü (kutup bilinmiyorsa yörünge normali)
        double up[3] = { orbit.up[0], orbit.up[1], orbit.up[2] }, north[3] = { 0, 1, 0 };
        if (!Normalize(up)) { up[0] = rOrb[0]; up[1] = rOrb[1]; up[2] = rOrb[2]; Normalize(up); }
        {
            double h[3];
            Cross(rOrb, vOrb, h);
            // kutup: eğim hesabındaki gibi motor bilmiyor; burada sahne +Y (dönen çerçevede kutba yakın) ve yörünge normali
            double pole[3] = { 0, 1, 0 };
            double p[3];
            const double pu = Dot(pole, up);
            for (int k = 0; k < 3; ++k) p[k] = pole[k] - pu * up[k];
            if (!Normalize(p))
            {
                const double hu = Dot(h, up);
                for (int k = 0; k < 3; ++k) p[k] = h[k] - hu * up[k];
                if (!Normalize(p)) { p[0] = 1; p[1] = 0; p[2] = 0; }
            }
            std::copy(p, p + 3, north);
        }

        // ================= 3B katman =================
        if (!frame.orthographic)
        {
            Projector pr{ origin, size, &frame };
            pr.tanY = std::tan(0.5 * frame.fovYRadians);
            pr.tanX = pr.tanY * frame.aspect;
            // Plan varış noktası (rota tüneli ve sapma yolu sahnede 3B çizilir: SceneView, Orbital/RouteTube.h)
            const TransferPlan& plan = pilot.Plan();
            if (plan.route.size() > 1)
            {
                ImVec2 a;
                if (pr.Point(plan.arrivalPoint, a)) Symbol(list, a, 8, ManeuverC, 6.0f * dpi, dpi);
            }
            // Hedef çerçevesi ve LVLH basamakları (hedeften araca: V-bar, H-bar, R-bar)
            if (target)
            {
                ImVec2 s;
                if (pr.Point(target->transform.position, s))
                {
                    const float r = 16.0f * dpi, l = 6.0f * dpi, w = 2.0f * dpi;
                    const ImVec2 c[4] = { ImVec2(s.x - r, s.y - r), ImVec2(s.x + r, s.y - r), ImVec2(s.x + r, s.y + r), ImVec2(s.x - r, s.y + r) };
                    const float sx[4] = { 1, -1, -1, 1 }, sy[4] = { 1, 1, -1, -1 };
                    for (int i = 0; i < 4; ++i)
                    {
                        list->AddLine(c[i], ImVec2(c[i].x + sx[i] * l, c[i].y), TargetC, w);
                        list->AddLine(c[i], ImVec2(c[i].x, c[i].y + sy[i] * l), TargetC, w);
                    }
                }
                if (geo.valid && Len(geo.lvlh.r) < 200000.0)
                {
                    const Geometry::DVec3 T = target->transform.position;
                    const double* X = geo.axes; const double* Y = geo.axes + 3; const double* Z = geo.axes + 6;
                    const double* d = geo.lvlh.r;
                    const Geometry::DVec3 p1{ T.x + Y[0] * d[1], T.y + Y[1] * d[1], T.z + Y[2] * d[1] };
                    const Geometry::DVec3 p2{ p1.x + Z[0] * d[2], p1.y + Z[1] * d[2], p1.z + Z[2] * d[2] };
                    const Geometry::DVec3 p3{ p2.x + X[0] * d[0], p2.y + X[1] * d[0], p2.z + X[2] * d[0] };
                    auto seg = [&](const Geometry::DVec3& a, const Geometry::DVec3& b, ImU32 col, const std::string& label) {
                        ImVec2 sa, sb;
                        if (!pr.Point(a, sa) || !pr.Point(b, sb)) return;
                        // Uzaklığa bağlı ayrıntı: ekranda 3 px'ten kısa basamak çizilmez; yazı yalnız basamak yazının yarısından
                        // uzunsa (uzakta üç basamağın yazısı tek noktada üst üste biner).
                        const float len = std::hypot(sb.x - sa.x, sb.y - sa.y);
                        if (len < 3.0f * dpi) return;
                        list->AddLine(sa, sb, IM_COL32(0, 0, 0, 150), 4.0f * dpi);
                        list->AddLine(sa, sb, col, 2.0f * dpi);
                        if (len < 0.5f * ImGui::CalcTextSize(label.c_str()).x) return;
                        const ImVec2 m(0.5f * (sa.x + sb.x), 0.5f * (sa.y + sb.y));
                        SmallText(list, ImVec2(m.x + 4.0f * dpi, m.y - 14.0f * dpi), col, label.c_str());
                    };
                    seg(T, p1, VBarC, (d[1] >= 0 ? "ileride " : "geride ") + Distance(std::fabs(d[1])));
                    seg(p1, p2, HBarC, (d[2] >= 0 ? "normal+ " : "normal− ") + Distance(std::fabs(d[2])));
                    seg(p2, p3, RBarC, (d[0] >= 0 ? "üstte " : "altta ") + Distance(std::fabs(d[0])));
                }
            }
            // Ekran yön işaretleri (aracın çevresinde): ileri/geri, göreli hız, manevra, güdüm
            double dir[3];
            if (pilot.VelocityDirection(dir))
            {
                ImVec2 p;
                if (pr.Direction(dir, p)) Symbol(list, p, 0, Prograde, 8.0f * dpi, dpi);
                const double back[3] = { -dir[0], -dir[1], -dir[2] };
                if (pr.Direction(back, p)) Symbol(list, p, 1, Prograde, 8.0f * dpi, dpi);
            }
            if (pilot.Relative().valid && pilot.Relative().speed > 0.01)
            {
                const double* v = pilot.Relative().v;   // hedefin hızı − aracın hızı: göreli hızı sıfırlama yönü
                ImVec2 p;
                if (pr.Direction(v, p)) Symbol(list, p, 1, TargetC, 7.0f * dpi, dpi);
                const double fwd[3] = { -v[0], -v[1], -v[2] };   // hedefe göre ileri
                if (pr.Direction(fwd, p)) Symbol(list, p, 0, TargetC, 7.0f * dpi, dpi);
            }
            if (plan.phase == PlanPhase::Transfer && Len(plan.dv) > 1e-2)
            {
                ImVec2 p;
                if (pr.Direction(plan.dv, p)) Symbol(list, p, 2, ManeuverC, 8.0f * dpi, dpi);
            }
            if (Len(rv.velocityToGain) > 0.0)
            {
                ImVec2 p;
                if (pr.Direction(rv.velocityToGain, p)) Symbol(list, p, 9, GuidanceC, 8.0f * dpi, dpi);
            }
            // Yerberi ve yeröte işaretleri (aracın yörüngesi çizgi olarak çizilmez; Orbital/OrbitSelection): eşkenar dörtgen,
            // irtifa ve kalan süre. Cismin arkasında kalan işaret soluk (gözden noktaya doğru parçası küreyi keser).
            if (orbit.gm > 0.0)
            {
                const double eye[3] = { frame.origin.x, frame.origin.y, frame.origin.z };
                // Ayrıntı uzaklığa bağlı (etiket çakışmasın): yerberi ile yeröte ekranda ApsisLabelPx'ten yakınsa yalnız
                // işaret, ApsisMarkPx'ten yakınsa hiçbiri (yörünge birkaç piksele inmiş; etiketler cismin adını örter).
                auto screenOf = [&](double radius, double sign, ImVec2& sp) {
                    if (!std::isfinite(radius) || radius <= 0.0) return false;
                    double w[3];
                    for (int k = 0; k < 3; ++k) w[k] = orbit.bodyCenter[k] + sign * radius * orbit.periapsisDir[k];
                    return pr.Point(Geometry::DVec3{ w[0], w[1], w[2] }, sp);
                };
                int detail = 2;
                {
                    // Yörüngenin ekrandaki boyu: iki apsis görünüyorsa aralarındaki uzaklık; çember yörüngede (tek işaret)
                    // cismin merkezine uzaklığın iki katı.
                    ImVec2 a, b, c;
                    const bool hasA = screenOf(orbit.periapsisRadius, 1.0, a);
                    const bool hasB = orbit.eccentricity > 1e-4 && screenOf(orbit.apoapsisRadius, -1.0, b);
                    float extent = -1.0f;
                    if (hasA && hasB) extent = std::hypot(a.x - b.x, a.y - b.y);
                    else if (hasA && pr.Point(Geometry::DVec3{ orbit.bodyCenter[0], orbit.bodyCenter[1], orbit.bodyCenter[2] }, c))
                        extent = 2.0f * std::hypot(a.x - c.x, a.y - c.y);
                    const float ApsisLabelPx = 160.0f * dpi, ApsisMarkPx = 24.0f * dpi;
                    if (extent >= 0.0f) detail = extent < ApsisMarkPx ? 0 : (extent < ApsisLabelPx ? 1 : 2);
                }
                auto apsis = [&](double radius, double sign, const char* name, double altitude, double toGo) {
                    if (!std::isfinite(radius) || radius <= 0.0 || detail == 0) return;
                    double w[3];
                    for (int k = 0; k < 3; ++k) w[k] = orbit.bodyCenter[k] + sign * radius * orbit.periapsisDir[k];
                    ImVec2 sp;
                    if (!pr.Point(Geometry::DVec3{ w[0], w[1], w[2] }, sp)) return;
                    // Gizlenme: göz E, nokta P, merkez C, yarıçap R; |E + t(P − E) − C| = R, 0 < t < 1 kökü varsa arkada.
                    double d[3], m[3];
                    for (int k = 0; k < 3; ++k) { d[k] = w[k] - eye[k]; m[k] = eye[k] - orbit.bodyCenter[k]; }
                    const double A = Dot(d, d), Bq = 2.0 * Dot(m, d), Cq = Dot(m, m) - orbit.bodyRadius * orbit.bodyRadius;
                    const double disc = Bq * Bq - 4.0 * A * Cq;
                    bool hidden = false;
                    if (disc > 0.0 && A > 0.0)
                    {
                        const double t0 = (-Bq - std::sqrt(disc)) / (2.0 * A);
                        hidden = t0 > 0.0 && t0 < 1.0;
                    }
                    const ImU32 col = hidden ? Fade(Prograde, 0.35f) : Prograde;
                    const float k = 6.0f * dpi;
                    const ImVec2 q[4] = { ImVec2(sp.x, sp.y - k), ImVec2(sp.x + k, sp.y), ImVec2(sp.x, sp.y + k), ImVec2(sp.x - k, sp.y) };
                    list->AddQuad(q[0], q[1], q[2], q[3], IM_COL32(0, 0, 0, 160), 4.0f * dpi);
                    list->AddQuad(q[0], q[1], q[2], q[3], col, 1.8f * dpi);
                    if (detail < 2) return;
                    // Araç apsisin üstündeyse (ekranda 60 px'ten yakın) yazıyı aracın adı taşır: üst üste binmesin.
                    ImVec2 vs;
                    if (vehicle && pr.Point(vehicle->transform.position, vs) && std::hypot(vs.x - sp.x, vs.y - sp.y) < 60.0f * dpi) return;
                    std::string label = std::string(name) + " " + Distance(altitude);
                    if (std::isfinite(toGo)) label += "  T−" + Clock(toGo);
                    SmallText(list, ImVec2(sp.x + k + 4.0f * dpi, sp.y - 7.0f * dpi), col, label.c_str());
                };
                apsis(orbit.periapsisRadius, 1.0, "Pe", orbit.periapsisAltitude, orbit.timeToPeriapsis);
                if (orbit.eccentricity > 1e-4) apsis(orbit.apoapsisRadius, -1.0, "Ap", orbit.apoapsisAltitude, orbit.timeToApoapsis);
            }
        }

        // ================= Göstergeler: ekranın sol ve sağ kenar sütunları (HudDock) =================
        // Her gösterge bağımsız: sütundan yükseklik ister, sığmazsa çizilmez. Yerleşim aracın bileşeninden
        // (VehicleComponent::hudLeft/hudRight), yoksa varsayılan: solda ufuk ve yörünge eşleştirme, sağda yörünge özeti,
        // hedefe göre konum ve kenetlenme.
        HudDock dock(origin, size, dpi, leftTop, origin.y + 44.0f * dpi);
        const float pad = 10.0f * dpi;
        const Nebula::RendezvousSettings& cfg = pilot.RendezvousConfig();

        // ---- Ufuk: seyir küresi, yönelim açıları, irtifa ve dikey hız bantları, dönme hızı ----
        // ---- PFD (birincil uçuş ekranı): Orion PFD düzeni (AIAA 2010-8062 Şekil 2, Tablo 1; NTRS 20110013203): ortada ADI
        // küresi; dönme hızları ve yönelim hataları kürenin üstünde (yatış), sağında (yunuslama) ve altında (sapma) dereceli
        // çubuklarda; hata iğnesi macenta (komut), hız çubuğu yeşil; solda hız, sağda irtifa bandı ve irtifa hızı; üstte
        // AUTO/MANUAL ve güdüm kipi. Gövde eksenleri: burun +Y (yatış Y, yunuslama X, sapma Z).
        auto gaugeAttitude = [&](HudSide side) {
            const float W = dock.Width();
            const float tw = 66.0f * dpi, tg = 22.0f * dpi;
            const float textH = 84.0f * dpi, rowH = 15.0f * dpi;
            float R = std::clamp(std::min(0.085f * size.y, 0.5f * (W - 2.0f * pad) - tw - tg), 40.0f * dpi, 84.0f * dpi);
            if (inCockpit) R = std::max(36.0f * dpi, std::min(R, 0.5f * (dock.Remaining(side) - textH - 34.0f * dpi - 2.0f * rowH - 8.0f * dpi)));
            const Nebula::AttitudeMode shown = pilot.DisplayMode(scene);
            // Kokpitte açıklama satırları yok (ekran birimi yüksekliği sınırlı; kip adı üst satırda).
            const std::vector<std::string> about = inCockpit ? std::vector<std::string>{} : WrapText(AttitudeModeDescription(shown), 0.85f, W - 2.0f * pad);
            const float h = textH + 2.0f * R + 34.0f * dpi + 2.0f * rowH + 8.0f * dpi + float(about.size()) * 14.0f * dpi + (about.empty() ? 0.0f : 6.0f * dpi);
            ImVec2 a; float w;
            if (!dock.Take(side, h, a, w)) return;
            Panel(list, a, ImVec2(a.x + w, a.y + h), dpi, "PFD · BİRİNCİL UÇUŞ");
            const float cx = a.x + 0.5f * w;
            const Nebula::Entity* craft = scene.Find(pilot.vehicle);
            const Nebula::VehicleComponent* vc = craft && craft->vehicle ? &*craft->vehicle : nullptr;
            // Üst sıra: AUTO/MANUAL kutusu, güdüm kipi, bayraklar
            {
                const bool manual = shown == Nebula::AttitudeMode::Manual || (vc && vc->command.HasRotate());
                const char* am = manual ? "MANUAL" : "AUTO";
                const ImVec2 ts = TextSize(am, 0.85f);
                const ImVec2 b0(a.x + pad, a.y + 19.0f * dpi), b1(b0.x + ts.x + 10.0f * dpi, b0.y + ts.y + 4.0f * dpi);
                const ImU32 col = manual ? Warn : Good;
                list->AddRect(b0, b1, col, 3.0f * dpi, 0, 1.2f * dpi);
                SmallText(list, ImVec2(b0.x + 5.0f * dpi, b0.y + 2.0f * dpi), col, am);
                char b[160];
                const bool fine = vc && vc->fineControl;
                const bool docked = vc && vc->matedTo != Nebula::InvalidEntity;
                std::snprintf(b, sizeof b, "%s%s%s", AttitudeModeName(shown), fine ? " · hassas (Caps)" : "", docked ? " · KENETLİ (G)" : "");
                SmallText(list, ImVec2(b1.x + 8.0f * dpi, b0.y + 2.0f * dpi), Accent, b);
            }
            Navball nb{ ImVec2(cx, a.y + textH + R), R, {} };
            std::copy(B, B + 9, nb.B);
            DrawNavball(list, nb, up, north, dpi);
            {
                auto mark = [&](const double wv[3], int style, ImU32 col) {
                    ImVec2 p;
                    double ww[3] = { wv[0], wv[1], wv[2] };
                    if (!Normalize(ww)) return;
                    if (nb.Project(ww, p)) Symbol(list, p, style, col, 0.075f * R, dpi);
                };
                double v[3] = { vOrb[0], vOrb[1], vOrb[2] };
                if (pilot.VelocityDirection(v)) { mark(v, 0, Prograde); const double b[3] = { -v[0], -v[1], -v[2] }; mark(b, 1, Prograde); }
                double hn[3];
                Cross(rOrb, vOrb, hn);
                if (Normalize(hn)) { mark(hn, 3, NormalC); const double an[3] = { -hn[0], -hn[1], -hn[2] }; mark(an, 4, NormalC); }
                mark(up, 5, RadialC);
                { const double dn[3] = { -up[0], -up[1], -up[2] }; mark(dn, 6, RadialC); }
                if (pilot.Relative().valid)
                {
                    mark(pilot.Relative().r, 7, TargetC);
                    const double* rr = pilot.Relative().r;
                    const double away[3] = { -rr[0], -rr[1], -rr[2] };
                    mark(away, 8, TargetC);
                }
                if (pilot.Plan().phase == PlanPhase::Transfer && Len(pilot.Plan().dv) > 1e-2) mark(pilot.Plan().dv, 2, ManeuverC);
                if (Len(rv.velocityToGain) > 0.0) mark(rv.velocityToGain, 9, GuidanceC);
            }
            // Yön, yunuslama, yatış (yerel ufka göre)
            {
                const double nose[3] = { B[1], B[4], B[7] }, top[3] = { -B[2], -B[5], -B[8] }, right[3] = { B[0], B[3], B[6] };
                double east[3];
                Cross(north, up, east);
                const double pitch = std::asin(std::clamp(Dot(nose, up), -1.0, 1.0)) * 180.0 / Pi;
                const double* hd = std::fabs(pitch) > 80.0 ? top : nose;
                double heading = std::atan2(Dot(hd, east), Dot(hd, north)) * 180.0 / Pi;
                if (heading < 0.0) heading += 360.0;
                const double roll = std::atan2(-Dot(right, up), Dot(std::fabs(pitch) > 80.0 ? nose : top, up)) * 180.0 / Pi;
                char b[160];
                std::snprintf(b, sizeof b, "YÖN %03.0f°  YUNUS %+05.1f°  YATIŞ %+05.1f°", heading, pitch, roll);
                const ImVec2 ts = TextSize(b, 0.9f);
                BigText(list, ImVec2(cx - 0.5f * ts.x, a.y + 40.0f * dpi), Text, b, 0.9f);
            }
            // Dönme hızı ve yönelim hatası çubukları. Hız ölçeği ±2 × en büyük manevra hızı (Orion ±1°/s), hata ölçeği ±15°
            // (Orion yatış hata iğnesi aralığı, NTRS 20110013203); ölü bant sarı çentiklerle.
            double phi[3] = { 0, 0, 0 };
            const bool hasErr = pilot.AttitudeError(B, phi);
            const double rateScale = std::max(0.5, (vc ? 2.0 * vc->spec.maxRate : 0.2) * 180.0 / Pi);
            constexpr double ErrScale = 15.0;
            auto rateBar = [&](ImVec2 c, float len, bool horizontal, int axis, const char* label) {
                const float th = 8.0f * dpi;
                const ImVec2 p0 = horizontal ? ImVec2(c.x - 0.5f * len, c.y - 0.5f * th) : ImVec2(c.x - 0.5f * th, c.y - 0.5f * len);
                const ImVec2 p1 = horizontal ? ImVec2(c.x + 0.5f * len, c.y + 0.5f * th) : ImVec2(c.x + 0.5f * th, c.y + 0.5f * len);
                list->AddRectFilled(p0, p1, IM_COL32(0, 0, 0, 170), 2.0f);
                list->AddRect(p0, p1, AccentDim, 2.0f);
                auto at = [&](double f) {   // f ∈ [−1, 1] → ekran (yatayda sağ +, dikeyde yukarı +)
                    const float t = float(std::clamp(f, -1.0, 1.0)) * 0.5f * len;
                    return horizontal ? ImVec2(c.x + t, c.y) : ImVec2(c.x, c.y - t);
                };
                for (int i = -2; i <= 2; ++i)
                {
                    const ImVec2 q = at(0.5 * i);
                    const float tl = (i == 0 ? 1.0f : 0.5f) * th;
                    if (horizontal) list->AddLine(ImVec2(q.x, c.y - 0.5f * th - (i == 0 ? 2.0f : 0.0f)), ImVec2(q.x, c.y - 0.5f * th + tl), Text, 1.0f);
                    else list->AddLine(ImVec2(c.x - 0.5f * th - (i == 0 ? 2.0f : 0.0f), q.y), ImVec2(c.x - 0.5f * th + tl, q.y), Text, 1.0f);
                }
                const double degs = omega[axis] * 180.0 / Pi;
                const ImVec2 z = at(0.0), r = at(degs / rateScale);
                const ImU32 rc = std::fabs(degs) < 0.05 * rateScale ? Good : (std::fabs(degs) < 0.6 * rateScale ? Warn : Bad);
                if (horizontal) list->AddRectFilled(ImVec2(std::min(z.x, r.x), c.y - 2.0f * dpi), ImVec2(std::max(z.x, r.x), c.y + 2.0f * dpi), rc);
                else list->AddRectFilled(ImVec2(c.x - 2.0f * dpi, std::min(z.y, r.y)), ImVec2(c.x + 2.0f * dpi, std::max(z.y, r.y)), rc);
                if (vc && vc->spec.holdDeadband[axis] > 0.0)
                    for (int sgn = -1; sgn <= 1; sgn += 2)
                    {
                        const ImVec2 q = at(sgn * vc->spec.holdDeadband[axis] * 180.0 / Pi / ErrScale);
                        if (horizontal) list->AddLine(ImVec2(q.x, c.y + 0.5f * th), ImVec2(q.x, c.y + 0.5f * th + 4.0f * dpi), Warn, 1.5f * dpi);
                        else list->AddLine(ImVec2(c.x + 0.5f * th, q.y), ImVec2(c.x + 0.5f * th + 4.0f * dpi, q.y), Warn, 1.5f * dpi);
                    }
                if (hasErr)
                {
                    // Macenta hata iğnesi (sinek-yönü: hatayı gidermek için dönülecek yön), ölçek dışında uçta.
                    const ImVec2 q = at(phi[axis] * 180.0 / Pi / ErrScale);
                    const ImU32 mag = IM_COL32(255, 80, 230, 250);
                    const float k = 5.0f * dpi;
                    if (horizontal) list->AddTriangleFilled(ImVec2(q.x, c.y + 0.5f * th), ImVec2(q.x - k, c.y + 0.5f * th + 1.6f * k), ImVec2(q.x + k, c.y + 0.5f * th + 1.6f * k), mag);
                    else list->AddTriangleFilled(ImVec2(c.x + 0.5f * th, q.y), ImVec2(c.x + 0.5f * th + 1.6f * k, q.y - k), ImVec2(c.x + 0.5f * th + 1.6f * k, q.y + k), mag);
                }
                const ImVec2 ls = TextSize(label, 0.75f);
                if (horizontal) BigText(list, ImVec2(c.x - 0.5f * len - ls.x - 4.0f * dpi, c.y - 0.5f * ls.y), Muted, label, 0.75f);
                else BigText(list, ImVec2(c.x - 0.5f * ls.x, c.y - 0.5f * len - ls.y - 2.0f * dpi), Muted, label, 0.75f);
            };
            rateBar(ImVec2(cx, nb.center.y - R - 12.0f * dpi), 1.6f * R, true, 1, "YAT");
            rateBar(ImVec2(cx + R + 11.0f * dpi, nb.center.y), 1.6f * R, false, 0, "YUN");
            rateBar(ImVec2(cx, nb.center.y + R + 12.0f * dpi), 1.6f * R, true, 2, "SAP");
            // Bantlar: solda hız (yörünge hızı, yüzey çerçevesinde yüzey hızı), sağda irtifa; irtifa hızı bandın altında.
            const double vertical = Dot(vOrb, up);
            // Yakın yörüngede yüzeyden irtifa, uzakta merkeze uzaklık (OrbitSelection::UsesAltitude).
            const double distance = std::sqrt(Dot(rOrb, rOrb));
            const bool nearBody = Nebula::OrbitSelection::UsesAltitude(distance, orbit.bodyRadius);
            const double height = nearBody ? orbit.altitude : distance;
            const std::string altitudeLabel = std::string(nearBody ? "İRTİFA" : "UZAKLIK") + (orbit.body.empty() ? "" : " · " + orbit.body);
            {
                const float th = 2.0f * R;
                const double speed = orbit.surfaceFrame ? orbit.surfaceSpeed : orbit.orbitalSpeed;
                Tape(list, ImVec2(cx - R - tg - tw, nb.center.y - 0.5f * th), ImVec2(cx - R - tg, nb.center.y + 0.5f * th),
                    speed, orbit.surfaceFrame ? "HIZ m/s (yüzey)" : "HIZ m/s", "%.0f", dpi, false);
                Tape(list, ImVec2(cx + R + tg, nb.center.y - 0.5f * th), ImVec2(cx + R + tg + tw, nb.center.y + 0.5f * th),
                    height, altitudeLabel.c_str(), height >= 10000.0 ? "%.1f km" : "%.0f m", dpi, true);
            }
            // Sayısal satırlar: gövde dönme hızları, irtifa hızı, eksenel ivme (Orion: 10 g sarı, 12 g kırmızı sınır)
            {
                float y = nb.center.y + R + 26.0f * dpi;
                char b[200];
                std::snprintf(b, sizeof b, "ω  yatış %+.3f   yunus %+.3f   sapma %+.3f °/s", omega[1] * 180.0 / Pi, omega[0] * 180.0 / Pi, omega[2] * 180.0 / Pi);
                SmallText(list, ImVec2(a.x + pad, y), Muted, b);
                y += rowH;
                double g = 0.0;
                if (vc && craft && craft->rigidBody && craft->rigidBody->mass > 0.0)
                    g = std::sqrt(vc->appliedForce[0] * vc->appliedForce[0] + vc->appliedForce[1] * vc->appliedForce[1] + vc->appliedForce[2] * vc->appliedForce[2])
                        / craft->rigidBody->mass / 9.80665;
                std::snprintf(b, sizeof b, "Ḣ %+.1f m/s   ivme %.2f g", vertical, g);
                SmallText(list, ImVec2(a.x + pad, y), g >= 12.0 ? Bad : (g >= 10.0 ? Warn : Muted), b);
                if (hasErr)
                {
                    std::snprintf(b, sizeof b, "hata %.1f°", std::sqrt(phi[0] * phi[0] + phi[1] * phi[1] + phi[2] * phi[2]) * 180.0 / Pi);
                    const ImVec2 ts = TextSize(b, 0.85f);
                    SmallText(list, ImVec2(a.x + w - pad - ts.x, y), IM_COL32(255, 80, 230, 250), b);
                }
                y += rowH + 4.0f * dpi;
                for (const std::string& line : about)
                {
                    SmallText(list, ImVec2(a.x + pad, y), Muted, line.c_str());
                    y += 14.0f * dpi;
                }
            }
        };

        // ---- Yörünge ve hedef özeti ----
        auto gaugeOrbit = [&](HudSide side) {
            std::vector<std::pair<std::string, ImU32>> lines;
            char b[200];
            std::snprintf(b, sizeof b, "%s yörüngesi   Pe %s   Ap %s", orbit.body.c_str(), Distance(orbit.periapsisAltitude).c_str(),
                orbit.apoapsisAltitude == HUGE_VAL ? "kaçış" : Distance(orbit.apoapsisAltitude).c_str());
            lines.emplace_back(b, Text);
            // Referanslar: Pe/Ap yörünge yarıçapı eksi ekvator yarıçapı (basık cisim) ya da ortalama yarıçap; irtifa jeodezik.
            std::snprintf(b, sizeof b, "Pe / Ap: %s yüzeyinden (%s yarıçapına göre)", orbit.body.c_str(), orbit.ellipsoid ? "ekvator" : "ortalama");
            lines.emplace_back(b, Fade(Muted, 0.8f));
            std::snprintf(b, sizeof b, "i %.2f°   e %.4f   v %.1f m/s   yüzey %.1f m/s", orbit.inclinationDeg, orbit.eccentricity, orbit.orbitalSpeed, orbit.surfaceSpeed);
            lines.emplace_back(b, Muted);
            if (target)
            {
                std::snprintf(b, sizeof b, "HEDEF  %s", target->marker && !target->marker->label.empty() ? target->marker->label.c_str() : target->name.c_str());
                lines.emplace_back(b, TargetC);
                const RelativeState& r = pilot.Relative();
                if (r.valid)
                {
                    std::snprintf(b, sizeof b, "uzaklık %s   göreli %.2f m/s   kapanma %+.2f m/s", Distance(r.distance).c_str(), r.speed, r.closingSpeed);
                    lines.emplace_back(b, Text);
                    if (r.closingSpeed > 0.0 && r.distance < 50000.0)
                    {
                        std::snprintf(b, sizeof b, "en yakın uzaklık %s, %s sonra", Distance(r.closestDistance).c_str(), Clock(r.closestTime).c_str());
                        lines.emplace_back(b, Muted);
                    }
                }
                const TransferPlan& p = pilot.Plan();
                if (p.phase == PlanPhase::Transfer)
                {
                    const double toBurn = p.departureTime - physicsTime;
                    const char* engine = p.mainEngine ? "ana motor" : "RCS öteleme";
                    if (toBurn > 0.0)
                        std::snprintf(b, sizeof b, "%s%s  %s sonra %s ile Δv %.1f m/s (%.0f s)   varış %s", pilot.assist ? "YARDIM · " : "",
                            PlanKindName(p.kind), Clock(toBurn).c_str(), engine, Len(p.dv), p.burnSeconds, Clock(p.arrivalTime - physicsTime).c_str());
                    else
                        std::snprintf(b, sizeof b, "%s%s  düzeltme Δv %.1f m/s (%s)   varış %s   varışta %.1f m/s", pilot.assist ? "YARDIM · " : "",
                            p.kind == PlanKind::Rendezvous ? "PLAN" : PlanKindName(p.kind), Len(p.dv), engine, Clock(p.arrivalTime - physicsTime).c_str(), Len(p.arrivalDv));
                    lines.emplace_back(b, ManeuverC);
                    if (p.vehicleOffset.valid && p.tubeHalfWidth > 0.0)
                    {
                        // Tünele göre: u radyal (yukarı +), v yanal; sapma yolunun tünelde kalan oranı.
                        size_t in = 0;
                        for (uint8_t f : p.predictedInside) in += f;
                        const double share = p.predictedInside.empty() ? 0.0 : 100.0 * double(in) / double(p.predictedInside.size());
                        const bool inside = RouteTube::Inside(p.vehicleOffset, p.tubeHalfWidth);
                        std::snprintf(b, sizeof b, "TÜNEL  %s  radyal %s %s · yanal %s  (yarı genişlik %s)  öngörü %%%.0f içeride",
                            inside ? "İÇİNDE" : "DIŞINDA", Distance(std::fabs(p.vehicleOffset.u)).c_str(), p.vehicleOffset.u >= 0 ? "yukarı" : "aşağı",
                            Distance(p.vehicleOffset.distance).c_str(), Distance(p.tubeHalfWidth).c_str(), share);
                        lines.emplace_back(b, inside && share > 99.0 ? Good : (inside ? Warn : Bad));
                    }
                }
                else if (p.phase == PlanPhase::Approach)
                {
                    std::snprintf(b, sizeof b, "YANAŞMA  göreli hızı sıfırla %.2f m/s (9)", Len(p.dv));
                    lines.emplace_back(b, ManeuverC);
                }
                if (rv.phase != RendezvousPhase::Off)
                {
                    std::snprintf(b, sizeof b, "OTONOM  %s  ·  %s", RendezvousPhaseName(rv.phase), rv.message.c_str());
                    lines.emplace_back(b, rv.phase == RendezvousPhase::Failed ? Bad : GuidanceC);
                    std::snprintf(b, sizeof b, "ara noktaya %s   v_g %.2f m/s   (%s: durdur)", Clock(rv.timeToWaypoint).c_str(), Len(rv.velocityToGain),
                        Nebula::KeyLayout::KeysText(Nebula::GameAction::Rendezvous).c_str());
                    lines.emplace_back(b, Muted);
                }
                else lines.emplace_back(Nebula::KeyLayout::KeysText(Nebula::GameAction::ManeuverAssist) + " manevra yardımı (" + Nebula::KeyLayout::KeysText(Nebula::GameAction::AssistOff) + " kapat) · " + Nebula::KeyLayout::KeysText(Nebula::GameAction::Rendezvous) + " otonom yanaşma", Muted);
            }
            else lines.emplace_back(Nebula::KeyLayout::KeysText(Nebula::GameAction::NextTarget) + " / " + Nebula::KeyLayout::KeysText(Nebula::GameAction::PreviousTarget) + ": hedef seç", Muted);
            if (!pilot.Notice().empty()) lines.emplace_back(pilot.Notice(), Warn);
            lines.emplace_back(Nebula::KeyLayout::KeysText(Nebula::GameAction::Sas) + " SAS · 1/2 ileri/geri · 3/4 normal · 5/6 radyal", Fade(Muted, 0.8f));
            lines.emplace_back("7/8 hedef · 9 göreli · 0 manevra · " + Nebula::KeyLayout::KeysText(Nebula::GameAction::Cockpit) + " kokpit · F1 tuşlar", Fade(Muted, 0.8f));
            const float lh = ImGui::GetTextLineHeight() * 0.9f + 3.0f * dpi;
            ImVec2 a; float w;
            if (!dock.Take(side, 20.0f * dpi + lines.size() * lh + 6.0f * dpi, a, w)) return;
            const ImVec2 bb(a.x + w, a.y + 20.0f * dpi + lines.size() * lh + 6.0f * dpi);
            Panel(list, a, bb, dpi, "UÇUŞ · YÖRÜNGE");
            list->PushClipRect(a, bb, true);
            float y = a.y + 20.0f * dpi;
            for (const auto& l : lines) { SmallText(list, ImVec2(a.x + pad, y), l.second, l.first.c_str()); y += lh; }
            list->PopClipRect();
        };

        // ---- Yörünge (üstten): aracın yörünge düzlemine dik bakış (perifokal eksenler; Curtis §2.10). Cisim dolu daire, yörünge
        // r(ν) = p / (1 + e cos ν), yerberi/yeröte işaretleri ve kalan süreleri, aracın konumu ve hız yönü, hedef (aynı cisim).
        auto gaugeOrbitTop = [&](HudSide side) {
            if (orbit.gm <= 0.0) return;
            const float W = dock.Width();
            const float ph = std::min(std::clamp(0.62f * W, 120.0f * dpi, 230.0f * dpi), dock.Remaining(side) - 40.0f * dpi);
            if (ph < 80.0f * dpi) return;
            const float h = 20.0f * dpi + ph + 18.0f * dpi;
            ImVec2 a; float w;
            if (!dock.Take(side, h, a, w)) return;
            const ImVec2 bb(a.x + w, a.y + h);
            Panel(list, a, bb, dpi, "YÖRÜNGE · ÜSTTEN");
            const double* X = orbit.periapsisDir;
            double Y[3];
            Cross(orbit.normal, X, Y);
            const double e = orbit.eccentricity, p = orbit.semiMajorAxis * (1.0 - e * e);
            const double rNow = Len(rOrb);
            // Örnekler (perifokal x, y)
            std::vector<ImVec2> pts;
            std::vector<double> px, py;
            const bool closed = e < 1.0 && orbit.semiMajorAxis > 0.0;
            const double nuMax = closed ? Pi : std::acos(std::clamp(-1.0 / e, -1.0, 1.0)) * 0.98;
            const int N = 240;
            for (int i = 0; i <= N; ++i)
            {
                const double nu = -nuMax + 2.0 * nuMax * i / N;
                const double r = p / (1.0 + e * std::cos(nu));
                if (!closed && (r <= 0.0 || r > 3.0 * rNow)) continue;
                px.push_back(r * std::cos(nu)); py.push_back(r * std::sin(nu));
            }
            double xmin = -orbit.bodyRadius, xmax = orbit.bodyRadius, ymin = -orbit.bodyRadius, ymax = orbit.bodyRadius;
            for (size_t i = 0; i < px.size(); ++i) { xmin = std::min(xmin, px[i]); xmax = std::max(xmax, px[i]); ymin = std::min(ymin, py[i]); ymax = std::max(ymax, py[i]); }
            const ImVec2 c0(a.x + pad, a.y + 22.0f * dpi), c1(bb.x - pad, a.y + 20.0f * dpi + ph);
            const double sx = (c1.x - c0.x) / std::max(xmax - xmin, 1.0), sy = (c1.y - c0.y) / std::max(ymax - ymin, 1.0);
            const double sc = 0.92 * std::min(sx, sy);
            const ImVec2 mid(0.5f * (c0.x + c1.x), 0.5f * (c0.y + c1.y));
            const double ox = 0.5 * (xmin + xmax), oy = 0.5 * (ymin + ymax);
            auto toScreen = [&](double x, double y) { return ImVec2(mid.x + float((x - ox) * sc), mid.y - float((y - oy) * sc)); };
            list->PushClipRect(c0, c1, true);
            const ImVec2 o = toScreen(0.0, 0.0);
            list->AddCircleFilled(o, std::max(2.0f, float(orbit.bodyRadius * sc)), IM_COL32(40, 90, 150, 220), 48);
            list->AddCircle(o, std::max(2.0f, float(orbit.bodyRadius * sc)), RadialC, 48, 1.0f);
            for (size_t i = 0; i < px.size(); ++i) pts.push_back(toScreen(px[i], py[i]));
            if (pts.size() > 1) list->AddPolyline(pts.data(), int(pts.size()), Prograde, closed ? ImDrawFlags_Closed : 0, 1.6f * dpi);
            auto diamond = [&](ImVec2 q, ImU32 col) {
                const float k = 4.5f * dpi;
                list->AddQuadFilled(ImVec2(q.x, q.y - k), ImVec2(q.x + k, q.y), ImVec2(q.x, q.y + k), ImVec2(q.x - k, q.y), col);
            };
            const ImVec2 pe = toScreen(orbit.periapsisRadius, 0.0);
            diamond(pe, Prograde);
            // Etiket işaretin üstünde, panelin içinde kalacak biçimde
            auto label = [&](ImVec2 q, const char* t) {
                const ImVec2 ts = TextSize(t, 0.85f);
                const float x = std::clamp(q.x - 0.5f * ts.x, c0.x + 2.0f * dpi, c1.x - ts.x - 2.0f * dpi);
                SmallText(list, ImVec2(x, q.y - ts.y - 6.0f * dpi), Prograde, t);
            };
            label(pe, "Pe");
            if (closed && e > 1e-4)
            {
                const ImVec2 ap = toScreen(-orbit.apoapsisRadius, 0.0);
                diamond(ap, Prograde);
                label(ap, "Ap");
            }
            // Araç ve hız yönü
            const ImVec2 me = toScreen(Dot(rOrb, X), Dot(rOrb, Y));
            {
                const double vx = Dot(vOrb, X), vy = Dot(vOrb, Y), vl = std::sqrt(vx * vx + vy * vy);
                if (vl > 0.0)
                {
                    const ImVec2 tip(me.x + float(vx / vl) * 14.0f * dpi, me.y - float(vy / vl) * 14.0f * dpi);
                    list->AddLine(me, tip, Text, 1.5f * dpi);
                }
                list->AddCircleFilled(me, 4.0f * dpi, Text);
            }
            if (target && pilot.Relative().valid)
            {
                double rt[3];
                for (int k = 0; k < 3; ++k) rt[k] = rOrb[k] + pilot.Relative().r[k];
                const ImVec2 tq = toScreen(Dot(rt, X), Dot(rt, Y));
                list->AddCircle(tq, 5.0f * dpi, TargetC, 12, 1.6f * dpi);
            }
            list->PopClipRect();
            char b[160];
            std::string pes = "Pe " + Distance(orbit.periapsisAltitude);
            if (std::isfinite(orbit.timeToPeriapsis)) pes += " T−" + Clock(orbit.timeToPeriapsis);
            std::string aps = closed ? "Ap " + Distance(orbit.apoapsisAltitude) + (std::isfinite(orbit.timeToApoapsis) ? " T−" + Clock(orbit.timeToApoapsis) : std::string()) : std::string("kaçış yörüngesi");
            std::snprintf(b, sizeof b, "%s   %s%s", pes.c_str(), aps.c_str(), closed ? ("   tur " + Clock(orbit.period)).c_str() : "");
            SmallText(list, ImVec2(a.x + pad, a.y + 20.0f * dpi + ph + 1.0f * dpi), Muted, b);
        };

        // ---- Hedefe göre konum: LVLH özeti ve yandan/üstten çizim (yörüngede hedef) ya da yüzey hedefi özeti ----
        auto gaugeRelative = [&](HudSide side) {
            if (!target) return;
            if (geo.valid)
            {
                const double* d = geo.lvlh.r;
                {
                    ImVec2 a; float w;
                    if (!dock.Take(side, 62.0f * dpi, a, w)) return;
                    const ImVec2 bb(a.x + w, a.y + 62.0f * dpi);
                    Panel(list, a, bb, dpi, "HEDEFE GÖRE KONUM");
                    char l1[96], l2[96], l3[96];
                    std::snprintf(l1, sizeof l1, "%s %s", Distance(std::fabs(d[0])).c_str(), d[0] >= 0 ? "ÜSTTE" : "ALTTA");
                    std::snprintf(l2, sizeof l2, "%s %s", Distance(std::fabs(d[1])).c_str(), d[1] >= 0 ? "İLERİDE" : "GERİDE");
                    std::snprintf(l3, sizeof l3, "%s %s", Distance(std::fabs(d[2])).c_str(), d[2] >= 0 ? "NORMAL+" : "NORMAL−");
                    const float col = (w - 2.0f * pad) / 3.0f;
                    BigText(list, ImVec2(a.x + pad, a.y + 24.0f * dpi), RBarC, l1, 1.0f);
                    BigText(list, ImVec2(a.x + pad + col, a.y + 24.0f * dpi), VBarC, l2, 1.0f);
                    BigText(list, ImVec2(a.x + pad + 2.0f * col, a.y + 24.0f * dpi), HBarC, l3, 1.0f);
                }
                double gainL[3] = { 0, 0, 0 };
                const bool haveGain = Len(rv.velocityToGain) > 0.0;
                for (int i = 0; i < 3; ++i) gainL[i] = geo.axes[i * 3] * rv.velocityToGain[0] + geo.axes[i * 3 + 1] * rv.velocityToGain[1] + geo.axes[i * 3 + 2] * rv.velocityToGain[2];
                // ölçek: aracın konumu ve CW öngörüsünün yarım turu sığsın
                double extent = std::max({ 20.0, std::fabs(d[0]), std::fabs(d[1]), std::fabs(d[2]) });
                if (geo.meanMotion > 0.0)
                    for (int i = 1; i <= 16; ++i)
                    {
                        const RelativeMotion::State st = RelativeMotion::CwPropagate(geo.meanMotion, geo.lvlh, Pi / geo.meanMotion * i / 16.0);
                        extent = std::max({ extent, std::fabs(st.r[0]), std::fabs(st.r[1]), std::fabs(st.r[2]) });
                    }
                const double scale = NiceCeil(extent * 1.15);
                const float ph = std::min(0.22f * size.y, dock.Width() * 0.62f);
                for (int view = 0; view < 2; ++view)
                {
                    ImVec2 a; float w;
                    if (!dock.Take(side, ph, a, w)) return;
                    LvlhPlot pl{ a, ImVec2(a.x + w, a.y + ph), scale, view == 0 ? 0 : 2 };
                    DrawLvlhPlot(list, pl, geo, rv, gainL, haveGain, cfg, view == 0 ? "HEDEFE GÖRE KONUM: YANDAN" : "HEDEFE GÖRE KONUM: ÜSTTEN", dpi);
                }
            }
            else if (pilot.Orbit().bodyRadius > 0.0)
            {
                // Yörüngede olmayan hedef (yüzeydeki pist, balistik araç): LVLH yerine cismin yüzeyine göre özet.
                // Yükseklik farkı hedefin yerel dikeyinde, uzaklık büyük çember boyunca (ortalama yarıçapta) ölçülür.
                const OrbitSummary& o = pilot.Orbit();
                const double c[3] = { o.bodyCenter[0], o.bodyCenter[1], o.bodyCenter[2] };
                const double pv[3] = { vehicle->transform.position.x - c[0], vehicle->transform.position.y - c[1], vehicle->transform.position.z - c[2] };
                const double pt[3] = { target->transform.position.x - c[0], target->transform.position.y - c[1], target->transform.position.z - c[2] };
                const double lv = Len(pv), lt = Len(pt);
                if (lv <= 0.0 || lt <= 0.0) return;
                const double above = lv - lt;   // küresel: hedefin yarıçapına göre
                const double angle = std::acos(std::clamp(Dot(pv, pt) / (lv * lt), -1.0, 1.0));
                const double ground = angle * o.bodyRadius;
                ImVec2 a; float w;
                if (!dock.Take(side, 62.0f * dpi, a, w)) return;
                const ImVec2 bb(a.x + w, a.y + 62.0f * dpi);
                Panel(list, a, bb, dpi, "HEDEFE GÖRE KONUM  (yüzey hedefi)");
                char l1[96], l2[96];
                std::snprintf(l1, sizeof l1, "%s %s", Distance(std::fabs(above)).c_str(), above >= 0 ? "ÜSTTE" : "ALTTA");
                std::snprintf(l2, sizeof l2, "yüzeyde %s  (%.1f°)", Distance(ground).c_str(), angle * 180.0 / Pi);
                const float col = (w - 2.0f * pad) / 2.0f;
                BigText(list, ImVec2(a.x + pad, a.y + 24.0f * dpi), RBarC, l1, 1.0f);
                BigText(list, ImVec2(a.x + pad + col, a.y + 24.0f * dpi), VBarC, l2, 1.0f);
            }
        };

        // ---- Yörünge parametre eşleştirme (yörüngede hedef) ----
        auto gaugeMatch = [&](HudSide side) {
            if (!target || !geo.valid) return;
            const RelativeMotion::Comparison& c = geo.compare;
            const float lh = ImGui::GetTextLineHeight() * 0.9f + 4.0f * dpi;
            const int rows = 8;
            const float h = (rows + 1) * lh + 30.0f * dpi;
            ImVec2 a; float w;
            if (!dock.Take(side, h, a, w)) return;
            Panel(list, a, ImVec2(a.x + w, a.y + h), dpi, "YÖRÜNGE EŞLEŞTİRME");
            ImVec2 at(a.x + pad, a.y + 22.0f * dpi);
            const float iw = w - 2.0f * pad;
            SmallText(list, ImVec2(at.x + 0.30f * iw, at.y), Muted, "araç");
            SmallText(list, ImVec2(at.x + 0.55f * iw, at.y), Muted, "hedef");
            SmallText(list, ImVec2(at.x + 0.80f * iw, at.y), Muted, "sapma");
            at.y += lh;
            char x1[48], x2[48];
            MatchRow(list, at, iw, "Yerberi", Distance(orbit.periapsisAltitude), Distance(geo.targetPeriapsisAltitude), c.deltaPeriapsis, 1000.0, dpi);
            MatchRow(list, at, iw, "Yeröte", orbit.apoapsisAltitude == HUGE_VAL ? "kaçış" : Distance(orbit.apoapsisAltitude),
                geo.targetApoapsisAltitude == HUGE_VAL ? "kaçış" : Distance(geo.targetApoapsisAltitude), c.deltaApoapsis, 1000.0, dpi);
            std::snprintf(x1, sizeof x1, "%+.0f m", c.deltaSemiMajorAxis);
            MatchRow(list, at, iw, "Δa (+ yavaş)", x1, c.deltaSemiMajorAxis > 0 ? "araç yüksekte" : "araç alçakta", c.deltaSemiMajorAxis, 200.0, dpi);
            std::snprintf(x1, sizeof x1, "%.3f°", orbit.inclinationDeg);
            std::snprintf(x2, sizeof x2, "%.3f°", geo.targetInclinationDeg);
            MatchRow(list, at, iw, "Eğim", x1, x2, orbit.inclinationDeg - geo.targetInclinationDeg, 0.05, dpi);
            std::snprintf(x1, sizeof x1, "%.3f°", c.relativeInclinationDeg);
            std::snprintf(x2, sizeof x2, "düğüm %s", Clock(c.timeToNode).c_str());
            MatchRow(list, at, iw, "Göreli eğim", x1, x2, c.relativeInclinationDeg, 0.05, dpi);
            std::snprintf(x1, sizeof x1, "%+.2f°", c.phaseAngleDeg);
            std::snprintf(x2, sizeof x2, "sıfıra %s", Clock(c.timeToPhaseZero).c_str());
            MatchRow(list, at, iw, "Faz açısı", x1, x2, c.phaseAngleDeg, 0.1, dpi);
            std::snprintf(x1, sizeof x1, "%.1f m/s", c.planeChangeDv);
            MatchRow(list, at, iw, "Düzlem Δv", x1, "düğümde yak", c.planeChangeDv, 0.5, dpi);
            std::snprintf(x1, sizeof x1, "%+.0f m", c.radialOffset);
            MatchRow(list, at, iw, "Radyal fark", x1, c.radialOffset >= 0 ? "araç üstte" : "araç altta", c.radialOffset, 50.0, dpi);
        };

        // ---- Kenetlenme (hedefe 500 m içinde) ----
        auto gaugeDocking = [&](HudSide side) {
            if (!target || !geo.valid) return;
            const double* d = geo.lvlh.r;
            const double range = Len(d);
            if (range >= 500.0) return;
            const float s = std::min(0.22f * size.y, dock.Width());
            ImVec2 a; float w;
            if (!dock.Take(side, s, a, w)) return;
            const ImVec2 bb(a.x + w, a.y + s);
            Panel(list, a, bb, dpi, "KENETLENME");
            const ImVec2 c(0.5f * (a.x + bb.x), 0.5f * (a.y + bb.y) + 6.0f * dpi);
            const float half = 0.5f * s - 22.0f * dpi;
            const double lat = NiceCeil(std::max({ 1.0, std::fabs(d[0]), std::fabs(d[2]) }) * 1.2);
            list->AddLine(ImVec2(c.x - half, c.y), ImVec2(c.x + half, c.y), Fade(HBarC, 0.6f), 1.0f);
            list->AddLine(ImVec2(c.x, c.y - half), ImVec2(c.x, c.y + half), Fade(RBarC, 0.6f), 1.0f);
            const float tol = float(cfg.dockLateralLimit / lat) * half;
            list->AddCircle(c, tol, Good, 32, 1.5f * dpi);
            list->AddCircle(c, half, AccentDim, 48, 1.0f);
            // araç: yatay = normal (z), düşey = radyal (x)
            const ImVec2 me(c.x + float(d[2] / lat) * half, c.y - float(d[0] / lat) * half);
            const ImVec2 ve(me.x + float(geo.lvlh.v[2] * 20.0 / lat) * half, me.y - float(geo.lvlh.v[0] * 20.0 / lat) * half);
            list->AddLine(me, ve, Text, 1.5f * dpi);
            const bool aligned = std::hypot(d[0], d[2]) <= cfg.dockLateralLimit;
            list->AddCircleFilled(me, 5.0f * dpi, aligned ? Good : Warn);
            char b[96];
            std::snprintf(b, sizeof b, "±%s", Distance(lat).c_str());
            SmallText(list, ImVec2(a.x + 8.0f * dpi, bb.y - 18.0f * dpi), Muted, b);
            // kapanma hızı zarfı: |ρ̇| ≤ |a| ρ + |ρ̇_T| (kayma eğimi)
            const double closing = -(d[0] * geo.lvlh.v[0] + d[1] * geo.lvlh.v[1] + d[2] * geo.lvlh.v[2]) / std::max(range, 1e-6);
            const double aSlope = (cfg.glideslopeStartRate - cfg.glideslopeEndRate) / std::max(1.0, cfg.holdDistance - cfg.contactDistance);
            const double allowed = aSlope * std::max(0.0, range - cfg.contactDistance) + cfg.glideslopeEndRate;
            std::snprintf(b, sizeof b, "uzaklık %s  kapanma %.2f m/s (≤ %.2f)", Distance(range).c_str(), closing, allowed);
            SmallText(list, ImVec2(a.x + 8.0f * dpi, a.y + 18.0f * dpi), closing <= allowed ? Good : Bad, b);
            // yönelim hatası: gövde +Y ile hedef yönü arası
            if (pilot.Relative().valid)
            {
                double tdir[3] = { pilot.Relative().r[0], pilot.Relative().r[1], pilot.Relative().r[2] };
                if (Normalize(tdir))
                {
                    const double nose[3] = { B[1], B[4], B[7] };
                    const double err = std::acos(std::clamp(Dot(nose, tdir), -1.0, 1.0)) * 180.0 / Pi;
                    std::snprintf(b, sizeof b, "yönelim hatası %.1f°", err);
                    SmallText(list, ImVec2(a.x + 8.0f * dpi, a.y + 32.0f * dpi), err < 2.0 ? Good : (err < 10.0 ? Warn : Bad), b);
                }
            }
        };

        // Yerleşim: aracın listesi, yoksa varsayılan. Bilinmeyen ad atlanır.
        static const std::vector<std::string> DefaultLeft = { "ufuk", "eslestirme" };
        static const std::vector<std::string> DefaultRight = { "yorunge", "yorunge_ust", "konum", "kenetlenme" };
        const bool custom = vehicle->vehicle && (!vehicle->vehicle->hudLeft.empty() || !vehicle->vehicle->hudRight.empty());
        auto drawColumn = [&](HudSide side, const std::vector<std::string>& names) {
            for (const std::string& n : names)
            {
                if (n == "ufuk") gaugeAttitude(side);
                else if (n == "yorunge") gaugeOrbit(side);
                else if (n == "yorunge_ust") gaugeOrbitTop(side);
                else if (n == "konum") gaugeRelative(side);
                else if (n == "eslestirme") gaugeMatch(side);
                else if (n == "kenetlenme") gaugeDocking(side);
            }
        };
        // ---- Sistemler (DU3): yakıt, RCS iticileri, Güneş ve ısıl durum ----
        auto gaugeSystems = [&](HudSide side, int page) {
            const Entity* craft = vehicle;
            if (!craft->vehicle) return;
            const VehicleComponent& vc = *craft->vehicle;
            const float h = dock.Remaining(side);
            ImVec2 a; float w;
            if (h < 60.0f * dpi || !dock.Take(side, h, a, w)) return;
            static const char* Titles[Du3PageCount] = { "YAKIT · KÜTLE", "RCS İTİCİLERİ", "GÜNEŞ · ISIL" };
            Panel(list, a, ImVec2(a.x + w, a.y + h), dpi, Titles[std::clamp(page, 0, int(Du3PageCount) - 1)]);
            char b[200];
            float y = a.y + 24.0f * dpi;
            const float row = 18.0f * dpi;
            auto bar = [&](const char* name, double value, double full, const char* unit) {
                const float x0 = a.x + pad + 118.0f * dpi, x1 = a.x + w - pad - 96.0f * dpi;
                SmallText(list, ImVec2(a.x + pad, y), Text, name);
                const double f = full > 0.0 ? std::clamp(value / full, 0.0, 1.0) : 0.0;
                list->AddRectFilled(ImVec2(x0, y + 3.0f * dpi), ImVec2(x1, y + 12.0f * dpi), IM_COL32(0, 0, 0, 170), 2.0f);
                list->AddRectFilled(ImVec2(x0, y + 3.0f * dpi), ImVec2(x0 + float(f) * (x1 - x0), y + 12.0f * dpi), f > 0.2 ? Good : (f > 0.05 ? Warn : Bad), 2.0f);
                list->AddRect(ImVec2(x0, y + 3.0f * dpi), ImVec2(x1, y + 12.0f * dpi), AccentDim, 2.0f);
                std::snprintf(b, sizeof b, "%.0f %s", value, unit);
                SmallText(list, ImVec2(x1 + 6.0f * dpi, y), Muted, b);
                y += row;
            };
            if (page == Du3Propellant)
            {
                // Aracın kendi yakıtı ve bağlı katların yakıtı; kütle; ana motorla kalan Δv (Tsiolkovsky: Δv = Isp g₀ ln(m₀/m₁)).
                bar("Orion (ESM)", vc.state.fuel, vc.spec.fuel, "kg");
                for (size_t i = size_t(std::max(0, vc.state.firstAttached)); i < vc.spec.stages.size(); ++i)
                {
                    const StageSpec& st = vc.spec.stages[i];
                    const double fuel = i < vc.state.stageFuel.size() ? vc.state.stageFuel[i] : 0.0;
                    bar(st.label.empty() ? st.entity.c_str() : st.label.c_str(), fuel, st.fuel, "kg");
                }
                y += 4.0f * dpi;
                const double m = craft->rigidBody ? craft->rigidBody->mass : 0.0;
                std::snprintf(b, sizeof b, "kütle %.2f t   kuru %.2f t", m / 1000.0, vc.spec.dryMass / 1000.0);
                SmallText(list, ImVec2(a.x + pad, y), Text, b); y += row;
                if (vc.spec.thrust > 0.0 && m > vc.state.fuel && vc.state.fuel > 0.0)
                {
                    const double dv = vc.spec.isp * 9.80665 * std::log(m / (m - vc.state.fuel));
                    std::snprintf(b, sizeof b, "Δv (ana motor, Isp %.0f s)  %.0f m/s", vc.spec.isp, dv);
                    SmallText(list, ImVec2(a.x + pad, y), Accent, b); y += row;
                }
                const double thrust = std::sqrt(vc.appliedForce[0] * vc.appliedForce[0] + vc.appliedForce[1] * vc.appliedForce[1] + vc.appliedForce[2] * vc.appliedForce[2]);
                std::snprintf(b, sizeof b, "gaz %%%.0f   itki %.1f kN   ivme %.3f g", vc.state.throttle * 100.0, thrust / 1000.0,
                    m > 0.0 ? thrust / m / 9.80665 : 0.0);
                SmallText(list, ImVec2(a.x + pad, y), Muted, b);
            }
            else if (page == Du3Rcs)
            {
                // Eyleyicilerin gövdedeki yerleri iki izdüşümde: burundan (X sağ, −Z yukarı) ve yandan (X sağ, +Y yukarı); renk düzey.
                const auto& items = vc.spec.rcs.Items();
                const auto& levels = vc.state.rcsLevels;
                int on = 0;
                double ext = 0.5;
                for (const auto& it : items) ext = std::max({ ext, std::fabs(it.position[0]), std::fabs(it.position[1]), std::fabs(it.position[2]) });
                const float ph = h - 24.0f * dpi - 2.0f * row - 8.0f * dpi;
                const float pw = 0.5f * (w - 3.0f * pad);
                const float sc = float(0.45 * std::min(pw, ph) / ext);
                auto plot = [&](float x0, const char* title, int hx, int vy, float vsign) {
                    const ImVec2 c(x0 + 0.5f * pw, y + 14.0f * dpi + 0.5f * (ph - 14.0f * dpi));
                    SmallText(list, ImVec2(x0, y), Muted, title);
                    list->AddRect(ImVec2(x0, y + 14.0f * dpi), ImVec2(x0 + pw, y + ph), AccentDim, 3.0f * dpi);
                    list->AddLine(ImVec2(c.x - 4.0f * dpi, c.y), ImVec2(c.x + 4.0f * dpi, c.y), Muted, 1.0f);
                    list->AddLine(ImVec2(c.x, c.y - 4.0f * dpi), ImVec2(c.x, c.y + 4.0f * dpi), Muted, 1.0f);
                    for (size_t i = 0; i < items.size(); ++i)
                    {
                        const auto& it = items[i];
                        const float lv = i < levels.size() ? levels[i] : 0.0f;
                        const ImVec2 q(c.x + float(it.position[hx]) * sc, c.y - vsign * float(it.position[vy]) * sc);
                        // Egzoz yönü (kuvvetin tersi) kısa çizgi
                        const ImVec2 t(q.x - float(it.direction[hx]) * 7.0f * dpi, q.y + vsign * float(it.direction[vy]) * 7.0f * dpi);
                        const ImU32 col = lv > 0.01f ? IM_COL32(255, int(150 + 80 * (1.0f - lv)), 60, 250) : IM_COL32(120, 135, 150, 200);
                        list->AddLine(q, t, col, 1.2f * dpi);
                        list->AddCircleFilled(q, lv > 0.01f ? 3.5f * dpi : 2.2f * dpi, col);
                    }
                };
                for (float lv : levels) on += lv > 0.01f ? 1 : 0;
                plot(a.x + pad, "burundan (X → , −Z ↑)", 0, 2, -1.0f);
                plot(a.x + 2.0f * pad + pw, "yandan (X → , Y burun ↑)", 0, 1, 1.0f);
                y += ph + 4.0f * dpi;
                std::snprintf(b, sizeof b, "etkin %d / %zu   yük %.2f   öteleme %+.2f %+.2f %+.2f", on, items.size(), vc.state.rcsLoad,
                    vc.state.translate[0], vc.state.translate[1], vc.state.translate[2]);
                SmallText(list, ImVec2(a.x + pad, y), Text, b); y += row;
                std::snprintf(b, sizeof b, "dönme komutu  %+.2f %+.2f %+.2f   (yunus, yatış, sapma)", vc.state.rotate[0], vc.state.rotate[1], vc.state.rotate[2]);
                SmallText(list, ImVec2(a.x + pad, y), Muted, b);
            }
            else
            {
                // Güneş yönü gövdede; kuyruk (−Y) ile açı (süzülüş yönelimi: kuyruk Güneş'e, en çok 20° sapma: NASA FD14);
                // gölge: silindirik gölge modeli (Vallado, "Fundamentals of Astrodynamics" Alg. 34 SHADOW, silindir):
                // r·ŝ < 0 ve |r − (r·ŝ)ŝ| < R ise gölgede.
                if (!scene.environment.celestialFrame)
                {
                    SmallText(list, ImVec2(a.x + pad, y), Muted, "Güneş yönü yok (gök çerçevesiz sahne)");
                    return;
                }
                const double az = scene.environment.sunAzimuthDeg * Pi / 180.0, el = scene.environment.sunElevationDeg * Pi / 180.0;
                const double sw[3] = { std::cos(el) * std::sin(az), std::sin(el), std::cos(el) * std::cos(az) };
                const double sb[3] = { B[0] * sw[0] + B[3] * sw[1] + B[6] * sw[2], B[1] * sw[0] + B[4] * sw[1] + B[7] * sw[2], B[2] * sw[0] + B[5] * sw[1] + B[8] * sw[2] };
                const double tailAngle = std::acos(std::clamp(-sb[1], -1.0, 1.0)) * 180.0 / Pi;
                const double rs = Dot(rOrb, sw);
                double perp[3];
                for (int k = 0; k < 3; ++k) perp[k] = rOrb[k] - rs * sw[k];
                const bool shadow = rs < 0.0 && Len(perp) < orbit.bodyRadius;
                // Kadran: kuyruktan bakış (merkez kuyruk −Y, kenar 90°), Güneş'in gövdedeki yeri; 20° sınır halkası.
                const float R = std::min(0.5f * (h - 24.0f * dpi - 3.0f * row - 10.0f * dpi), 0.32f * w);
                const ImVec2 c(a.x + pad + R + 6.0f * dpi, y + R + 4.0f * dpi);
                list->AddCircleFilled(c, R, IM_COL32(0, 0, 0, 170), 48);
                list->AddCircle(c, R, AccentDim, 48, 1.0f);
                list->AddCircle(c, R * float(20.0 / 90.0), Warn, 32, 1.2f * dpi);
                list->AddCircle(c, R * float(60.0 / 90.0), Fade(AccentDim, 0.6f), 32, 1.0f);
                list->AddLine(ImVec2(c.x - R, c.y), ImVec2(c.x + R, c.y), Fade(AccentDim, 0.6f), 1.0f);
                list->AddLine(ImVec2(c.x, c.y - R), ImVec2(c.x, c.y + R), Fade(AccentDim, 0.6f), 1.0f);
                SmallText(list, ImVec2(c.x + R - 12.0f * dpi, c.y + 2.0f * dpi), Muted, "+X");
                SmallText(list, ImVec2(c.x + 3.0f * dpi, c.y - R + 1.0f * dpi), Muted, "−Z");
                {
                    const double sxz = std::sqrt(sb[0] * sb[0] + sb[2] * sb[2]);
                    const float rr = R * float(std::min(tailAngle, 90.0) / 90.0);
                    const ImVec2 q = sxz > 1e-9 ? ImVec2(c.x + rr * float(sb[0] / sxz), c.y + rr * float(sb[2] / sxz)) : c;
                    list->AddCircleFilled(q, 5.0f * dpi, shadow ? Muted : IM_COL32(255, 220, 90, 250), 16);
                    if (tailAngle > 90.0) SmallText(list, ImVec2(c.x - R, c.y + R - 12.0f * dpi), Warn, "Güneş önde");
                }
                const float tx = c.x + R + 16.0f * dpi;
                float ty = y + 4.0f * dpi;
                std::snprintf(b, sizeof b, "kuyruk–Güneş  %.1f°", tailAngle);
                SmallText(list, ImVec2(tx, ty), tailAngle <= 20.0 ? Good : Warn, b); ty += row;
                SmallText(list, ImVec2(tx, ty), Muted, "sınır 20° (NASA FD14)"); ty += row;
                SmallText(list, ImVec2(tx, ty), shadow ? Warn : Good, shadow ? "GÖLGEDE (tutulma)" : "GÜNEŞTE"); ty += row;
                std::snprintf(b, sizeof b, "gölge: %s silindiri", orbit.body.c_str());
                SmallText(list, ImVec2(tx, ty), Muted, b);
                y = c.y + R + 8.0f * dpi;
                std::snprintf(b, sizeof b, "Güneş gövdede  x %+.2f  y %+.2f  z %+.2f", sb[0], sb[1], sb[2]);
                SmallText(list, ImVec2(a.x + pad, y), Muted, b);
            }
        };

        if (!inCockpit)
        {
            drawColumn(HudSide::Left, custom ? vehicle->vehicle->hudLeft : DefaultLeft);
            drawColumn(HudSide::Right, custom ? vehicle->vehicle->hudRight : DefaultRight);
            list->PopClipRect();
            return;
        }

        // ---- Kokpit: üç ekran birimi (Orion DU1–DU3, ekranın altında yan yana). Çerçeve (bezel) koyu gri, üst kenarda çerçeve
        // tuşları (edge keys) ve ekran içinde karşılarında sayfa adları; sağ alt köşede döner düğme (twizzle). Ekranlar
        // 13:10 yataydır (Honeywell DU-1310 sınıfı); yükseklik ekranın %46'sı. ----
        {
            const float m = 10.0f * dpi;
            const float H = std::clamp(0.46f * size.y, 260.0f * dpi, 480.0f * dpi);
            const float Wdu = std::min((size.x - 4.0f * m) / 3.0f, 1.3f * H);
            const float total = 3.0f * Wdu + 2.0f * m;
            const float x0 = origin.x + 0.5f * (size.x - total), y0 = origin.y + size.y - H - m;
            const float bezel = 10.0f * dpi, keyH = 18.0f * dpi;
            const ImVec2 mouse = ImGui::GetIO().MousePos;
            const bool click = ImGui::IsMouseClicked(ImGuiMouseButton_Left);
            static const char* Du2Names[Du2PageCount] = { "YÖRÜNGE", "UÇUŞ", "EŞLEŞTİRME", "KENETLENME", "GÖREV" };
            static const char* Du3Names[Du3PageCount] = { "YAKIT", "RCS", "GÜNEŞ" };
            static const char* Du1Names[1] = { "PFD" };
            auto unit = [&](int index, const char* const* names, int count, int* page) {
                const ImVec2 a(x0 + index * (Wdu + m), y0), bb(a.x + Wdu, a.y + H);
                list->AddRectFilled(a, bb, IM_COL32(34, 37, 42, 250), 8.0f * dpi);
                list->AddRect(a, bb, IM_COL32(70, 76, 86, 255), 8.0f * dpi, 0, 1.5f * dpi);
                const ImVec2 sa(a.x + bezel, a.y + keyH + 4.0f * dpi), sb(bb.x - bezel, bb.y - bezel - 6.0f * dpi);
                list->AddRectFilled(sa, sb, IM_COL32(2, 6, 10, 255), 3.0f * dpi);
                char tag[8];
                std::snprintf(tag, sizeof tag, "DU%d", index + 1);
                BigText(list, ImVec2(a.x + bezel, bb.y - bezel - 4.0f * dpi), IM_COL32(150, 156, 166, 230), tag, 0.7f);
                // Döner düğme
                const ImVec2 kc(bb.x - bezel - 8.0f * dpi, bb.y - 0.5f * (bezel + 6.0f * dpi));
                list->AddCircleFilled(kc, 5.0f * dpi, IM_COL32(60, 64, 72, 255), 16);
                list->AddCircle(kc, 5.0f * dpi, IM_COL32(110, 116, 126, 255), 16, 1.0f);
                // Çerçeve tuşları: 6 eşit aralıklı; ilk `count` tanesi sayfa seçer
                constexpr int Keys = 6;
                const float kw = (Wdu - 2.0f * bezel) / Keys;
                for (int k = 0; k < Keys; ++k)
                {
                    const ImVec2 k0(a.x + bezel + k * kw + 0.18f * kw, a.y + 4.0f * dpi), k1(a.x + bezel + (k + 1) * kw - 0.18f * kw, a.y + keyH);
                    const bool hover = mouse.x >= k0.x && mouse.x <= k1.x && mouse.y >= k0.y && mouse.y <= sa.y + 16.0f * dpi;
                    list->AddRectFilled(k0, k1, hover && k < count ? IM_COL32(80, 86, 96, 255) : IM_COL32(52, 56, 63, 255), 3.0f * dpi);
                    list->AddRect(k0, k1, IM_COL32(90, 96, 106, 255), 3.0f * dpi, 0, 1.0f);
                    if (k >= count) continue;
                    if (hover && click && page) *page = k;
                    const bool sel = page ? *page == k : k == 0;
                    const ImVec2 ts = TextSize(names[k], 0.75f);
                    const ImVec2 lp(0.5f * (k0.x + k1.x) - 0.5f * ts.x, sa.y + 2.0f * dpi);
                    if (sel) list->AddRectFilled(ImVec2(lp.x - 3.0f * dpi, lp.y - 1.0f * dpi), ImVec2(lp.x + ts.x + 3.0f * dpi, lp.y + ts.y + 1.0f * dpi), IM_COL32(20, 70, 90, 255), 2.0f * dpi);
                    BigText(list, lp, sel ? Accent : Muted, names[k], 0.75f);
                }
                const ImVec2 ca(sa.x + 4.0f * dpi, sa.y + 18.0f * dpi), cb(sb.x - 4.0f * dpi, sb.y - 4.0f * dpi);
                dock.SetArea(HudSide::Left, ca.x, ca.y, cb.x - ca.x, cb.y);
                return std::pair<ImVec2, ImVec2>(ca, cb);
            };
            // DU1: PFD
            unit(0, Du1Names, 1, nullptr);
            gaugeAttitude(HudSide::Left);
            // DU2: ortak ekran
            cockpit->du2Page = std::clamp(cockpit->du2Page, 0, int(Du2PageCount) - 1);
            const auto [c2a, c2b] = unit(1, Du2Names, Du2PageCount, &cockpit->du2Page);
            switch (cockpit->du2Page)
            {
            case Du2Orbit: gaugeOrbitTop(HudSide::Left); break;
            case Du2Flight: gaugeOrbit(HudSide::Left); gaugeRelative(HudSide::Left); break;
            case Du2Match: gaugeMatch(HudSide::Left); break;
            case Du2Docking: gaugeDocking(HudSide::Left); gaugeRelative(HudSide::Left); break;
            default:
                cockpit->timelineRect[0] = c2a.x; cockpit->timelineRect[1] = c2a.y;
                cockpit->timelineRect[2] = c2b.x - c2a.x; cockpit->timelineRect[3] = c2b.y - c2a.y;
                break;
            }
            // DU3: sistemler
            cockpit->du3Page = std::clamp(cockpit->du3Page, 0, int(Du3PageCount) - 1);
            unit(2, Du3Names, Du3PageCount, &cockpit->du3Page);
            gaugeSystems(HudSide::Left, cockpit->du3Page);
        }
        list->PopClipRect();
    }
}
