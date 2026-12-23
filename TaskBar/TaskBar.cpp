// TaskBar.cpp : Application entry point and tray UI controller (Windows 7+).
//

#include "TaskBar.h"
#include "Log.h"
#include "UrlScheme.h"
#include "resource.h"

#include <commctrl.h>
#include <shellapi.h>
#include <strsafe.h>

#pragma comment(lib, "comctl32.lib")

#pragma comment(linker,"\"/manifestdependency:type='win32' \
name='Microsoft.Windows.Common-Controls' version='6.0.0.0' \
processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")

namespace {

constexpr UINT kTrayUid = 123;

constexpr UINT kMsgTrayNotify = WM_USER + 20;
constexpr UINT kCmdShow = WM_USER + 21;
constexpr UINT kCmdHide = WM_USER + 22;
constexpr UINT kCmdReload = WM_USER + 23;
constexpr UINT kCmdAbout = WM_USER + 24;
constexpr UINT kCmdExit = WM_USER + 25;
constexpr UINT kCmdReg = WM_USER + 26;
constexpr UINT kCmdUnreg = WM_USER + 27;
constexpr UINT kCmdAutorun = WM_USER + 28;

const wchar_t* const kAppName = L"Aria2 Manager";
const wchar_t* const kMutexName = L"Global\\Aria2ManagerMutex";
const wchar_t* const kAboutUrl = L"https://www.aria2e.com/";

struct UiStrings {
	const wchar_t* about;
	const wchar_t* show;
	const wchar_t* hide;
	const wchar_t* reg;
	const wchar_t* unreg;
	const wchar_t* autorun;
	const wchar_t* reload;
	const wchar_t* exit;
	bool isSimplifiedChinese;
};

const UiStrings& GetUiStrings() {
	static const UiStrings kZhHans = {
		L"关于", L"显示", L"隐藏", L"注册", L"注销", L"开机启动", L"重新载入", L"退出", true
	};
	static const UiStrings kZhHant = {
		L"關於", L"顯示", L"隱藏", L"注冊", L"注銷", L"開機啟動", L"重新載入", L"退出", false
	};
	static const UiStrings kEnUs = {
		L"About", L"Show", L"Hide", L"Register", L"UnRegister", L"Start on Boot", L"Reload", L"Exit", false
	};

	LANGID langId = GetUserDefaultUILanguage();
	if (PRIMARYLANGID(langId) == LANG_CHINESE) {
		WORD subLang = SUBLANGID(langId);
		if (subLang == SUBLANG_CHINESE_SIMPLIFIED || subLang == SUBLANG_CHINESE_SINGAPORE) {
			return kZhHans;
		}
		return kZhHant;
	}
	return kEnUs;
}

INT_PTR CALLBACK AboutDlgProc(HWND hDlg, UINT message, WPARAM wParam, LPARAM lParam) {
	switch (message) {
	case WM_INITDIALOG:
		return TRUE;
	case WM_COMMAND:
		if (LOWORD(wParam) == IDOK || LOWORD(wParam) == IDCANCEL) {
			EndDialog(hDlg, LOWORD(wParam));
			return TRUE;
		}
		if (LOWORD(wParam) == IDC_LINK && HIWORD(wParam) == STN_CLICKED) {
			ShellExecuteW(nullptr, L"open", kAboutUrl, nullptr, nullptr, SW_SHOWNORMAL);
			return TRUE;
		}
		break;
	case WM_CTLCOLORSTATIC:
		if (reinterpret_cast<HWND>(lParam) == GetDlgItem(hDlg, IDC_LINK)) {
			SetTextColor(reinterpret_cast<HDC>(wParam), RGB(0, 0, 255));
			SetBkMode(reinterpret_cast<HDC>(wParam), TRANSPARENT);
			return reinterpret_cast<INT_PTR>(GetStockObject(NULL_BRUSH));
		}
		break;
	case WM_SETCURSOR:
		if (reinterpret_cast<HWND>(wParam) == GetDlgItem(hDlg, IDC_LINK)) {
			SetCursor(LoadCursorW(nullptr, IDC_HAND));
			SetWindowLongPtrW(hDlg, DWLP_MSGRESULT, TRUE);
			return TRUE;
		}
		break;
	}
	return FALSE;
}

} // namespace

Aria2App::~Aria2App() {
	Shutdown();
}

