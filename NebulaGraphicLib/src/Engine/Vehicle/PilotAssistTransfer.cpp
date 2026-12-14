// Pilot yardımcısı: cisimler arası (yamalı konik) planlar. Curtis, "Orbital Mechanics for Engineering Students", 3. bs.,
// böl. 8 (yamalı konikler, ay yolculuğu §9.5–9.7); kapalı döngü güdüm: Battin, "An Introduction to the Mathematics and
// Methods of Astrodynamics" §14 (Lambert güdümü, kazanılacak hız). Bkz. PilotAssist.h (PlanKind).
#include "PilotAssist.h"

#include "../Math/CelestialMath.h"
#include "../Orbital/Kepler.h"
#include "../Orbital/Lambert.h"
#include "../Orbital/PatchedConic.h"
#include "../Physics/CelestialFrame.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

namespace Nebula
{
    namespace
    {
        constexpr double Pi = 3.14159265358979323846;
        constexpr double Day = 86400.0;
        double Dot(const double* a, const double* b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
        double Len(const double* a) { return std::sqrt(Dot(a, a)); }
        void Cross(const double* a, const double* b, double* o)
        {
            o[0] = a[1] * b[2] - a[2] * b[1];
            o[1] = a[2] * b[0] - a[0] * b[2];
            o[2] = a[0] * b[1] - a[1] * b[0];
        }
        void ApplyTranspose(const double m[9], const double v[3], double o[3])
        {
            for (int k = 0; k < 3; ++k) o[k] = m[k] * v[0] + m[3 + k] * v[1] + m[6 + k] * v[2];
        }

        using AttractorList = std::vector<CelestialFrame::Attractor>;

        int IndexOf(const AttractorList& list, EntityId id)
        {
            for (size_t i = 0; i < list.size(); ++i)
                if (list[i].entity && list[i].entity->id == id) return static_cast<int>(i);
            return -1;
        }

        // Ana cisim: etki alanı i'ninkinden büyük olup i'nin merkezini içeren en küçük etki alanının sahibi (Ay → Dünya).
        int Parent(const AttractorList& list, int i)
        {
            int best = -1;
            double bestSoi = HUGE_VAL;
            const CelestialFrame::Attractor& a = list[static_cast<size_t>(i)];
            for (size_t j = 0; j < list.size(); ++j)
            {
                const CelestialFrame::Attractor& b = list[j];
                if (static_cast<int>(j) == i || !(b.soi > a.soi)) continue;
                const double d[3] = { a.r[0] - b.r[0], a.r[1] - b.r[1], a.r[2] - b.r[2] };
                if (Len(d) < b.soi && b.soi < bestSoi) { best = static_cast<int>(j); bestSoi = b.soi; }
            }
            return best;
        }

        // Cismin (sahne merkezine göre) eylemsiz durumu jd anında: r_i = Rᵀ r, v_i = Rᵀ (v + ω × r).
        bool BodyInertial(const Scene& scene, const CelestialFrame::Attractor& a, double jd, Kepler::State& out)
        {
            double r[3], v[3];
            if (!CelestialFrame::AttractorState(scene, a, jd, r, v)) return false;
            CelestialFrame::LocalToInertial(CelestialFrame::FrameAt(scene.environment, jd), r, v, out.r, out.v);
            return true;
        }

        // b cisminin a'ya göre eylemsiz durumu.
        bool BodyRelative(const Scene& scene, const CelestialFrame::Attractor& b, const CelestialFrame::Attractor& a, double jd, Kepler::State& out)
        {
            Kepler::State sb, sa;
            if (!BodyInertial(scene, b, jd, sb) || !BodyInertial(scene, a, jd, sa)) return false;
            for (int k = 0; k < 3; ++k) { out.r[k] = sb.r[k] - sa.r[k]; out.v[k] = sb.v[k] - sa.v[k]; }
            return true;
        }

        // Cisme göre eylemsiz r'nin sahnedeki dünya konumu jd anında.
        bool ScenePoint(const Scene& scene, const CelestialFrame::Attractor& body, const Geometry::DVec3& centerPos, double jd,
            const double r[3], Geometry::DVec3& out)
        {
            double br[3], bv[3], l[3];
            if (!CelestialFrame::AttractorState(scene, body, jd, br, bv)) return false;
            CelestialMath::Apply(CelestialFrame::OrientationAt(scene.environment, jd).toLocal, r, l);
            out = Geometry::DVec3{ centerPos.x + br[0] + l[0], centerPos.y + br[1] + l[1], centerPos.z + br[2] + l[2] };
            return true;
        }

        // Δv bütçesi payı: kalan Δv'nin %10'u, en çok 50 m/s (sınır verilmemişse sınırsız).
        double BudgetLimit(double deltaV) { return deltaV > 0.0 ? deltaV - std::min(0.1 * deltaV, 50.0) : HUGE_VAL; }
    }

