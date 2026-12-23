#include "WinUtil.h"
#include "Log.h"

#include <objbase.h>

namespace WinUtil {

namespace {

const wchar_t* const kRunSubKey = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";

} // namespace

ComScope::ComScope() : hr_(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)) {}

ComScope::~ComScope() {
	if (SUCCEEDED(hr_)) {
		CoUninitialize();
	}
}

std::wstring LoadResourceString(HINSTANCE hInst, UINT id) {
	const wchar_t* ptr = nullptr;
	int len = LoadStringW(hInst, id, reinterpret_cast<LPWSTR>(&ptr), 0);
	if (len <= 0 || ptr == nullptr) {
		return std::wstring();
	}
	return std::wstring(ptr, static_cast<size_t>(len));
}

std::wstring GetEnvString(const wchar_t* name) {
	DWORD len = GetEnvironmentVariableW(name, nullptr, 0);
	if (len == 0) {
		return std::wstring();
	}
	std::wstring value(len, L'\0');
	DWORD written = GetEnvironmentVariableW(name, &value[0], len);
	if (written == 0 || written >= len) {
		return std::wstring();
	}
	value.resize(written);
	return value;
}

std::wstring GetModulePath() {
	std::wstring buf(MAX_PATH, L'\0');
	for (;;) {
		DWORD len = GetModuleFileNameW(nullptr, &buf[0], static_cast<DWORD>(buf.size()));
		if (len == 0) {
			return std::wstring();
		}
		if (len < buf.size()) {
			buf.resize(len);
			return buf;
		}
		if (buf.size() >= 32768) {
			return std::wstring();
		}
		buf.resize(buf.size() * 2);
	}
}

std::wstring GetQuotedModulePath() {
	std::wstring path = GetModulePath();
	if (path.empty()) {
		return std::wstring();
	}
	return L"\"" + path + L"\"";
}

bool SetWorkingDirectoryToModuleDir() {
	std::wstring modulePath = GetModulePath();
	size_t slashPos = modulePath.find_last_of(L'\\');
	if (slashPos == std::wstring::npos) {
		return false;
	}
	std::wstring dir = modulePath.substr(0, slashPos);
	if (!SetCurrentDirectoryW(dir.c_str())) {
		return false;
	}
	SetEnvironmentVariableW(L"CWD", dir.c_str());
	return true;
}

std::wstring ReadRegString(HKEY root, const wchar_t* subKey, const wchar_t* valueName) {
	DWORD dataBytes = 0;
	LSTATUS status = RegGetValueW(root, subKey, valueName, RRF_RT_REG_SZ, nullptr, nullptr, &dataBytes);
	if (status != ERROR_SUCCESS || dataBytes < sizeof(wchar_t)) {
		return std::wstring();
	}

	std::wstring result(dataBytes / sizeof(wchar_t), L'\0');
	status = RegGetValueW(root, subKey, valueName, RRF_RT_REG_SZ, nullptr, &result[0], &dataBytes);
	if (status != ERROR_SUCCESS) {
		return std::wstring();
	}

	while (!result.empty() && result.back() == L'\0') {
		result.pop_back();
	}
	return result;
}

bool WriteRegString(HKEY hKey, const wchar_t* valueName, const std::wstring& value) {
	DWORD byteLen = static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t));
	return RegSetValueExW(
		hKey,
		valueName,
		0,
		REG_SZ,
		reinterpret_cast<const BYTE*>(value.c_str()),
		byteLen
	) == ERROR_SUCCESS;
}

bool IsAutoStartupEnabled(const wchar_t* appName) {
	if (appName == nullptr) {
		return false;
	}
	std::wstring expected = GetQuotedModulePath();
	if (expected.empty()) {
		return false;
	}
	std::wstring actual = ReadRegString(HKEY_CURRENT_USER, kRunSubKey, appName);
	return !actual.empty() && _wcsicmp(actual.c_str(), expected.c_str()) == 0;
}

bool EnableAutoStartup(const wchar_t* appName) {
	if (appName == nullptr) {
		return false;
	}
	std::wstring quoted = GetQuotedModulePath();
	if (quoted.empty()) {
		return false;
	}
	UniqueRegKey hKey;
	if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunSubKey, 0, KEY_SET_VALUE, hKey.Put()) != ERROR_SUCCESS) {
		Log::Error(L"Failed to open Run registry key.");
		return false;
	}
	if (!WriteRegString(hKey.Get(), appName, quoted)) {
		Log::Error(L"Failed to enable Start-on-Boot.");
		return false;
	}
	Log::Info(L"Start-on-Boot is enabled.");
	return true;
}

bool DisableAutoStartup(const wchar_t* appName) {
	if (appName == nullptr) {
		return false;
	}
	UniqueRegKey hKey;
	if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunSubKey, 0, KEY_SET_VALUE, hKey.Put()) != ERROR_SUCCESS) {
		Log::Error(L"Failed to open Run registry key.");
		return false;
	}
	if (RegDeleteValueW(hKey.Get(), appName) != ERROR_SUCCESS) {
		Log::Error(L"Failed to disable Start-on-Boot.");
		return false;
	}
	Log::Info(L"Start-on-Boot is disabled.");
	return true;
}

} // namespace WinUtil
