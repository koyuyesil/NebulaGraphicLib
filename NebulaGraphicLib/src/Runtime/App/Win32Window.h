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

	// Yapışkan / Süzme / Geçiş tuşlarının kısayolları (5 kez Shift, sağ Shift 8 s): oyun önde ve oynanırken kapatılır; açılan ileti
	// odağı alır ya da tuşları yok saydırır. Microsoft, "Disabling Shortcut Keys in Games". Kullanıcının açtığı özellik değişmez,
	// kayda yazılmaz; eski değerler bırakınca (ve yıkıcıda) geri konur.
	class ShortcutKeyGuard
	{
	public:
		ShortcutKeyGuard() = default;
		~ShortcutKeyGuard() { Suspend(false); }
		ShortcutKeyGuard(const ShortcutKeyGuard&) = delete;
		ShortcutKeyGuard& operator=(const ShortcutKeyGuard&) = delete;
		void Suspend(bool on);
	private:
		bool m_active = false;
		STICKYKEYS m_sticky{};
		FILTERKEYS m_filter{};
		TOGGLEKEYS m_toggle{};
	};

	class AppWindow
	{
	public:
		// show = false: pencere gizli kurulur, Show() ile (ilk kare sunulduktan sonra) görünür olur.
		AppWindow(uint32_t width, uint32_t height, const std::wstring& initialTitle, int x = CW_USEDEFAULT, int y = CW_USEDEFAULT,
			bool show = true);
		void Show(bool activate = true);
		~AppWindow();
		AppWindow(const AppWindow&) = delete;
		AppWindow& operator=(const AppWindow&) = delete;

		HWND GetHandle() const { return m_handle; }
		void GetPosition(int& x, int& y) const;
		void GetClientSize(uint32_t& width, uint32_t& height) const;
		bool PumpMessages();
		bool IsMinimized() const;
		void SetTitle(const std::string& title) const;
		// Kenarlıksız tam ekran: pencere, bulunduğu monitörün tamamını kaplar (görev çubuğu dahil).
		// Ekran modu değişmez (masaüstü çözünürlüğü), bu yüzden alt-tab hızlıdır ve DXGI tam ekranı gerekmez.
		void SetFullscreen(bool fullscreen);
		bool IsFullscreen() const { return m_fullscreen; }
		// İstemci alanını verilen boyuta getirir (pencereli kip).
		void SetClientSize(uint32_t width, uint32_t height);
		void Close() const;

	private:
		HWND m_handle = nullptr;
		bool m_fullscreen = false;
		LONG_PTR m_savedStyle = 0;
		RECT m_savedRect{};
	};
}
#endif
