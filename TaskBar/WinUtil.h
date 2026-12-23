#pragma once

#include "targetver.h"
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <string>

namespace WinUtil {

// Lightweight RAII wrapper for Win32 kernel HANDLEs.
class UniqueHandle {
public:
	UniqueHandle() = default;
	explicit UniqueHandle(HANDLE h) : h_(Normalize(h)) {}
	~UniqueHandle() { Reset(); }

	UniqueHandle(const UniqueHandle&) = delete;
	UniqueHandle& operator=(const UniqueHandle&) = delete;

	UniqueHandle(UniqueHandle&& other) noexcept : h_(other.h_) { other.h_ = nullptr; }
	UniqueHandle& operator=(UniqueHandle&& other) noexcept {
		if (this != &other) {
			Reset(other.h_);
			other.h_ = nullptr;
		}
		return *this;
	}

	void Reset(HANDLE h = nullptr) {
		if (h_ != nullptr) {
			CloseHandle(h_);
		}
		h_ = Normalize(h);
	}

	HANDLE Get() const { return h_; }
	explicit operator bool() const { return h_ != nullptr; }

private:
	static HANDLE Normalize(HANDLE h) {
		return (h == INVALID_HANDLE_VALUE) ? nullptr : h;
	}

	HANDLE h_ = nullptr;
};

// Lightweight RAII wrapper for Win32 registry HKEYs.
class UniqueRegKey {
public:
	UniqueRegKey() = default;
	explicit UniqueRegKey(HKEY h) : h_(h) {}
	~UniqueRegKey() { Reset(); }

	UniqueRegKey(const UniqueRegKey&) = delete;
	UniqueRegKey& operator=(const UniqueRegKey&) = delete;

	void Reset(HKEY h = nullptr) {
		if (h_ != nullptr) {
			RegCloseKey(h_);
		}
		h_ = h;
	}

	HKEY* Put() {
		Reset();
		return &h_;
	}

	HKEY Get() const { return h_; }
	explicit operator bool() const { return h_ != nullptr; }

private:
	HKEY h_ = nullptr;
};

// Scoped STA COM initialization.
class ComScope {
public:
	ComScope();
	~ComScope();

	ComScope(const ComScope&) = delete;
	ComScope& operator=(const ComScope&) = delete;

	bool Succeeded() const { return SUCCEEDED(hr_); }

private:
	HRESULT hr_;
};

std::wstring LoadResourceString(HINSTANCE hInst, UINT id);
std::wstring GetEnvString(const wchar_t* name);
std::wstring GetModulePath();
std::wstring GetQuotedModulePath();
bool SetWorkingDirectoryToModuleDir();

std::wstring ReadRegString(HKEY root, const wchar_t* subKey, const wchar_t* valueName);
bool WriteRegString(HKEY hKey, const wchar_t* valueName, const std::wstring& value);

bool IsAutoStartupEnabled(const wchar_t* appName);
bool EnableAutoStartup(const wchar_t* appName);
bool DisableAutoStartup(const wchar_t* appName);

} // namespace WinUtil
