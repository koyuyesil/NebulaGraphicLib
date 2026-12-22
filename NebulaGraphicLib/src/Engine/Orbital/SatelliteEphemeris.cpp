#include "SatelliteEphemeris.h"

#include <algorithm>
#include <cmath>

namespace Nebula
{
    namespace Orbital
    {
        namespace
        {
            constexpr double Day = 86400.0;

            // Dünya uydusunda Ay ve Güneş; diğerlerinde Güneş (Ay uydusunda Dünya da). Gezegenlerin gelgiti ≤ 10⁻¹⁰ m/s².
            std::vector<Ephemeris::Body> Perturbers(Ephemeris::Body parent)
            {
                using Body = Ephemeris::Body;
                if (parent == Body::Sun) return {};
                if (parent == Body::Earth) return { Body::Moon, Body::Sun };
                if (parent == Body::Moon) return { Body::Earth, Body::Sun };
                return { Body::Sun };
            }

            NBodyPropagator MakePropagator(Ephemeris::Body parent)
            {
                // Düğümler art arda eklenir, hata birikir: düğüm başına mikrometre düzeyi tolerans.
                NBodyPropagator p(parent, Perturbers(parent), 1e-13, 1e-6);
                p.SetOblateness(true);
                return p;
            }
        }

        SatelliteEphemeris::SatelliteEphemeris(Ephemeris::Body parent, const Kepler::Elements& elements, double epochJd)
            : m_parent(parent), m_elements(elements), m_epochJd(epochJd), m_kernel(Ephemeris::ActiveKernel()), m_propagator(MakePropagator(parent))
        {
            const Kepler::State s = Kepler::FromElements(Ephemeris::Info(parent).gm, elements);
            CartesianState c;
            for (int k = 0; k < 3; ++k) { c.r[k] = s.r[k]; c.v[k] = s.v[k]; }
            m_forward.push_back(MakeNode(epochJd, c));
            m_backward = m_forward;
        }

        bool SatelliteEphemeris::Matches(Ephemeris::Body parent, const Kepler::Elements& e, double epochJd) const
        {
            return m_kernel == Ephemeris::ActiveKernel() && parent == m_parent && epochJd == m_epochJd && e.a == m_elements.a && e.e == m_elements.e &&
                e.inclinationDeg == m_elements.inclinationDeg && e.raanDeg == m_elements.raanDeg &&
                e.argPeriapsisDeg == m_elements.argPeriapsisDeg && e.meanAnomalyDeg == m_elements.meanAnomalyDeg;
        }

        SatelliteEphemeris::Node SatelliteEphemeris::MakeNode(double jd, const CartesianState& s) const
        {
            Node n;
            for (int k = 0; k < 3; ++k) { n.r[k] = s.r[k]; n.v[k] = s.v[k]; }
            m_propagator.Acceleration(jd, s.r, n.a);
            return n;
        }

        const SatelliteEphemeris::Node& SatelliteEphemeris::NodeAt(long long index)
        {
            std::vector<Node>& side = index >= 0 ? m_forward : m_backward;
            const double direction = index >= 0 ? 1.0 : -1.0;
            const size_t want = static_cast<size_t>(index >= 0 ? index : -index);
            while (side.size() <= want)
            {
                const Node& last = side.back();
                CartesianState s;
                for (int k = 0; k < 3; ++k) { s.r[k] = last.r[k]; s.v[k] = last.v[k]; }
                const double from = static_cast<double>(side.size() - 1), to = static_cast<double>(side.size());
                const double jd1 = m_epochJd + direction * to * Interval / Day;
                // Süre jd farkından değil tam aralıktan alınır: jd'nin çözünürlüğü (~40 µs) uydunun hızında ~0,3 m eder.
                m_propagator.PropagateSeconds(m_epochJd + direction * from * Interval / Day, s, direction * Interval);
                side.push_back(MakeNode(jd1, s));
            }
            return side[want];
        }

        Kepler::State SatelliteEphemeris::At(double jd)
        {
            const double t = (jd - m_epochJd) * Day;
            const double cell = std::floor(t / Interval);
            const long long i = static_cast<long long>(cell);
            const Node n1 = NodeAt(i + 1), n0 = NodeAt(i);   // kopya: çizelge büyürken başvuru geçersizleşir
            const double u = t / Interval - cell, h = Interval;
            const double u2 = u * u, u3 = u2 * u, u4 = u3 * u, u5 = u4 * u;
            // Beşinci derece Hermite taban işlevleri ve türevleri (u = 0..1)
            const double h0 = 1 - 10 * u3 + 15 * u4 - 6 * u5, h1 = u - 6 * u3 + 8 * u4 - 3 * u5, h2 = 0.5 * (u2 - 3 * u3 + 3 * u4 - u5);
            const double h3 = 0.5 * (u3 - 2 * u4 + u5), h4 = -4 * u3 + 7 * u4 - 3 * u5, h5 = 10 * u3 - 15 * u4 + 6 * u5;
            const double d0 = -30 * u2 + 60 * u3 - 30 * u4, d1 = 1 - 18 * u2 + 32 * u3 - 15 * u4, d2 = 0.5 * (2 * u - 9 * u2 + 12 * u3 - 5 * u4);
            const double d3 = 0.5 * (3 * u2 - 8 * u3 + 5 * u4), d4 = -12 * u2 + 28 * u3 - 15 * u4, d5 = 30 * u2 - 60 * u3 + 30 * u4;
            Kepler::State s;
            for (int k = 0; k < 3; ++k)
            {
                s.r[k] = h0 * n0.r[k] + h1 * h * n0.v[k] + h2 * h * h * n0.a[k] + h3 * h * h * n1.a[k] + h4 * h * n1.v[k] + h5 * n1.r[k];
                s.v[k] = (d0 * n0.r[k] + d5 * n1.r[k]) / h + d1 * n0.v[k] + d4 * n1.v[k] + h * (d2 * n0.a[k] + d3 * n1.a[k]);
            }
            return s;
        }

        Kepler::State SatelliteEphemeris::State(Ephemeris::Body parent, const Kepler::Elements& elements, double epochJd, double jd)
        {
            constexpr size_t MaxTables = 32;
            thread_local std::vector<SatelliteEphemeris> tables;
            for (SatelliteEphemeris& t : tables)
                if (t.Matches(parent, elements, epochJd)) return t.At(jd);
            if (tables.size() >= MaxTables) tables.erase(tables.begin());   // eski sahnelerin çizelgeleri
            tables.emplace_back(parent, elements, epochJd);
            return tables.back().At(jd);
        }
    }
}
