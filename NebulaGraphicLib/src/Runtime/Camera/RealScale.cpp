#include "RealScale.h"

#include <algorithm>
#include <cmath>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace Nebula::RealScale
{
    bool MonitorHeight(void* nativeWindow, double& heightM, double& heightPx)
    {
#if defined(_WIN32)
        HMONITOR monitor = MonitorFromWindow(static_cast<HWND>(nativeWindow), MONITOR_DEFAULTTONEAREST);
        MONITORINFOEXW info{};
        info.cbSize = sizeof(info);
        if (!monitor || !GetMonitorInfoW(monitor, &info)) return false;
        // Fiziksel boy (mm): ekranın EDID bilgisinden (GetDeviceCaps VERTSIZE).
        HDC dc = CreateDCW(L"DISPLAY", info.szDevice, nullptr, nullptr);
        if (!dc) return false;
        const int mm = GetDeviceCaps(dc, VERTSIZE);
        DeleteDC(dc);
        const double px = double(info.rcMonitor.bottom - info.rcMonitor.top);
        if (mm <= 50 || px <= 0.0) return false;   // sanal ekranlar 0 ya da anlamsız değer verir
        heightM = mm / 1000.0;
        heightPx = px;
        return true;
#else
        (void)nativeWindow; (void)heightM; (void)heightPx;
        return false;
#endif
    }

    double VerticalFovDeg(double viewportPx, double screenPx, double screenHeightM, double eyeDistanceM)
    {
        const double h = screenHeightM * std::clamp(viewportPx / std::max(screenPx, 1.0), 0.0, 4.0);
        return 2.0 * std::atan(h / (2.0 * std::max(eyeDistanceM, 0.05))) * 180.0 / 3.14159265358979323846;
    }
}
