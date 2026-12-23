#include "ProcessHost.h"
#include "Log.h"

namespace {

constexpr DWORD kChildExitTimeoutMs = 2000;
constexpr DWORD kEnableVtProcessing = 0x0004; // Win10 1511+; ignored on Win7.

PVOID volatile gCtrlTargetHwnd = nullptr;
LONG volatile gCtrlExitCmd = 0;

BOOL WINAPI ConsoleCtrlHandler(DWORD ctrlEvent) {
	HWND target = static_cast<HWND>(InterlockedCompareExchangePointer(&gCtrlTargetHwnd, nullptr, nullptr));
	switch (ctrlEvent) {
	case CTRL_C_EVENT:
		// Ignore Ctrl+C in the tray host; the child aria2c process handles it for graceful shutdown.
		return TRUE;
	case CTRL_CLOSE_EVENT:
		if (target != nullptr) {
			PostMessageW(target, WM_CLOSE, 0, 0);
		}
		return TRUE;
	case CTRL_LOGOFF_EVENT:
	case CTRL_SHUTDOWN_EVENT: {
		UINT exitCmd = static_cast<UINT>(InterlockedCompareExchange(&gCtrlExitCmd, 0, 0));
		if (target != nullptr && exitCmd != 0) {
			PostMessageW(target, WM_COMMAND, exitCmd, 0);
		}
		return TRUE;
	}
	default:
		return FALSE;
	}
}

} // namespace

ProcessHost::~ProcessHost() {
	Shutdown();
}

bool ProcessHost::AttachConsoleTo(HWND parentHwnd, UINT exitCmdId) {
	if (!AllocConsole()) {
		return false;
	}
	consoleAllocated_ = true;
	InterlockedExchangePointer(&gCtrlTargetHwnd, parentHwnd);
	InterlockedExchange(&gCtrlExitCmd, static_cast<LONG>(exitCmdId));

	SetConsoleCtrlHandler(ConsoleCtrlHandler, TRUE);

	HANDLE hStdOut = GetStdHandle(STD_OUTPUT_HANDLE);
	if (hStdOut != nullptr && hStdOut != INVALID_HANDLE_VALUE) {
		CONSOLE_SCREEN_BUFFER_INFO csbi = {};
		if (GetConsoleScreenBufferInfo(hStdOut, &csbi) && csbi.dwSize.Y < 2048) {
			COORD size = csbi.dwSize;
			size.Y = 2048;
			SetConsoleScreenBufferSize(hStdOut, size);
		}
		// Best-effort enable VT processing for aria2c output on Win10+; ignored on Win7.
		DWORD mode = 0;
		if (GetConsoleMode(hStdOut, &mode)) {
			SetConsoleMode(hStdOut, mode | kEnableVtProcessing);
		}
	}

	hConsole_ = GetConsoleWindow();
	if (hConsole_ != nullptr && parentHwnd != nullptr) {
		LONG style = GetWindowLongW(hConsole_, GWL_STYLE);
		style = (style | WS_CHILD) & ~(WS_POPUP | WS_CAPTION | WS_THICKFRAME | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX);
		SetWindowLongW(hConsole_, GWL_STYLE, style);
		SetParent(hConsole_, parentHwnd);

		RECT rc = {};
		if (GetClientRect(parentHwnd, &rc)) {
			SetWindowPos(hConsole_, nullptr, 0, 0, rc.right, rc.bottom, SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
		}
	}
	return true;
}

void ProcessHost::ResizeConsole(int width, int height, bool refreshFrame) const {
	if (hConsole_ == nullptr || width <= 0 || height <= 0) {
		return;
	}
	if (refreshFrame) {
		SetWindowPos(hConsole_, nullptr, 0, 0, width, height, SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
		RedrawWindow(hConsole_, nullptr, nullptr, RDW_INVALIDATE | RDW_FRAME);
	}
	else {
		MoveWindow(hConsole_, 0, 0, width, height, TRUE);
	}
}

void ProcessHost::EnsureJobObject() {
	if (jobInitialized_) {
		return;
	}
	jobInitialized_ = true;

	HANDLE hJob = CreateJobObjectW(nullptr, nullptr);
	if (hJob == nullptr) {
		return;
	}
	JOBOBJECT_EXTENDED_LIMIT_INFORMATION info = {};
	info.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
	if (SetInformationJobObject(hJob, JobObjectExtendedLimitInformation, &info, sizeof(info))) {
		hJob_.Reset(hJob);
	}
	else {
		CloseHandle(hJob);
	}
}

bool ProcessHost::Start(const std::wstring& commandLine, bool headless) {
	if (commandLine.empty()) {
		return false;
	}
	EnsureJobObject();
	headless_ = headless;

	std::wstring mutableCmd = commandLine;
	STARTUPINFOW si = {};
	si.cb = sizeof(STARTUPINFOW);
	si.dwFlags = STARTF_USESHOWWINDOW;
	si.wShowWindow = SW_SHOWNORMAL;

	DWORD creationFlags = headless ? CREATE_NO_WINDOW : 0;
	PROCESS_INFORMATION pi = {};
	if (!CreateProcessW(nullptr, &mutableCmd[0], nullptr, nullptr, FALSE, creationFlags, nullptr, nullptr, &si, &pi)) {
		Log::Error(L"Execute \"%ls\" failed! Error = %lu", commandLine.c_str(), GetLastError());
		return false;
	}

	CloseHandle(pi.hThread);
	hProcess_.Reset(pi.hProcess);
	pid_ = pi.dwProcessId;

	// Best-effort job assignment; Win7 does not support nested jobs if host is already in one.
	if (hJob_) {
		AssignProcessToJobObject(hJob_.Get(), hProcess_.Get());
	}
	return true;
}

void ProcessHost::Stop() {
	if (!hProcess_) {
		pid_ = 0;
		return;
	}
	if (WaitForSingleObject(hProcess_.Get(), 0) == WAIT_OBJECT_0) {
		hProcess_.Reset();
		pid_ = 0;
		return;
	}

	bool attachedHeadless = false;
	if (headless_ && !consoleAllocated_ && pid_ != 0) {
		if (AttachConsole(pid_)) {
			attachedHeadless = true;
			SetConsoleCtrlHandler(ConsoleCtrlHandler, TRUE);
		}
	}

	if (consoleAllocated_ || attachedHeadless) {
		GenerateConsoleCtrlEvent(CTRL_C_EVENT, 0);
	}

	DWORD waitResult = WaitForSingleObject(hProcess_.Get(), kChildExitTimeoutMs);
	bool stoppedCleanly = (waitResult == WAIT_OBJECT_0);
	if (!stoppedCleanly) {
		if (TerminateProcess(hProcess_.Get(), 0)) {
			WaitForSingleObject(hProcess_.Get(), kChildExitTimeoutMs);
		}
	}

	if (attachedHeadless) {
		FreeConsole();
		SetConsoleCtrlHandler(ConsoleCtrlHandler, FALSE);
	}

	if (stoppedCleanly) {
		Log::Info(L"Child process quit gracefully.");
	}

	hProcess_.Reset();
	pid_ = 0;
}

void ProcessHost::Shutdown() {
	Stop();
	hJob_.Reset();
	if (consoleAllocated_) {
		SetConsoleCtrlHandler(ConsoleCtrlHandler, FALSE);
		InterlockedExchangePointer(&gCtrlTargetHwnd, nullptr);
		InterlockedExchange(&gCtrlExitCmd, 0);
		hConsole_ = nullptr;
		consoleAllocated_ = false;
	}
}
