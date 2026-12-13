#include "NBodyGravity.h"

#include <cmath>
#include <stdexcept>

namespace Nebula
{
    // Tek kaynak terimi. Aynı işlem sırası GPU gölgelendiricisinde de kullanılır (GpuGravity.cpp):
    // r² = (dx² + dy²) + dz², s = GM / r³, a += s·d.
    static inline void AddTerm(const PointMass& src, const double x[3], double a[3])
    {
        const double d[3] = { src.x[0] - x[0], src.x[1] - x[1], src.x[2] - x[2] };
        const double r2 = d[0] * d[0] + d[1] * d[1] + d[2] * d[2];
        if (r2 <= 0.0) return; // çakışık nokta kütleler: kuvvet tanımsız (cismin kendisi dahil)
        const double s = src.gm / (r2 * std::sqrt(r2));
        a[0] += s * d[0];
        a[1] += s * d[1];
        a[2] += s * d[2];
    }

    void FieldAt(const PointMass* sources, size_t k, const double x[3], double a[3])
    {
        a[0] = a[1] = a[2] = 0.0;
        for (size_t j = 0; j < k; ++j) AddTerm(sources[j], x, a);
    }

    void CpuGravity::Accelerations(const PointMass* bodies, size_t n, double* acc)
    {
        for (size_t i = 0; i < n; ++i)
        {
            double a[3] = { 0.0, 0.0, 0.0 };
            for (size_t j = 0; j < n; ++j)
                if (j != i) AddTerm(bodies[j], bodies[i].x, a);
            acc[3 * i + 0] = a[0];
            acc[3 * i + 1] = a[1];
            acc[3 * i + 2] = a[2];
        }
    }

    void CpuBatchPropagator::Propagate(const BatchPropagation& r, double* probes, size_t probeCount, double* samples)
    {
        if (!r.massiveTable && r.massiveCount > 0) throw std::invalid_argument("Propagate: kütleli cisim tablosu yok.");
        const double h = r.step, hh = 0.5 * h * h, h2 = 0.5 * h;
        const size_t k = r.massiveCount;
        const uint32_t sampleCount = r.sampleEvery > 0 ? r.steps / r.sampleEvery : 0;
        for (size_t i = 0; i < probeCount; ++i)
        {
            double* p = probes + 6 * i;
            double x[3] = { p[0], p[1], p[2] }, v[3] = { p[3], p[4], p[5] }, a[3], a1[3];
            FieldAt(r.massiveTable, k, x, a);
            for (uint32_t s = 0; s < r.steps; ++s)
            {
                for (int c = 0; c < 3; ++c) x[c] = x[c] + v[c] * h + a[c] * hh;
                FieldAt(r.massiveTable + static_cast<size_t>(s + 1) * k, k, x, a1);
                for (int c = 0; c < 3; ++c)
                {
                    v[c] = v[c] + (a[c] + a1[c]) * h2;
                    a[c] = a1[c];
                }
                if (samples && r.sampleEvery > 0 && (s + 1) % r.sampleEvery == 0)
                {
                    double* o = samples + (i * sampleCount + ((s + 1) / r.sampleEvery - 1)) * 3;
                    o[0] = x[0]; o[1] = x[1]; o[2] = x[2];
                }
            }
            p[0] = x[0]; p[1] = x[1]; p[2] = x[2];
            p[3] = v[0]; p[4] = v[1]; p[5] = v[2];
        }
    }

    void BuildMassiveTable(const PointMass* initial, double* velocities, size_t k, double step, uint32_t steps,
        IGravityAccelerator& gravity, std::vector<PointMass>& table)
    {
        table.assign(static_cast<size_t>(steps + 1) * k, PointMass{});
        for (size_t j = 0; j < k; ++j) table[j] = initial[j];
        if (k == 0) return;
        const double h = step, hh = 0.5 * h * h, h2 = 0.5 * h;
        std::vector<double> a(3 * k), a1(3 * k);
        gravity.Accelerations(table.data(), k, a.data());
        for (uint32_t s = 0; s < steps; ++s)
        {
            const PointMass* cur = table.data() + static_cast<size_t>(s) * k;
            PointMass* next = table.data() + static_cast<size_t>(s + 1) * k;
            for (size_t j = 0; j < k; ++j)
            {
                next[j].gm = cur[j].gm;
                for (int c = 0; c < 3; ++c) next[j].x[c] = cur[j].x[c] + velocities[3 * j + c] * h + a[3 * j + c] * hh;
            }
            gravity.Accelerations(next, k, a1.data());
            for (size_t q = 0; q < 3 * k; ++q)
            {
                velocities[q] = velocities[q] + (a[q] + a1[q]) * h2;
                a[q] = a1[q];
            }
        }
    }
}