    const char* PlanKindName(PlanKind kind)
    {
        switch (kind)
        {
        case PlanKind::Rendezvous: return "MANEVRA";
        case PlanKind::ToBody: return "AKTARIM";
        case PlanKind::Capture: return "YÖRÜNGEYE GİRİŞ";
        case PlanKind::Escape: return "KAÇIŞ";
        }
        return "";
    }

    int PilotAssist::MakeBodyPlan(const Scene& scene, double time)
    {
        const Entity* center = CelestialFrame::FindCenter(scene);
        const Entity* t = scene.Find(target);
        if (!center || !t || !m_stateValid || !scene.environment.celestialFrame) return -1;
        const double jd = CelestialFrame::JulianDate(scene.environment, time);
        const CelestialFrame::FrameState f = CelestialFrame::FrameAt(scene.environment, jd);
        const AttractorList list = CelestialFrame::Attractors(scene, jd);
        if (list.empty()) return -1;
        const int iv = CelestialFrame::DominantAttractor(list, m_r);
        const int targetBody = IndexOf(list, t->id);
        int it = targetBody;
        if (it < 0)
        {
            double rt[3], vt[3];
            if (!CelestialFrame::LocalState(scene, *t, jd, rt, vt)) return -1;
            it = CelestialFrame::DominantAttractor(list, rt);
        }
        PlanKind kind;
        if (targetBody >= 0 && iv == targetBody) kind = PlanKind::Capture;
        else if (targetBody >= 0 && Parent(list, targetBody) == iv) kind = PlanKind::ToBody;
        else if (targetBody < 0 && it != iv && Parent(list, iv) == it) kind = PlanKind::Escape;
        else if (targetBody < 0) return -1;   // aynı cisim etrafında buluşma
        else { m_notice = "Bu cisme aktarım planı yok (yalnız uydusuna gidiş ve uydudan dönüş)."; return 0; }

        // Aracın kendi çekicisine göre eylemsiz durumu
        const CelestialFrame::Attractor& home = list[static_cast<size_t>(iv)];
        const double mu = home.gm;
        Kepler::State c, hb;
        {
            Kepler::State ci;
            CelestialFrame::LocalToInertial(f, m_r, m_vSurface, ci.r, ci.v);
            if (!BodyInertial(scene, home, jd, hb)) return 0;
            for (int k = 0; k < 3; ++k) { c.r[k] = ci.r[k] - hb.r[k]; c.v[k] = ci.v[k] - hb.v[k]; }
        }
        double axis[3];
        ThrustAxisInertial(scene, f.toLocal, axis);
        const double budget = BudgetLimit(limits.deltaV);

        m_plan = TransferPlan{};
        m_plan.kind = kind;
        m_plan.planEpoch = time;
        for (int k = 0; k < 3; ++k) { m_plan.coastR[k] = c.r[k]; m_plan.coastV[k] = c.v[k]; }

        if (kind == PlanKind::ToBody)
        {
            // Dünya merkezli Lambert: park yörüngesindeki kalkış anı w ve uçuş süresi T ızgarası; maliyet TLI + yakalama
            // (yakın geçişte daire yörüngeye; Curtis §9.7). Önce kaba (300 s, 0,1 g), sonra en iyinin çevresinde ince tarama.
            const CelestialFrame::Attractor& body = list[static_cast<size_t>(targetBody)];
            const double rc = body.radius + captureAltitude;
            double rp, ra, e;
            Kepler::Apsides(mu, c.r, c.v, rp, ra, e);
            if (e >= 1.0) { m_notice = "Aktarım için araç park yörüngesinde olmalı."; return 0; }
            const double a = 0.5 * (rp + ra), period = 2.0 * Pi * std::sqrt(a * a * a / mu);
            double h0[3];
            Cross(c.r, c.v, h0);
            double estLead = 0.0, estBurn = 0.0;
            bool estMain = false;
            {
                const double probe[3] = { 3100.0 * c.v[0] / Len(c.v), 3100.0 * c.v[1] / Len(c.v), 3100.0 * c.v[2] / Len(c.v) };
                if (!Execution(probe, axis, estLead, estBurn, estMain)) { m_notice = "Aracın itkisi aktarıma yetmiyor."; return 0; }
            }
            struct Candidate { double w = 0, tof = 0, cost = HUGE_VAL, tli = 0, loi = 0; };
            auto evaluate = [&](double w, double tof, Candidate& best) {
                Kepler::State c0, m;
                if (!Kepler::Propagate(mu, c, w, c0)) return;
                if (!BodyRelative(scene, body, home, jd + (w + tof) / Day, m)) return;
                double v1[3], v2[3];
                if (!Lambert::Solve(mu, c0.r, m.r, tof, h0, v1, v2)) return;
                double d1[3], vinf[3];
                for (int k = 0; k < 3; ++k) { d1[k] = v1[k] - c0.v[k]; vinf[k] = v2[k] - m.v[k]; }
                const double tli = Len(d1), loi = PatchedConic::HyperbolicDv(body.gm, Len(vinf), rc);
                if (tli + loi < best.cost) best = Candidate{ w, tof, tli + loi, tli, loi };
            };
            Candidate best;
            const double w0 = estLead, w1 = estLead + std::min(16.0 * period, 2.0 * Day);
            for (double w = w0; w <= w1; w += 300.0)
                for (double tof = 2.5 * Day; tof <= 5.5 * Day + 1.0; tof += 0.1 * Day) evaluate(w, tof, best);
            if (best.cost == HUGE_VAL) { m_notice = "Ay'a aktarım bulunamadı."; return 0; }
            {
                const Candidate coarse = best;
                for (double w = std::max(w0, coarse.w - 300.0); w <= coarse.w + 300.0; w += 15.0)
                    for (double tof = coarse.tof - 0.1 * Day; tof <= coarse.tof + 0.1 * Day + 1.0; tof += 0.01 * Day) evaluate(w, tof, best);
            }
            if (best.cost > budget)
            {
                char b[160];
                std::snprintf(b, sizeof b, "Aktarım %.0f m/s istiyor, Δv bütçesi %.0f m/s: yetmiyor.", best.cost, limits.deltaV);
                m_notice = b;
                return 0;
            }
            // İtki bölme (sonlu itki kaybı; Curtis §6.2 anlık itki varsayımı, Robbins 1966 "An analytical study of the
            // impulsive approximation", AIAA J. 4(8)): yerberide itki yayı θ = v_p t / r_p ~0,5 rad'ı aşacaksa önce o kadarlık
            // bir yeröte yükseltme itkisi yapılır; kalan aktarım bir sonraki yerberi geçişinde (yeniden planlanır).
            {
                const double vp = std::sqrt(mu * (2.0 / rp - 1.0 / a));
                const double maxBurn = 0.5 * rp / vp;
                if (limits.mainAccel > 0.0 && best.tli / limits.mainAccel > 1.2 * maxBurn)
                {
                    Kepler::State c0;
                    if (!Kepler::Propagate(mu, c, best.w, c0)) return 0;
                    const double v0 = Len(c0.v), dvr = limits.mainAccel * maxBurn;
                    m_plan.raise = true;
                    m_plan.raiseEnergy = 0.5 * (v0 + dvr) * (v0 + dvr) - mu / Len(c0.r);
                    const double an = -mu / (2.0 * m_plan.raiseEnergy);
                    const double newPeriod = an > 0.0 ? 2.0 * Pi * std::sqrt(an * an * an / mu) : period;
                    m_plan.centerBody = home.entity->id;
                    m_plan.otherBody = body.entity->id;
                    m_plan.captureRadius = rc;
                    m_plan.departureTime = time + best.w;
                    m_plan.idealEpoch = m_plan.departureTime;
                    for (int k = 0; k < 3; ++k) { m_plan.idealR[k] = c0.r[k]; m_plan.idealV[k] = c0.v[k] * (v0 + dvr) / v0; }
                    m_plan.arrivalTime = m_plan.departureTime + newPeriod;   // bir sonraki yerberi
                    m_plan.burnSeconds = maxBurn;
                    m_plan.mainEngine = true;
                    m_plan.tubeHalfWidth = std::max(tube.HalfWidth(an), tube.relativeHalfWidth * an);
                    m_plan.phase = PlanPhase::Transfer;
                    char b[200];
                    std::snprintf(b, sizeof b, "Aktarım itkisi bölündü: önce yeröte yükseltme %.0f m/s (toplam %.0f m/s; kalan bir sonraki yerberide).",
                        dvr, best.tli);
                    m_notice = b;
                    UpdateBodyPlan(scene, time);
                    return m_plan.phase == PlanPhase::None ? 0 : 1;
                }
            }
            // Nişan noktası: Ay'ın varıştaki konumundan B-düzleminde Δ = rp √(1 + 2μ/(rp v∞²)) (Curtis denk. 8.58); yörünge
            // Ay'ın Dünya etrafındaki dolanımıyla aynı yönde (açısal momentum Ay'ın yörünge normaline yakın).
            Kepler::State c0, m;
            if (!Kepler::Propagate(mu, c, best.w, c0) || !BodyRelative(scene, body, home, jd + (best.w + best.tof) / Day, m)) return 0;
            double v1[3], v2[3], vinf[3], nm[3], aim[3], P[3];
            if (!Lambert::Solve(mu, c0.r, m.r, best.tof, h0, v1, v2)) return 0;
            for (int k = 0; k < 3; ++k) vinf[k] = v2[k] - m.v[k];
            Cross(m.r, m.v, nm);
            PatchedConic::AimOffset(vinf, nm, PatchedConic::AimRadius(body.gm, Len(vinf), rc), aim);
            for (int k = 0; k < 3; ++k) P[k] = m.r[k] + aim[k];
            if (!Lambert::Solve(mu, c0.r, P, best.tof, h0, v1, v2)) return 0;
            double d1[3];
            for (int k = 0; k < 3; ++k) d1[k] = v1[k] - c0.v[k];
            double lead = 0.0, burn = 0.0;
            bool main = false;
            Execution(d1, axis, lead, burn, main);
            m_plan.centerBody = home.entity->id;
            m_plan.otherBody = body.entity->id;
            for (int k = 0; k < 3; ++k) { m_plan.aimR[k] = aim[k]; m_plan.idealR[k] = c0.r[k]; m_plan.idealV[k] = v1[k]; }
            m_plan.captureRadius = rc;
            m_plan.departureTime = time + best.w;
            m_plan.idealEpoch = m_plan.departureTime;
            m_plan.arrivalTime = m_plan.departureTime + best.tof;
            m_plan.burnSeconds = burn;
            m_plan.mainEngine = main;
            const double chord[3] = { P[0] - c.r[0], P[1] - c.r[1], P[2] - c.r[2] };
            m_plan.tubeHalfWidth = std::max(tube.HalfWidth(Len(chord)), tube.relativeHalfWidth * Len(chord));
        }
        else if (kind == PlanKind::Capture)
        {
            // Etki alanında: bir sonraki tabana (ya da şimdiki yarıçapa) gerekirse Lambert düzeltmesi, orada daire yörünge.
            const double rc = home.radius + captureAltitude;
            m_plan.centerBody = home.entity->id;
            m_plan.captureRadius = rc;
            double tp = 0.0;
            Kepler::State peri;
            const bool outgoing = c.r[0] * c.v[0] + c.r[1] * c.v[1] + c.r[2] * c.v[2] >= 0.0;
            const bool found = PatchedConic::NextPeriapsis(mu, c, tp, peri);
            if (!found && !outgoing) { m_notice = "Yakın geçiş hesaplanamadı: yakalama planı yok."; return 0; }
            if (!found || tp < 60.0)
            {
                // Taban geçildi (çıkış kolu) ya da çok yakın: hemen daire yörüngeye (şimdiki yarıçapta).
                m_plan.singleBurn = true;
                m_plan.departureTime = time;
                m_plan.arrivalTime = time;
                for (int k = 0; k < 3; ++k) m_plan.aimR[k] = c.r[k];
            }
            else
            {
                double ph[3];
                for (int k = 0; k < 3; ++k) ph[k] = peri.r[k] / Len(peri.r);
                for (int k = 0; k < 3; ++k) m_plan.aimR[k] = ph[k] * rc;
                m_plan.singleBurn = std::fabs(Len(peri.r) - rc) < 0.01 * rc;
                m_plan.departureTime = time;
                m_plan.arrivalTime = time + tp;
            }
            m_plan.idealEpoch = time;
            for (int k = 0; k < 3; ++k) { m_plan.idealR[k] = c.r[k]; m_plan.idealV[k] = c.v[k]; }
            m_plan.tubeHalfWidth = std::max(tube.HalfWidth(rc), tube.relativeHalfWidth * rc);
        }
        else   // Escape
        {
            // Ana cisim merkezli Lambert: uydunun merkezinden (kalkış anı T) hedefin varıştaki konumuna; maliyet kaçış
            // (park yarıçapında hiperbol) + varışta hız eşleme. Sonra park yörüngesinde asimptotu v∞'ye en yakın itki anı.
            const CelestialFrame::Attractor& parent = list[static_cast<size_t>(it)];
            const double r0 = Len(c.r);
            double rp, ra, e;
            Kepler::Apsides(mu, c.r, c.v, rp, ra, e);
            if (e >= 1.0) { m_notice = "Kaçış planı için araç yörüngede olmalı."; return 0; }
            const double a = 0.5 * (rp + ra), period = 2.0 * Pi * std::sqrt(a * a * a / mu);
            double rt[3], vt[3];
            if (!CelestialFrame::LocalState(scene, *t, jd, rt, vt)) return 0;
            Kepler::State st, pb;
            {
                Kepler::State ti;
                CelestialFrame::LocalToInertial(f, rt, vt, ti.r, ti.v);
                if (!BodyInertial(scene, parent, jd, pb)) return 0;
                for (int k = 0; k < 3; ++k) { st.r[k] = ti.r[k] - pb.r[k]; st.v[k] = ti.v[k] - pb.v[k]; }
            }
            const double muP = parent.gm;
            struct Candidate { double T = 0, tof = 0, cost = HUGE_VAL; };
            auto evaluate = [&](double T, double tof, Candidate& best) {
                Kepler::State m, s;
                if (!BodyRelative(scene, home, parent, jd + T / Day, m) || !Kepler::Propagate(muP, st, T + tof, s)) return;
                double hm[3], v1[3], v2[3];
                Cross(m.r, m.v, hm);
                if (!Lambert::Solve(muP, m.r, s.r, tof, hm, v1, v2)) return;
                double vinf[3], d2[3];
                for (int k = 0; k < 3; ++k) { vinf[k] = v1[k] - m.v[k]; d2[k] = s.v[k] - v2[k]; }
                const double cost = PatchedConic::HyperbolicDv(mu, Len(vinf), r0) + Len(d2);
                if (cost < best.cost) best = Candidate{ T, tof, cost };
            };
            Candidate best;
            for (double T = period; T <= 2.0 * Day; T += 0.05 * Day)
                for (double tof = 2.5 * Day; tof <= 5.5 * Day + 1.0; tof += 0.1 * Day) evaluate(T, tof, best);
            if (best.cost == HUGE_VAL) { m_notice = "Dönüş aktarımı bulunamadı."; return 0; }
            {
                const Candidate coarse = best;
                for (double T = std::max(period, coarse.T - 0.05 * Day); T <= coarse.T + 0.05 * Day; T += 0.005 * Day)
                    for (double tof = coarse.tof - 0.1 * Day; tof <= coarse.tof + 0.1 * Day + 1.0; tof += 0.01 * Day) evaluate(T, tof, best);
            }
            {
                // Hedef alçak yörüngedeyse maliyet varış anına hedefin turu ölçeğinde duyarlıdır (ISS ~92 dk): uçuş süresi
                // 1 dk adımla hedefin bir turu boyunca, kalkış 0,1 saat adımla incelenir.
                double rpT, raT, eT;
                Kepler::Apsides(muP, st.r, st.v, rpT, raT, eT);
                const double aT = 0.5 * (rpT + raT), targetPeriod = eT < 1.0 ? 2.0 * Pi * std::sqrt(aT * aT * aT / muP) : 0.0;
                if (targetPeriod > 0.0 && targetPeriod < 0.2 * Day)
                {
                    const Candidate mid = best;
                    for (double T = std::max(period, mid.T - 0.005 * Day); T <= mid.T + 0.005 * Day; T += 0.1 * 3600.0)
                        for (double tof = mid.tof - 0.5 * targetPeriod; tof <= mid.tof + 0.5 * targetPeriod; tof += 60.0) evaluate(T, tof, best);
                }
            }
            if (best.cost > budget)
            {
                char b[160];
                std::snprintf(b, sizeof b, "Dönüş %.0f m/s istiyor, Δv bütçesi %.0f m/s: yetmiyor.", best.cost, limits.deltaV);
                m_notice = b;
                return 0;
            }
            Kepler::State m, s;
            if (!BodyRelative(scene, home, parent, jd + best.T / Day, m) || !Kepler::Propagate(muP, st, best.T + best.tof, s)) return 0;
            double hm[3], v1[3], v2[3];
            Cross(m.r, m.v, hm);
            if (!Lambert::Solve(muP, m.r, s.r, best.tof, hm, v1, v2)) return 0;
            for (int k = 0; k < 3; ++k) m_plan.vinf[k] = v1[k] - m.v[k];
            // İtki anı: kalkıştan önceki son turda (T − tur, T] asimptot yönü en iyi olan an.
            const PatchedConic::Escape esc = PatchedConic::PlanEscape(mu, c, m_plan.vinf, std::max(0.0, best.T - period), period);
            if (!esc.valid) { m_notice = "Kaçış itkisi bulunamadı."; return 0; }
            double lead = 0.0, burn = 0.0;
            bool main = false;
            Execution(esc.dv, axis, lead, burn, main);
            double when = esc.time;
            while (when < lead) when += period;   // dönme ve yarım itki için zaman kalmalı
            Kepler::State at;
            if (!Kepler::Propagate(mu, c, when, at)) return 0;
            const double vh = std::sqrt(Dot(m_plan.vinf, m_plan.vinf) + 2.0 * mu / Len(at.r));
            m_plan.centerBody = home.entity->id;
            m_plan.otherBody = parent.entity->id;
            m_plan.departureTime = time + when;
            m_plan.idealEpoch = m_plan.departureTime;
            for (int k = 0; k < 3; ++k) { m_plan.idealR[k] = at.r[k]; m_plan.idealV[k] = at.v[k] * vh / Len(at.v); }
            m_plan.arrivalTime = time + best.T + best.tof;
            m_plan.burnSeconds = burn;
            m_plan.mainEngine = main;
            m_plan.tubeHalfWidth = std::max(tube.HalfWidth(home.soi), tube.relativeHalfWidth * home.soi);
            if (esc.angle > 5.0 * Pi / 180.0)
            {
                char b[160];
                std::snprintf(b, sizeof b, "Park yörüngesi düzlemi kaçış yönünden %.0f° sapıyor: dönüşte düzeltme Δv'si büyür.", esc.angle * 180.0 / Pi);
                m_notice = b;
            }
        }
        m_plan.phase = PlanPhase::Transfer;
        if (kind != PlanKind::Escape) m_notice.clear();
        UpdateBodyPlan(scene, time);
        return m_plan.phase == PlanPhase::None ? 0 : 1;
    }

