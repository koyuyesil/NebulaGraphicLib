#include "RouteTube.h"

#include <algorithm>
#include <cmath>

namespace Nebula::RouteTube
{
    namespace
    {
        DVec3 Add(const DVec3& a, const DVec3& b) { return { a.x + b.x, a.y + b.y, a.z + b.z }; }
        DVec3 Sub(const DVec3& a, const DVec3& b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
        DVec3 Mul(const DVec3& a, double s) { return { a.x * s, a.y * s, a.z * s }; }
        double Dot(const DVec3& a, const DVec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
        DVec3 Cross(const DVec3& a, const DVec3& b) { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }
        double Len(const DVec3& a) { return std::sqrt(Dot(a, a)); }
        DVec3 Unit(const DVec3& a) { const double l = Len(a); return l > 0.0 ? Mul(a, 1.0 / l) : DVec3{ 0, 0, 0 }; }

        // a'nın t'ye dik birim bileşeni; a t'ye paralelse t'ye dik herhangi bir birim vektör.
        DVec3 PerpendicularTo(const DVec3& t, const DVec3& a)
        {
            DVec3 n = Sub(a, Mul(t, Dot(a, t)));
            if (Len(n) < 1e-9 * (Len(a) + 1.0))
            {
                const DVec3 axis = std::fabs(t.x) < 0.9 ? DVec3{ 1, 0, 0 } : DVec3{ 0, 1, 0 };
                n = Sub(axis, Mul(t, Dot(axis, t)));
            }
            return Unit(n);
        }

        // v'ye dik düzlemde yansıma: x − (2/c)(v·x) v, c = v·v (Wang ve ark. 2008, denk. 2).
        DVec3 Reflect(const DVec3& x, const DVec3& v, double c) { return Sub(x, Mul(v, 2.0 / c * Dot(v, x))); }
    }

    std::vector<Frame> Frames(const std::vector<DVec3>& points, const DVec3& initialNormal)
    {
        std::vector<DVec3> p;
        p.reserve(points.size());
        for (const DVec3& q : points)
            if (p.empty() || Len(Sub(q, p.back())) > 1e-9 * (Len(q) + 1.0)) p.push_back(q);
        std::vector<Frame> frames;
        if (p.size() < 2) return frames;

        // Teğetler: iç noktalarda merkezi fark, uçlarda tek yanlı (ikinci dereceden doğru).
        const size_t n = p.size();
        frames.resize(n);
        for (size_t i = 0; i < n; ++i)
        {
            const DVec3 d = i == 0 ? Sub(p[1], p[0]) : (i + 1 == n ? Sub(p[n - 1], p[n - 2]) : Sub(p[i + 1], p[i - 1]));
            frames[i].position = p[i];
            frames[i].tangent = Unit(d);
            frames[i].arcLength = i == 0 ? 0.0 : frames[i - 1].arcLength + Len(Sub(p[i], p[i - 1]));
        }
        frames[0].normal = PerpendicularTo(frames[0].tangent, initialNormal);
        frames[0].binormal = Cross(frames[0].tangent, frames[0].normal);

        // Çift yansıma (Wang, Jüttler, Zheng & Liu 2008, Algoritma 1).
        for (size_t i = 0; i + 1 < n; ++i)
        {
            const DVec3 v1 = Sub(p[i + 1], p[i]);
            const double c1 = Dot(v1, v1);
            const DVec3 rL = Reflect(frames[i].normal, v1, c1);
            const DVec3 tL = Reflect(frames[i].tangent, v1, c1);
            const DVec3 v2 = Sub(frames[i + 1].tangent, tL);
            const double c2 = Dot(v2, v2);
            DVec3 r = c2 > 1e-30 ? Reflect(rL, v2, c2) : rL;
            r = PerpendicularTo(frames[i + 1].tangent, r);   // yuvarlama birikimine karşı yeniden dikleme
            frames[i + 1].normal = r;
            frames[i + 1].binormal = Cross(frames[i + 1].tangent, r);
        }
        return frames;
    }

    Offset Project(const std::vector<Frame>& frames, const DVec3& point)
    {
        Offset best;
        if (frames.size() < 2) return best;
        double bestD2 = HUGE_VAL;
        double bestS = 0.0;
        for (size_t i = 0; i + 1 < frames.size(); ++i)
        {
            const DVec3 a = frames[i].position;
            const DVec3 ab = Sub(frames[i + 1].position, a);
            const double l2 = Dot(ab, ab);
            const double s = l2 > 0.0 ? std::clamp(Dot(Sub(point, a), ab) / l2, 0.0, 1.0) : 0.0;
            const DVec3 q = Add(a, Mul(ab, s));
            const DVec3 w = Sub(point, q);
            const double d2 = Dot(w, w);
            if (d2 < bestD2) { bestD2 = d2; best.segment = i; bestS = s; }
        }
        const Frame& f0 = frames[best.segment];
        const Frame& f1 = frames[best.segment + 1];
        const DVec3 ab = Sub(f1.position, f0.position);
        const DVec3 q = Add(f0.position, Mul(ab, bestS));
        const DVec3 d = Unit(ab);
        const DVec3 nrm = PerpendicularTo(d, Add(Mul(f0.normal, 1.0 - bestS), Mul(f1.normal, bestS)));
        const DVec3 bin = Cross(d, nrm);
        const DVec3 w = Sub(point, q);
        best.valid = true;
        best.along = f0.arcLength + bestS * Len(ab);
        best.u = Dot(w, nrm);
        best.v = Dot(w, bin);
        best.distance = std::sqrt(best.u * best.u + best.v * best.v);
        best.beyondEnd = (best.segment == 0 && bestS <= 0.0 && Dot(Sub(point, frames.front().position), frames.front().tangent) < 0.0)
            || (best.segment + 2 == frames.size() && bestS >= 1.0 && Dot(Sub(point, frames.back().position), frames.back().tangent) > 0.0);
        return best;
    }

    void CornerMarks(const std::vector<Frame>& frames, double halfWidth, double spacing, double arm, std::vector<DVec3>& segments)
    {
        if (frames.size() < 2 || halfWidth <= 0.0) return;
        const double total = frames.back().arcLength;
        const int count = spacing > 0.0 ? std::max(1, static_cast<int>(std::ceil(total / spacing))) : 1;
        const double armLength = arm * 2.0 * halfWidth;
        size_t seg = 0;
        for (int k = 0; k <= count; ++k)
        {
            const double s = total * k / count;
            while (seg + 2 < frames.size() && frames[seg + 1].arcLength < s) ++seg;
            const Frame& f0 = frames[seg];
            const Frame& f1 = frames[seg + 1];
            const double len = f1.arcLength - f0.arcLength;
            const double t = len > 0.0 ? std::clamp((s - f0.arcLength) / len, 0.0, 1.0) : 0.0;
            const DVec3 c = Add(Mul(f0.position, 1.0 - t), Mul(f1.position, t));
            const DVec3 tan = Unit(Add(Mul(f0.tangent, 1.0 - t), Mul(f1.tangent, t)));
            const DVec3 nrm = PerpendicularTo(tan, Add(Mul(f0.normal, 1.0 - t), Mul(f1.normal, t)));
            const DVec3 bin = Cross(tan, nrm);
            // Dört köşe (±w, ±w); her köşeden kesit kenarları boyunca içeri iki kol.
            for (int corner = 0; corner < 4; ++corner)
            {
                const double su = (corner & 1) ? 1.0 : -1.0, sv = (corner & 2) ? 1.0 : -1.0;
                const DVec3 p = Add(c, Add(Mul(nrm, su * halfWidth), Mul(bin, sv * halfWidth)));
                segments.push_back(p);
                segments.push_back(Add(p, Mul(nrm, -su * armLength)));
                segments.push_back(p);
                segments.push_back(Add(p, Mul(bin, -sv * armLength)));
            }
        }
    }
}
