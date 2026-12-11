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

		ExampleWindow::ExampleWindow(uint32_t width, uint32_t height, const std::wstring& initialTitle, int x, int y)
		{
			const HINSTANCE instance = GetModuleHandleW(nullptr);
			WNDCLASSEXW wc{};
			wc.cbSize = sizeof(wc);
			wc.style = CS_OWNDC; // OpenGL için kalıcı DC
			wc.lpfnWndProc = WindowProcedure;
			wc.hInstance = instance;
			wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
			wc.lpszClassName = L"NebulaGraphicLibExampleWindow";
			static bool registered = false; // pencere sınıfı süreç başına bir kez kaydedilir
			if (!registered)
			{
				if (!RegisterClassExW(&wc)) throw std::runtime_error("RegisterClassExW failed");
				registered = true;
			}
			RECT r{ 0, 0, static_cast<LONG>(width), static_cast<LONG>(height) };
			AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE);
			// Pencere çalışma alanından (görev çubuğu hariç ekran) büyükse sığdır.
			RECT workArea{};
			if (SystemParametersInfoW(SPI_GETWORKAREA, 0, &workArea, 0))
			{
				const LONG maxW = workArea.right - workArea.left;
				const LONG maxH = workArea.bottom - workArea.top;
				if (r.right - r.left > maxW) r.right = r.left + maxW;
				if (r.bottom - r.top > maxH) r.bottom = r.top + maxH;
			}
			m_handle = CreateWindowExW(0, wc.lpszClassName, initialTitle.c_str(), WS_OVERLAPPEDWINDOW,
				x, y, r.right - r.left, r.bottom - r.top, nullptr, nullptr, instance, nullptr);
			if (!m_handle) throw std::runtime_error("CreateWindowExW failed");
			DragAcceptFiles(m_handle, TRUE); // Gezgin'den model / sahne / betik bırakma
			ShowWindow(m_handle, SW_SHOW);
			UpdateWindow(m_handle);
		}

		ExampleWindow::~ExampleWindow()
		{
			if (m_handle && IsWindow(m_handle))
			{
				g_windowEvents.suppressQuit = true;
				DestroyWindow(m_handle);
				g_windowEvents.suppressQuit = false;
			}
		}

		void ExampleWindow::GetPosition(int& x, int& y) const
		{
			RECT wr{};
			GetWindowRect(m_handle, &wr);
			x = wr.left;
			y = wr.top;
		}

		void ExampleWindow::GetClientSize(uint32_t& width, uint32_t& height) const
		{
			RECT rc{};
			GetClientRect(m_handle, &rc);
			width = static_cast<uint32_t>(std::max<LONG>(1, rc.right - rc.left));
			height = static_cast<uint32_t>(std::max<LONG>(1, rc.bottom - rc.top));
		}

		bool ExampleWindow::PumpMessages()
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

		bool ExampleWindow::IsMinimized() const
		{
			return IsIconic(m_handle) != FALSE;
		}

		void ExampleWindow::SetTitle(const std::string& title) const
		{
			const int length = MultiByteToWideChar(CP_UTF8, 0, title.c_str(), -1, nullptr, 0);
			std::wstring wide(static_cast<size_t>(std::max(length, 1)), L'\0');
			MultiByteToWideChar(CP_UTF8, 0, title.c_str(), -1, wide.data(), length);
			SetWindowTextW(m_handle, wide.c_str());
		}
}
#endif
