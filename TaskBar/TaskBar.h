#pragma once

#include "WinUtil.h"
#include "ProcessHost.h"

class Aria2App {
public:
	Aria2App() = default;
	~Aria2App();

	Aria2App(const Aria2App&) = delete;
	Aria2App& operator=(const Aria2App&) = delete;

	int Run(HINSTANCE hInst, bool disableLogWindow);

private:
	void LoadConfig();
	bool AcquireSingleInstance();
	bool CreateMainWindow();
	bool StartChild();
	void ReloadChild();
	void EnsureTrayIconHandle();
	void UpdateTrayIcon(DWORD message, bool showBalloon);
	void RemoveTrayIcon();
	void ShowMainWindow();
	void ShowPopupMenu();
	void Shutdown();

	LRESULT HandleMessage(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);
	static LRESULT CALLBACK StaticWndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);

	HINSTANCE hInst_ = nullptr;
	HWND hWnd_ = nullptr;
	UINT wmTaskbarCreated_ = 0;

	WinUtil::UniqueHandle hMutex_;
	ProcessHost processHost_;

	HICON hTrayIcon_ = nullptr;
	bool ownsTrayIcon_ = false;
	bool trayAdded_ = false;
	bool disableLogWindow_ = false;
	bool showConsoleOnStart_ = false;
	bool shutDown_ = false;

	std::wstring windowClass_;
	std::wstring title_;
	std::wstring tooltip_;
	std::wstring balloon_;
	std::wstring commandLine_;
};