    void PilotAssist::UpdateBodyPlan(const Scene& scene, double time)
    {
        const Entity* center = CelestialFrame::FindCenter(scene);
        if (!center || !m_stateValid) { ClearPlan(); return; }
        const double jd = CelestialFrame::JulianDate(scene.environment, time);
        const CelestialFrame::FrameState f = CelestialFrame::FrameAt(scene.environment, jd);
        const AttractorList list = CelestialFrame::Attractors(scene, jd);
        const int ib = IndexOf(list, m_plan.centerBody);
        if (ib < 0) { ClearPlan(); return; }
        const int iv = CelestialFrame::DominantAttractor(list, m_r);
        // Etki alanı değişti: bir sonraki koniğin planına geç (ToBody → Capture, Escape → Rendezvous).
        if (iv != ib)
        {
            const PlanKind was = m_plan.kind;
            const AttitudeMode keep = mode;
            ClearPlan();
            MakePlan(scene, time);
            if (m_plan.phase != PlanPhase::None) mode = keep;
            if (m_plan.phase == PlanPhase::None && m_notice.empty())
                m_notice = was == PlanKind::ToBody ? "Etki alanına girildi: yakalama planı kurulamadı." : "Etki alanından çıkıldı: buluşma planı kurulamadı.";
            return;
        }
        const CelestialFrame::Attractor& home = list[static_cast<size_t>(ib)];
        const double mu = home.gm;
        Kepler::State c, hb;
        {
            Kepler::State ci;
            CelestialFrame::LocalToInertial(f, m_r, m_vSurface, ci.r, ci.v);
            if (!BodyInertial(scene, home, jd, hb)) return;
            for (int k = 0; k < 3; ++k) { c.r[k] = ci.r[k] - hb.r[k]; c.v[k] = ci.v[k] - hb.v[k]; }
        }
        const double lead = std::max(0.0, m_plan.departureTime - time);
        Kepler::State c0 = c;
        if (lead > 0.0 && !Kepler::Propagate(mu, c, lead, c0)) return;
        double dvi[3] = { 0, 0, 0 }, dva[3] = { 0, 0, 0 };
        double arrivalR[3] = { 0, 0, 0 };
        const double remaining = m_plan.arrivalTime - time;
        const CelestialFrame::Attractor* drawBody = &home;
        if (m_plan.kind == PlanKind::ToBody && m_plan.raise)
        {
            // Yeröte yükseltme: itki anında (sonra şimdiki durumda) hız yönünde, enerji raiseEnergy'ye (kazanılacak hız).
            const double r0 = Len(c0.r), v0 = Len(c0.v);
            const double energy = 0.5 * v0 * v0 - mu / r0;
            if (lead <= 0.0 && energy >= m_plan.raiseEnergy - 1.0)
            {
                if (time > m_plan.departureTime + 0.5 * m_plan.burnSeconds)
                {
                    const AttitudeMode keep = mode;
                    const std::string notice = m_notice;
                    ClearPlan();
                    MakePlan(scene, time);   // kalan aktarım (ya da bir yükseltme daha) yeni yörüngeden
                    if (m_plan.phase != PlanPhase::None) mode = keep;
                    else if (m_notice.empty()) m_notice = notice;
                    return;
                }
            }
            else
            {
                const double vt = std::sqrt(std::max(0.0, 2.0 * (m_plan.raiseEnergy + mu / r0)));
                for (int k = 0; k < 3; ++k) dvi[k] = (vt / v0 - 1.0) * c0.v[k];
            }
            for (int k = 0; k < 3; ++k) arrivalR[k] = c0.r[k];
        }
        else if (m_plan.kind == PlanKind::ToBody)
        {
            const int io = IndexOf(list, m_plan.otherBody);
            if (io < 0) { ClearPlan(); return; }
            const CelestialFrame::Attractor& body = list[static_cast<size_t>(io)];
            Kepler::State m;
            if (remaining <= lead + 1.0 || !BodyRelative(scene, body, home, jd + remaining / Day, m)) return;
            // Hedef cismin etki alanının iki katından yakında düzeltme yapılmaz: orada cismin çekimi iki cisim modelini bozar
            // (ana cisim merkezli Lambert gereksiz Δv ister); nişan düzeltmesi etki alanına girince yakalama planında yapılır.
            Kepler::State now;
            if (lead <= 0.0 && BodyRelative(scene, body, home, jd, now))
            {
                const double d[3] = { c.r[0] - now.r[0], c.r[1] - now.r[1], c.r[2] - now.r[2] };
                if (Len(d) < 2.0 * body.soi)
                {
                    for (double& x : m_plan.dv) x = 0.0;
                    return;
                }
            }
            for (int k = 0; k < 3; ++k) arrivalR[k] = m.r[k] + m_plan.aimR[k];
            double h[3], v1[3], v2[3];
            Cross(c0.r, c0.v, h);
            if (!Lambert::Solve(mu, c0.r, arrivalR, remaining - lead, h, v1, v2)) return;
            double vinf[3];
            for (int k = 0; k < 3; ++k) { dvi[k] = v1[k] - c0.v[k]; vinf[k] = v2[k] - m.v[k]; }
            // Varışta: yakalama Δv'sinin büyüklüğü (yön yakalama planında kurulur; burada v∞'nin tersi gösterilir).
            const double loi = PatchedConic::HyperbolicDv(body.gm, Len(vinf), m_plan.captureRadius);
            for (int k = 0; k < 3; ++k) dva[k] = -vinf[k] / std::max(Len(vinf), 1e-9) * loi;
        }
        else if (m_plan.kind == PlanKind::Capture)
        {
            // Hedef noktaya kalan süre kısaysa (ya da tek itki) daire yörüngeye giriş: kazanılacak hız v_c ĥ × r̂ − v.
            double h[3];
            Cross(c.r, c.v, h);
            auto circularize = [&](const Kepler::State& s, double out[3]) {
                double hs[3], dir[3];
                Cross(s.r, s.v, hs);
                Cross(hs, s.r, dir);
                const double l = Len(dir), vc = std::sqrt(mu / Len(s.r));
                for (int k = 0; k < 3; ++k) out[k] = dir[k] / l * vc - s.v[k];
            };
            double tLead = 0.0, burn = 0.0;
            bool main = false;
            double probe[3];
            circularize(c, probe);
            double axis[3];
            ThrustAxisInertial(scene, f.toLocal, axis);
            Execution(probe, axis, tLead, burn, main);
            if (m_plan.singleBurn || remaining <= tLead)
            {
                // Tabana ya da hedef noktaya varışta (itkinin ortası) daire yörünge Δv'si; vardıktan sonra şimdiki durumdan.
                Kepler::State at = c;
                if (remaining > 0.0 && !Kepler::Propagate(mu, c, remaining, at)) return;
                circularize(at, dvi);
                m_plan.departureTime = std::max(time, m_plan.arrivalTime);
                for (int k = 0; k < 3; ++k) arrivalR[k] = at.r[k];
                m_plan.burnSeconds = burn;
                m_plan.mainEngine = main;
                if (remaining <= 0.0 && Len(dvi) < 0.5)
                {
                    m_notice = "Yörüngeye girildi.";
                    ClearPlan();
                    return;
                }
            }
            else
            {
                for (int k = 0; k < 3; ++k) arrivalR[k] = m_plan.aimR[k];
                double v1[3], v2[3];
                if (!Lambert::Solve(mu, c.r, arrivalR, remaining, h, v1, v2)) return;
                for (int k = 0; k < 3; ++k) dvi[k] = v1[k] - c.v[k];
                if (Len(dvi) < 0.5) for (double& x : dvi) x = 0.0;   // düzeltme gerekmiyor
                Kepler::State at{};
                for (int k = 0; k < 3; ++k) { at.r[k] = arrivalR[k]; at.v[k] = v2[k]; }
                circularize(at, dva);
                m_plan.departureTime = time;
                double tl = 0.0, tb = 0.0;
                bool tm = false;
                Execution(dvi, axis, tl, tb, tm);
                m_plan.burnSeconds = tb;
                m_plan.mainEngine = tm;
            }
            for (int k = 0; k < 3; ++k) { m_plan.idealR[k] = c.r[k]; m_plan.idealV[k] = c.v[k] + dvi[k]; }
            m_plan.idealEpoch = time;
        }
        else   // Escape: itki anında (sonra şimdiki durumda) hız yönünde hiperbol hızına tamamlama (kazanılacak hız).
        {
            const double vi2 = Dot(m_plan.vinf, m_plan.vinf);
            const double vh = std::sqrt(vi2 + 2.0 * mu / Len(c0.r)), v = Len(c0.v);
            if (lead <= 0.0 && 0.5 * v * v - mu / Len(c0.r) >= 0.5 * vi2 - 0.5)
                for (double& x : dvi) x = 0.0;   // istenen enerjiye ulaşıldı
            else
                for (int k = 0; k < 3; ++k) dvi[k] = (vh / v - 1.0) * c0.v[k];
            for (int k = 0; k < 3; ++k) arrivalR[k] = c0.r[k];
        }
        CelestialMath::Apply(CelestialFrame::OrientationAt(scene.environment, jd + lead / Day).toLocal, dvi, m_plan.dv);
        CelestialMath::Apply(CelestialFrame::OrientationAt(scene.environment, jd + std::max(0.0, remaining) / Day).toLocal, dva, m_plan.arrivalDv);

        // Önerilen yol (dondurulmuş konik, plan anından) ve sapma yolu (itkisiz, şimdiden): cisme göre eylemsiz; bütün örnekler
        // cismin ŞU ANKİ konumu ve çerçevenin şu anki yönelimiyle sahneye taşınır (yamalı konik gösterimi: yol, cismin eylemsiz
        // çerçevesinde çizilen koniktir; yörünge çizgileri ve hedef yörünge tüneli de böyle çizilir, üst üste oturur). Her
        // örneği kendi anına taşımak dönen çerçevede yolu büker, cisim merkezliyken de cismin gelecekteki yerine kaydırır.
        // Kaçışta yol etki alanı sınırına dek çizilir.
        const Geometry::DVec3 cp = center->transform.position;
        double span = m_plan.arrivalTime - m_plan.planEpoch, ahead = std::max(0.0, remaining);
        if (m_plan.kind == PlanKind::Escape)
        {
            Kepler::State ideal0;
            for (int k = 0; k < 3; ++k) { ideal0.r[k] = m_plan.idealR[k]; ideal0.v[k] = m_plan.idealV[k]; }
            double tExit = 0.0;
            for (double dt = 600.0; dt <= 5.0 * Day; dt += 600.0)
            {
                Kepler::State p;
                if (!Kepler::Propagate(mu, ideal0, dt, p)) break;
                tExit = dt;
                if (Len(p.r) > home.soi) break;
            }
            span = m_plan.idealEpoch + tExit - m_plan.planEpoch;
            ahead = std::max(0.0, m_plan.idealEpoch + tExit - time);
        }
        if (m_plan.kind == PlanKind::Capture) { span = std::max(ahead, 600.0); ahead = span; m_plan.planEpoch = time; }
        constexpr int Samples = 96;
        m_plan.route.clear();
        m_plan.predicted.clear();
        m_plan.predictedInside.clear();
        Kepler::State ideal0, coast0;
        for (int k = 0; k < 3; ++k)
        {
            ideal0.r[k] = m_plan.idealR[k]; ideal0.v[k] = m_plan.idealV[k];
            coast0.r[k] = m_plan.coastR[k]; coast0.v[k] = m_plan.coastV[k];
        }
        if (m_plan.kind == PlanKind::Capture) coast0 = c;
        for (int j = 0; j <= Samples; ++j)
        {
            const double T = m_plan.planEpoch + span * j / Samples;
            const bool coasting = T < m_plan.departureTime;
            Kepler::State p;
            if (!Kepler::Propagate(mu, coasting ? coast0 : ideal0, coasting ? T - m_plan.planEpoch : T - m_plan.idealEpoch, p)) break;
            Geometry::DVec3 w;
            if (!ScenePoint(scene, *drawBody, cp, jd, p.r, w)) break;
            m_plan.route.push_back(w);
            const double dt = ahead * j / Samples;
            Kepler::State q;
            if (!Kepler::Propagate(mu, c, dt, q)) break;
            if (!ScenePoint(scene, *drawBody, cp, jd, q.r, w)) break;
            m_plan.predicted.push_back(w);
        }
        m_plan.frames.clear();
        if (!m_plan.route.empty())
        {
            double br[3], bv[3];
            CelestialFrame::AttractorState(scene, *drawBody, jd, br, bv);
            const Geometry::DVec3 up{ m_plan.route[0].x - cp.x - br[0], m_plan.route[0].y - cp.y - br[1], m_plan.route[0].z - cp.z - br[2] };
            m_plan.frames = RouteTube::Frames(m_plan.route, up);
        }
        for (const Geometry::DVec3& q : m_plan.predicted)
            m_plan.predictedInside.push_back(RouteTube::Inside(RouteTube::Project(m_plan.frames, q), m_plan.tubeHalfWidth) ? 1 : 0);
        m_plan.vehicleOffset = m_plan.predicted.empty() ? RouteTube::Offset{} : RouteTube::Project(m_plan.frames, m_plan.predicted[0]);
        ScenePoint(scene, *drawBody, cp, jd, arrivalR, m_plan.arrivalPoint);
    }
}