int Aria2App::Run(HINSTANCE hInst, bool disableLogWindow) {
	hInst_ = hInst;
	disableLogWindow_ = disableLogWindow;
	wmTaskbarCreated_ = RegisterWindowMessageW(L"TaskbarCreated");

	if (!WinUtil::SetWorkingDirectoryToModuleDir()) {
		Log::Error(L"Failed to set current directory.");
	}
	LoadConfig();

	if (!AcquireSingleInstance()) {
		return 0;
	}
	if (!CreateMainWindow()) {
		return 1;
	}

	if (!disableLogWindow_) {
		processHost_.AttachConsoleTo(hWnd_, kCmdExit);
		if (showConsoleOnStart_) {
			ShowMainWindow();
		}
		else {
			ShowWindow(hWnd_, SW_HIDE);
		}
	}

	if (!StartChild()) {
		Shutdown();
		return 1;
	}

	Log::Info(L"Aria2 is starting...");
	Log::Info(L"Disable the log window by starting with --headless or --disable-log-window.");

	UpdateTrayIcon(NIM_ADD, !balloon_.empty());
	RegisterApplicationRestart(disableLogWindow_ ? L"--headless" : nullptr,
		RESTART_NO_CRASH | RESTART_NO_HANG);

	HACCEL hAccel = LoadAcceleratorsW(hInst_, MAKEINTRESOURCEW(IDC_TASKBAR));
	MSG msg = {};
	while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
		if (hAccel == nullptr || !TranslateAcceleratorW(msg.hwnd, hAccel, &msg)) {
			TranslateMessage(&msg);
			DispatchMessageW(&msg);
		}
	}

	Shutdown();
	return static_cast<int>(msg.wParam);
}

void Aria2App::LoadConfig() {
	windowClass_ = WinUtil::LoadResourceString(hInst_, IDC_TASKBAR);
	if (windowClass_.empty()) {
		windowClass_ = L"TASKBAR";
	}

	commandLine_ = WinUtil::LoadResourceString(hInst_, IDS_CMDLINE);

	std::wstring envBlob = WinUtil::LoadResourceString(hInst_, IDS_ENVIRONMENT);
	size_t start = 0;
	while (start < envBlob.size()) {
		size_t end = envBlob.find(L'\n', start);
		std::wstring line = (end == std::wstring::npos)
			? envBlob.substr(start)
			: envBlob.substr(start, end - start);
		if (!line.empty() && line.back() == L'\r') {
			line.pop_back();
		}
		size_t eq = line.find(L'=');
		if (eq != std::wstring::npos && eq > 0) {
			std::wstring key = line.substr(0, eq);
			std::wstring val = line.substr(eq + 1);
			SetEnvironmentVariableW(key.c_str(), val.c_str());
		}
		if (end == std::wstring::npos) {
			break;
		}
		start = end + 1;
	}

	title_ = WinUtil::GetEnvString(L"TASKBAR_TITLE");
	if (title_.empty()) {
		title_ = WinUtil::LoadResourceString(hInst_, IDS_APP_TITLE);
	}
	if (title_.empty()) {
		title_ = kAppName;
	}

	tooltip_ = WinUtil::GetEnvString(L"TASKBAR_TOOLTIP");
	if (!UrlScheme::IsRegistered()) {
		balloon_ = WinUtil::GetEnvString(GetUiStrings().isSimplifiedChinese ? L"TASKBAR_BALLOON_CN" : L"TASKBAR_BALLOON");
	}
	std::wstring visible = WinUtil::GetEnvString(L"TASKBAR_VISIBLE");
	showConsoleOnStart_ = (!visible.empty() && visible[0] != L'0');
}

bool Aria2App::AcquireSingleInstance() {
	HANDLE hMutex = CreateMutexW(nullptr, FALSE, kMutexName);
	DWORD err = GetLastError();
	if (hMutex == nullptr || err == ERROR_ALREADY_EXISTS) {
		if (hMutex != nullptr) {
			CloseHandle(hMutex);
		}
		HWND existing = FindWindowW(windowClass_.c_str(), nullptr);
		if (existing != nullptr) {
			PostMessageW(existing, WM_COMMAND, kCmdShow, 0);
		}
		return false;
	}
	hMutex_.Reset(hMutex);
	return true;
}

