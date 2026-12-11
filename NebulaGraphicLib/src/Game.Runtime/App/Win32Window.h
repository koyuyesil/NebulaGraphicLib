#pragma once

// Win32 uygulama penceresi: mesaj döngüsü, yeniden boyutlandırma olayları, ImGui girdi yönlendirmesi.

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>

#include <cstdint>
#include <string>
#include <vector>

namespace NebulaApp
{
	struct WindowEvents
	{
		uint32_t pendingWidth = 0;
		uint32_t pendingHeight = 0;
		bool resizePending = false;
		bool suppressQuit = false; // backend geçişinde pencere kapatılırken uygulama sonlanmasın
		std::vector<std::string> droppedFiles; // Gezgin'den pencereye bırakılan dosyalar (UTF-8); uygulama boşaltır
	};
	extern WindowEvents g_windowEvents;

	class ExampleWindow
	{
	public:
		ExampleWindow(uint32_t width, uint32_t height, const std::wstring& initialTitle, int x = CW_USEDEFAULT, int y = CW_USEDEFAULT);
		~ExampleWindow();
		ExampleWindow(const ExampleWindow&) = delete;
		ExampleWindow& operator=(const ExampleWindow&) = delete;

		HWND GetHandle() const { return m_handle; }
		void GetPosition(int& x, int& y) const;
		void GetClientSize(uint32_t& width, uint32_t& height) const;
		bool PumpMessages();
		bool IsMinimized() const;
		void SetTitle(const std::string& title) const;

	private:
		HWND m_handle = nullptr;
	};
}
#endif
