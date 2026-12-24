#include "Win32Window.h"

#if defined(_WIN32)
#include "imgui.h"
#include "imgui_impl_win32.h"

#include <algorithm>
#include <stdexcept>

#include <shellapi.h>
#pragma comment(lib, "shell32.lib")

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

namespace NebulaApp
{
	WindowEvents g_windowEvents;

	void ShortcutKeyGuard::Suspend(bool on)
	{
		if (on == m_active) return;
		if (on)
		{
			m_sticky.cbSize = sizeof(m_sticky); m_filter.cbSize = sizeof(m_filter); m_toggle.cbSize = sizeof(m_toggle);
			if (!SystemParametersInfoW(SPI_GETSTICKYKEYS, sizeof(m_sticky), &m_sticky, 0)
				|| !SystemParametersInfoW(SPI_GETFILTERKEYS, sizeof(m_filter), &m_filter, 0)
				|| !SystemParametersInfoW(SPI_GETTOGGLEKEYS, sizeof(m_toggle), &m_toggle, 0)) return;
		}
		STICKYKEYS s = m_sticky;
		FILTERKEYS f = m_filter;
		TOGGLEKEYS t = m_toggle;
		if (on)
		{
			if ((s.dwFlags & SKF_STICKYKEYSON) == 0) s.dwFlags &= ~DWORD(SKF_HOTKEYACTIVE | SKF_CONFIRMHOTKEY);
			if ((f.dwFlags & FKF_FILTERKEYSON) == 0) f.dwFlags &= ~DWORD(FKF_HOTKEYACTIVE | FKF_CONFIRMHOTKEY);
			if ((t.dwFlags & TKF_TOGGLEKEYSON) == 0) t.dwFlags &= ~DWORD(TKF_HOTKEYACTIVE | TKF_CONFIRMHOTKEY);
		}
		SystemParametersInfoW(SPI_SETSTICKYKEYS, sizeof(s), &s, 0);
		SystemParametersInfoW(SPI_SETFILTERKEYS, sizeof(f), &f, 0);
		SystemParametersInfoW(SPI_SETTOGGLEKEYS, sizeof(t), &t, 0);
		m_active = on;
	}

	namespace
	{
	LRESULT CALLBACK WindowProcedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
	{
		if (ImGui::GetCurrentContext() && ImGui_ImplWin32_WndProcHandler(window, message, wParam, lParam))
		{
			return 1;
		}

		switch (message)
		{
		case WM_SIZE:
			if (wParam != SIZE_MINIMIZED)
			{
				g_windowEvents.pendingWidth = LOWORD(lParam);
				g_windowEvents.pendingHeight = HIWORD(lParam);
				g_windowEvents.resizePending = true;
			}
			return 0;
		case WM_DROPFILES:
		{
			const HDROP drop = reinterpret_cast<HDROP>(wParam);
			const UINT count = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
			for (UINT i = 0; i < count; ++i)
			{
				const UINT length = DragQueryFileW(drop, i, nullptr, 0);
				std::wstring path(length, L'\0');
				DragQueryFileW(drop, i, path.data(), length + 1);
				const int n = WideCharToMultiByte(CP_UTF8, 0, path.c_str(), -1, nullptr, 0, nullptr, nullptr);
				std::string utf8(static_cast<size_t>(n > 0 ? n - 1 : 0), '\0');
				if (n > 1) WideCharToMultiByte(CP_UTF8, 0, path.c_str(), -1, utf8.data(), n, nullptr, nullptr);
				g_windowEvents.droppedFiles.push_back(utf8);
			}
			DragFinish(drop);
			return 0;
		}
		case WM_SYSCOMMAND:
			if ((wParam & 0xFFF0) == SC_KEYMENU) return 0; // Alt tuşu menüyü açıp döngüyü dondurmasın
			break;
		case WM_CLOSE:
			DestroyWindow(window);
			return 0;
		case WM_DESTROY:
			if (!g_windowEvents.suppressQuit) PostQuitMessage(0);
			return 0;
		default:
			break;
		}
		return DefWindowProcW(window, message, wParam, lParam);
	}
	}

		AppWindow::AppWindow(uint32_t width, uint32_t height, const std::wstring& initialTitle, int x, int y, bool show)
		{
			const HINSTANCE instance = GetModuleHandleW(nullptr);
			WNDCLASSEXW wc{};
			wc.cbSize = sizeof(wc);
			wc.style = CS_OWNDC; // OpenGL için kalıcı DC
			wc.lpfnWndProc = WindowProcedure;
			wc.hInstance = instance;
			wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
			// Çizici ilk kareyi sunana kadar pencere sistem tarafından silinir: siyah (beyaz parlama olmasın).
			wc.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
			wc.lpszClassName = L"NebulaGraphicLibAppWindow";
			static bool registered = false; // pencere sınıfı süreç başına bir kez kaydedilir
			if (!registered)
			{
				if (!RegisterClassExW(&wc)) throw std::runtime_error("RegisterClassExW failed");
				registered = true;
			}
			RECT r{ 0, 0, static_cast<LONG>(width), static_cast<LONG>(height) };
			// Süreç DPI farkında: çerçeve ölçüleri sistem DPI'ı ile hesaplanır.
			AdjustWindowRectExForDpi(&r, WS_OVERLAPPEDWINDOW, FALSE, 0, GetDpiForSystem());
			// Pencere çalışma alanından (görev çubuğu hariç ekran) büyükse sığdır; konum verilmemişse ortala
			// (varsayılan konumda alt kenar görev çubuğunun arkasında kalabiliyor).
			RECT workArea{};
			if (SystemParametersInfoW(SPI_GETWORKAREA, 0, &workArea, 0))
			{
				const LONG maxW = workArea.right - workArea.left;
				const LONG maxH = workArea.bottom - workArea.top;
				if (r.right - r.left > maxW) r.right = r.left + maxW;
				if (r.bottom - r.top > maxH) r.bottom = r.top + maxH;
				if (x == CW_USEDEFAULT || y == CW_USEDEFAULT)
				{
					x = workArea.left + (maxW - (r.right - r.left)) / 2;
					y = workArea.top + (maxH - (r.bottom - r.top)) / 2;
				}
			}
			m_handle = CreateWindowExW(0, wc.lpszClassName, initialTitle.c_str(), WS_OVERLAPPEDWINDOW,
				x, y, r.right - r.left, r.bottom - r.top, nullptr, nullptr, instance, nullptr);
			if (!m_handle) throw std::runtime_error("CreateWindowExW failed");
			DragAcceptFiles(m_handle, TRUE); // Gezgin'den model / sahne / betik bırakma
			if (show) Show();
		}