bool Aria2App::CreateMainWindow() {
	WNDCLASSEXW wcex = {};
	wcex.cbSize = sizeof(WNDCLASSEXW);
	wcex.style = CS_HREDRAW | CS_VREDRAW;
	wcex.lpfnWndProc = &Aria2App::StaticWndProc;
	wcex.hInstance = hInst_;
	wcex.hIcon = LoadIconW(hInst_, MAKEINTRESOURCEW(IDI_TASKBAR));
	wcex.hCursor = LoadCursorW(nullptr, IDC_ARROW);
	wcex.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
	wcex.lpszClassName = windowClass_.c_str();
	wcex.hIconSm = LoadIconW(hInst_, MAKEINTRESOURCEW(IDI_SMALL));

	if (!RegisterClassExW(&wcex)) {
		return false;
	}

	// Default 1280x800 (scaled by primary monitor DPI) centered on the primary monitor's work area.
	UINT dpi = 96;
	if (HDC hdc = GetDC(nullptr)) {
		int logPixelsX = GetDeviceCaps(hdc, LOGPIXELSX);
		if (logPixelsX > 0) {
			dpi = static_cast<UINT>(logPixelsX);
		}
		ReleaseDC(nullptr, hdc);
	}
	int winW = MulDiv(1280, static_cast<int>(dpi), 96);
	int winH = MulDiv(720, static_cast<int>(dpi), 96);
	int x = CW_USEDEFAULT;
	int y = CW_USEDEFAULT;

	POINT origin = { 0, 0 };
	HMONITOR primary = MonitorFromPoint(origin, MONITOR_DEFAULTTOPRIMARY);
	MONITORINFO mi = {};
	mi.cbSize = sizeof(MONITORINFO);
	if (GetMonitorInfoW(primary, &mi)) {
		int workW = mi.rcWork.right - mi.rcWork.left;
		int workH = mi.rcWork.bottom - mi.rcWork.top;
		if (winW > workW) winW = workW;
		if (winH > workH) winH = workH;
		x = mi.rcWork.left + (workW - winW) / 2;
		y = mi.rcWork.top + (workH - winH) / 2;
	}

	hWnd_ = CreateWindowExW(
		0,
		windowClass_.c_str(),
		title_.c_str(),
		WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
		x, y, winW, winH,
		nullptr,
		nullptr,
		hInst_,
		this
	);
	if (hWnd_ == nullptr) {
		return false;
	}

	ShowWindow(hWnd_, SW_HIDE);
	UpdateWindow(hWnd_);
	return true;
}

bool Aria2App::StartChild() {
	SetWindowTextW(hWnd_, title_.c_str());
	if (!processHost_.Start(commandLine_, disableLogWindow_)) {
		MessageBoxW(nullptr, L"Error: File 'aria2c.exe' not found.", commandLine_.c_str(), MB_OK | MB_ICONERROR);
		return false;
	}
	return true;
}

void Aria2App::ReloadChild() {
	if (!disableLogWindow_) {
		ShowMainWindow();
	}
	processHost_.Stop();
	if (!StartChild()) {
		DestroyWindow(hWnd_);
	}
}

void Aria2App::EnsureTrayIconHandle() {
	if (hTrayIcon_ != nullptr) {
		return;
	}
	// Load at least 32x32 from multi-size IDI_TASKBAR via WIC-backed LoadIconWithScaleDown
	// so the tray icon stays crisp on both 100% and HiDPI/multi-monitor taskbars.
	int cx = GetSystemMetrics(SM_CXSMICON);
	int cy = GetSystemMetrics(SM_CYSMICON);
	if (cx < 32) cx = 32;
	if (cy < 32) cy = 32;

	if (SUCCEEDED(LoadIconWithScaleDown(hInst_, MAKEINTRESOURCEW(IDI_TASKBAR), cx, cy, &hTrayIcon_)) && hTrayIcon_ != nullptr) {
		ownsTrayIcon_ = true;
	}
	else {
		hTrayIcon_ = LoadIconW(hInst_, MAKEINTRESOURCEW(IDI_TASKBAR));
		ownsTrayIcon_ = false;
	}
}

void Aria2App::UpdateTrayIcon(DWORD message, bool showBalloon) {
	if (hWnd_ == nullptr) {
		return;
	}
	EnsureTrayIconHandle();

	NOTIFYICONDATAW nid = {};
	nid.cbSize = sizeof(NOTIFYICONDATAW);
	nid.hWnd = hWnd_;
	nid.uID = kTrayUid;
	nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
	nid.uCallbackMessage = kMsgTrayNotify;
	nid.hIcon = hTrayIcon_;
	StringCchCopyW(nid.szTip, ARRAYSIZE(nid.szTip), tooltip_.c_str());

	if (showBalloon && !balloon_.empty()) {
		nid.uFlags |= NIF_INFO;
		nid.dwInfoFlags = NIIF_INFO;
		nid.uTimeout = 3000;
		StringCchCopyW(nid.szInfoTitle, ARRAYSIZE(nid.szInfoTitle), title_.c_str());
		StringCchCopyW(nid.szInfo, ARRAYSIZE(nid.szInfo), balloon_.c_str());
	}

	if (Shell_NotifyIconW(message, &nid)) {
		trayAdded_ = true;
	}
}

