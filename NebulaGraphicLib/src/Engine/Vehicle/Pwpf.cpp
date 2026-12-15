#include "Pwpf.h"

#include <algorithm>
#include <cmath>

namespace Nebula::Pwpf
{
    int Step(const Settings& s, State& state, double u, double dt)
    {
        if (!(dt > 0.0)) return state.output;
        u = std::clamp(u, -1.0, 1.0);
        const double e = u - double(state.output);
        const double a = std::exp(-dt / std::max(s.timeConstant, 1e-6));
        state.filter = state.filter * a + s.gain * e * (1.0 - a);
        if (state.output == 0)
        {
            if (state.filter > s.onThreshold) state.output = 1;
            else if (state.filter < -s.onThreshold) state.output = -1;
        }
        else if (state.output > 0 ? state.filter < s.offThreshold : state.filter > -s.offThreshold)
        {
            state.output = 0;
        }
        return state.output;
    }
}