		void AppWindow::Show(bool activate)
		{
			if (IsWindowVisible(m_handle)) return;
			// activate = false: arka planda açılır (yakalama): kullanıcının penceresinden odak alınmaz.
			ShowWindow(m_handle, activate ? SW_SHOW : SW_SHOWNOACTIVATE);
			UpdateWindow(m_handle);
			if (activate) SetForegroundWindow(m_handle);
		}

		AppWindow::~AppWindow()
		{
			if (m_handle && IsWindow(m_handle))
			{
				g_windowEvents.suppressQuit = true;
				DestroyWindow(m_handle);
				g_windowEvents.suppressQuit = false;
			}
		}

		void AppWindow::GetPosition(int& x, int& y) const
		{
			RECT wr{};
			GetWindowRect(m_handle, &wr);
			x = wr.left;
			y = wr.top;
		}

		void AppWindow::GetClientSize(uint32_t& width, uint32_t& height) const
		{
			RECT rc{};
			GetClientRect(m_handle, &rc);
			width = static_cast<uint32_t>(std::max<LONG>(1, rc.right - rc.left));
			height = static_cast<uint32_t>(std::max<LONG>(1, rc.bottom - rc.top));
		}

		bool AppWindow::PumpMessages()
		{
			MSG msg{};
			while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE))
			{
				if (msg.message == WM_QUIT) return false;
				TranslateMessage(&msg);
				DispatchMessageW(&msg);
			}
			return true;
		}

		bool AppWindow::IsMinimized() const
		{
			return IsIconic(m_handle) != FALSE;
		}

		void AppWindow::SetTitle(const std::string& title) const
		{
			const int length = MultiByteToWideChar(CP_UTF8, 0, title.c_str(), -1, nullptr, 0);
			std::wstring wide(static_cast<size_t>(std::max(length, 1)), L'\0');
			MultiByteToWideChar(CP_UTF8, 0, title.c_str(), -1, wide.data(), length);
			SetWindowTextW(m_handle, wide.c_str());
		}

		void AppWindow::SetFullscreen(bool fullscreen)
		{
			if (fullscreen == m_fullscreen) return;
			if (fullscreen)
			{
				m_savedStyle = GetWindowLongPtrW(m_handle, GWL_STYLE);
				GetWindowRect(m_handle, &m_savedRect);
				MONITORINFO mi{};
				mi.cbSize = sizeof(mi);
				GetMonitorInfoW(MonitorFromWindow(m_handle, MONITOR_DEFAULTTONEAREST), &mi);
				SetWindowLongPtrW(m_handle, GWL_STYLE, (m_savedStyle & ~WS_OVERLAPPEDWINDOW) | WS_POPUP);
				SetWindowPos(m_handle, HWND_TOP, mi.rcMonitor.left, mi.rcMonitor.top, mi.rcMonitor.right - mi.rcMonitor.left,
					mi.rcMonitor.bottom - mi.rcMonitor.top, SWP_NOOWNERZORDER | SWP_FRAMECHANGED | (IsWindowVisible(m_handle) ? SWP_SHOWWINDOW : 0u));
			}
			else
			{
				SetWindowLongPtrW(m_handle, GWL_STYLE, m_savedStyle ? m_savedStyle : static_cast<LONG_PTR>(WS_OVERLAPPEDWINDOW | WS_VISIBLE));
				SetWindowPos(m_handle, nullptr, m_savedRect.left, m_savedRect.top, m_savedRect.right - m_savedRect.left,
					m_savedRect.bottom - m_savedRect.top, SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_FRAMECHANGED | SWP_SHOWWINDOW);
			}
			m_fullscreen = fullscreen;
		}

		void AppWindow::SetClientSize(uint32_t width, uint32_t height)
		{
			if (m_fullscreen) return;
			RECT r{ 0, 0, static_cast<LONG>(width), static_cast<LONG>(height) };
			AdjustWindowRect(&r, static_cast<DWORD>(GetWindowLongPtrW(m_handle, GWL_STYLE)), FALSE);
			SetWindowPos(m_handle, nullptr, 0, 0, r.right - r.left, r.bottom - r.top, SWP_NOMOVE | SWP_NOZORDER | SWP_NOOWNERZORDER);
		}

		void AppWindow::Close() const
		{
			PostMessageW(m_handle, WM_CLOSE, 0, 0);
		}
}
#endif