void Aria2App::RemoveTrayIcon() {
	if (!trayAdded_ || hWnd_ == nullptr) {
		return;
	}
	NOTIFYICONDATAW nid = {};
	nid.cbSize = sizeof(NOTIFYICONDATAW);
	nid.hWnd = hWnd_;
	nid.uID = kTrayUid;
	Shell_NotifyIconW(NIM_DELETE, &nid);
	trayAdded_ = false;
}

void Aria2App::ShowMainWindow() {
	if (hWnd_ == nullptr) {
		return;
	}
	ShowWindow(hWnd_, SW_SHOW);
	RECT rc = {};
	if (GetClientRect(hWnd_, &rc)) {
		processHost_.ResizeConsole(rc.right, rc.bottom, true);
	}
	SetForegroundWindow(hWnd_);
}

void Aria2App::ShowPopupMenu() {
	const UiStrings& ui = GetUiStrings();
	HMENU hMenu = CreatePopupMenu();
	if (hMenu == nullptr) {
		return;
	}

	AppendMenuW(hMenu, MF_STRING, kCmdAbout, ui.about);
	if (!disableLogWindow_) {
		if (!IsWindowVisible(hWnd_)) {
			AppendMenuW(hMenu, MF_STRING, kCmdShow, ui.show);
		}
		else {
			AppendMenuW(hMenu, MF_STRING, kCmdHide, ui.hide);
		}
	}

	if (!UrlScheme::IsRegistered()) {
		AppendMenuW(hMenu, MF_STRING, kCmdReg, ui.reg);
	}
	else {
		AppendMenuW(hMenu, MF_STRING, kCmdUnreg, ui.unreg);
	}

	UINT autoFlags = MF_STRING | (WinUtil::IsAutoStartupEnabled(kAppName) ? MF_CHECKED : MF_UNCHECKED);
	AppendMenuW(hMenu, autoFlags, kCmdAutorun, ui.autorun);
	AppendMenuW(hMenu, MF_STRING, kCmdReload, ui.reload);
	AppendMenuW(hMenu, MF_STRING, kCmdExit, ui.exit);

	POINT pt = {};
	GetCursorPos(&pt);
	SetForegroundWindow(hWnd_);
	TrackPopupMenu(hMenu, TPM_LEFTALIGN | TPM_RIGHTBUTTON, pt.x, pt.y, 0, hWnd_, nullptr);
	PostMessageW(hWnd_, WM_NULL, 0, 0);
	DestroyMenu(hMenu);
}

void Aria2App::Shutdown() {
	if (shutDown_) {
		return;
	}
	shutDown_ = true;

	processHost_.Shutdown();
	RemoveTrayIcon();

	if (hTrayIcon_ != nullptr && ownsTrayIcon_) {
		DestroyIcon(hTrayIcon_);
	}
	hTrayIcon_ = nullptr;
	ownsTrayIcon_ = false;

	hMutex_.Reset();
}

