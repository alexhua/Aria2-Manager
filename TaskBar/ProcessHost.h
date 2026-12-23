#pragma once

#include "WinUtil.h"

// Manages the embedded console window, Win7-safe Job Object, and aria2c child process lifecycle.
class ProcessHost {
public:
	ProcessHost() = default;
	~ProcessHost();

	ProcessHost(const ProcessHost&) = delete;
	ProcessHost& operator=(const ProcessHost&) = delete;

	bool AttachConsoleTo(HWND parentHwnd, UINT exitCmdId);
	void ResizeConsole(int width, int height, bool refreshFrame = false) const;

	bool Start(const std::wstring& commandLine, bool headless);
	void Stop();
	void Shutdown();

private:
	void EnsureJobObject();

	WinUtil::UniqueHandle hJob_;
	WinUtil::UniqueHandle hProcess_;
	DWORD pid_ = 0;
	HWND hConsole_ = nullptr;
	bool jobInitialized_ = false;
	bool consoleAllocated_ = false;
	bool headless_ = false;
};