LRESULT Aria2App::HandleMessage(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
	if (message == wmTaskbarCreated_ && wmTaskbarCreated_ != 0) {
		UpdateTrayIcon(NIM_ADD, false);
		return 0;
	}

	switch (message) {
	case kMsgTrayNotify:
		if (lParam == WM_LBUTTONUP) {
			if (disableLogWindow_) {
				SetForegroundWindow(hwnd);
				ShowPopupMenu();
			}
			else if (IsWindowVisible(hwnd)) {
				ShowWindow(hwnd, SW_HIDE);
			}
			else {
				ShowMainWindow();
			}
		}
		else if (lParam == WM_RBUTTONUP) {
			SetForegroundWindow(hwnd);
			ShowPopupMenu();
		}
		return 0;

	case WM_COMMAND:
		switch (LOWORD(wParam)) {
		case kCmdShow:
			if (!disableLogWindow_) {
				ShowMainWindow();
			}
			return 0;
		case kCmdHide:
			if (!disableLogWindow_) {
				ShowWindow(hwnd, SW_HIDE);
			}
			return 0;
		case kCmdReg:
			if (UrlScheme::Register()) {
				MessageBoxW(nullptr, L"Register Aria2 to system successfully!", L"Success", MB_OK | MB_ICONINFORMATION);
			}
			else {
				MessageBoxW(nullptr, L"Register Aria2 to system failed, please run as administrator!", L"Failure", MB_OK | MB_ICONERROR);
			}
			return 0;
		case kCmdUnreg:
			if (UrlScheme::Unregister()) {
				MessageBoxW(nullptr, L"Unregister Aria2 from system successfully!", L"Success", MB_OK | MB_ICONINFORMATION);
			}
			else {
				MessageBoxW(nullptr, L"Unregister Aria2 from system failed, please run as administrator!", L"Failure", MB_OK | MB_ICONERROR);
			}
			return 0;
		case kCmdAutorun:
			if (WinUtil::IsAutoStartupEnabled(kAppName)) {
				WinUtil::DisableAutoStartup(kAppName);
			}
			else {
				WinUtil::EnableAutoStartup(kAppName);
			}
			return 0;
		case kCmdReload:
			ReloadChild();
			return 0;
		case kCmdAbout:
		case IDM_ABOUT:
			DialogBoxParamW(hInst_, MAKEINTRESOURCEW(IDD_ABOUTBOX), hwnd, AboutDlgProc, 0);
			return 0;
		case kCmdExit:
			DestroyWindow(hwnd);
			return 0;
		default:
			break;
		}
		break;

	case WM_SIZE:
		if (wParam != SIZE_MINIMIZED) {
			RECT rc = {};
			if (GetClientRect(hwnd, &rc)) {
				processHost_.ResizeConsole(rc.right, rc.bottom);
			}
		}
		return 0;

	case WM_GETMINMAXINFO: {
		MINMAXINFO* mmi = reinterpret_cast<MINMAXINFO*>(lParam);
		MONITORINFO mi = {};
		mi.cbSize = sizeof(MONITORINFO);
		if (GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTOPRIMARY), &mi)) {
			mmi->ptMaxSize.x = mi.rcMonitor.right - mi.rcMonitor.left;
			mmi->ptMaxSize.y = mi.rcMonitor.bottom - mi.rcMonitor.top;
			mmi->ptMaxPosition.x = mi.rcMonitor.left;
			mmi->ptMaxPosition.y = mi.rcMonitor.top;
			mmi->ptMaxTrackSize.x = mi.rcWork.right - mi.rcWork.left;
			mmi->ptMaxTrackSize.y = mi.rcWork.bottom - mi.rcWork.top;
		}
		return 0;
	}

	case WM_CLOSE:
		ShowWindow(hwnd, SW_HIDE);
		return 0;

	case WM_QUERYENDSESSION:
		return TRUE;

	case WM_ENDSESSION:
		if (wParam != FALSE) {
			Shutdown();
		}
		return 0;

	case WM_DESTROY:
		PostQuitMessage(0);
		return 0;
	}

	return DefWindowProcW(hwnd, message, wParam, lParam);
}

LRESULT CALLBACK Aria2App::StaticWndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
	Aria2App* self = nullptr;
	if (message == WM_NCCREATE) {
		CREATESTRUCTW* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
		self = static_cast<Aria2App*>(cs->lpCreateParams);
		SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
	}
	else {
		self = reinterpret_cast<Aria2App*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
	}

	if (self != nullptr) {
		return self->HandleMessage(hwnd, message, wParam, lParam);
	}
	return DefWindowProcW(hwnd, message, wParam, lParam);
}

int APIENTRY wWinMain(
	_In_ HINSTANCE hInstance,
	_In_opt_ HINSTANCE /*hPrevInstance*/,
	_In_ LPWSTR /*lpCmdLine*/,
	_In_ int /*nCmdShow*/) {
	bool disableLogWindow = false;
	std::wstring firstArg;

	int argc = 0;
	LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
	if (argv != nullptr) {
		for (int i = 1; i < argc; ++i) {
			if (argv[i] == nullptr) {
				continue;
			}
			if (wcscmp(argv[i], L"--disable-log-window") == 0 || wcscmp(argv[i], L"--headless") == 0) {
				disableLogWindow = true;
			}
			else if (firstArg.empty()) {
				firstArg = argv[i];
			}
		}
		LocalFree(argv);
	}

	if (!firstArg.empty()) {
		if (const wchar_t* rawBrowsePath = UrlScheme::MatchBrowse(firstArg.c_str())) {
			UrlScheme::HandleBrowse(rawBrowsePath);
			return 0;
		}
		if (!UrlScheme::IsStart(firstArg.c_str())) {
			return 0;
		}
	}

	Aria2App app;
	return app.Run(hInstance, disableLogWindow);
}
