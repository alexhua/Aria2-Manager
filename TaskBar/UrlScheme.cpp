#include "UrlScheme.h"
#include "WinUtil.h"

#include <shellapi.h>
#include <shlwapi.h>
#include <shlobj.h>

#pragma comment(lib, "shlwapi.lib")

namespace UrlScheme {

namespace {

const wchar_t* const kSchemeStart = L"aria2://start/";
const wchar_t* const kSchemeStartNoSlash = L"aria2://start";
const wchar_t* const kBrowsePrefixes[] = {
	L"aria2://browse?path=",
	L"aria2://browse/?path=",
	L"aria2://browse/path=",
};

int HexVal(wchar_t ch) {
	if (ch >= L'0' && ch <= L'9') return ch - L'0';
	if (ch >= L'a' && ch <= L'f') return ch - L'a' + 10;
	if (ch >= L'A' && ch <= L'F') return ch - L'A' + 10;
	return -1;
}

void AppendEncodedBytes(const std::string& bytes, std::wstring& out) {
	if (bytes.empty()) {
		return;
	}
	const int srcLen = static_cast<int>(bytes.size());
	int wideLen = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, bytes.data(), srcLen, nullptr, 0);
	UINT codePage = CP_UTF8;
	DWORD flags = MB_ERR_INVALID_CHARS;
	if (wideLen <= 0) {
		// Fall back to system ANSI code page for non-UTF-8 byte sequences.
		codePage = CP_ACP;
		flags = 0;
		wideLen = MultiByteToWideChar(codePage, flags, bytes.data(), srcLen, nullptr, 0);
	}
	if (wideLen > 0) {
		size_t oldSize = out.size();
		out.resize(oldSize + static_cast<size_t>(wideLen));
		MultiByteToWideChar(codePage, flags, bytes.data(), srcLen, &out[oldSize], wideLen);
	}
}

std::wstring BuildSchemeCommand() {
	std::wstring quoted = WinUtil::GetQuotedModulePath();
	if (quoted.empty()) {
		return std::wstring();
	}
	return quoted + L" \"%1\"";
}

} // namespace

std::wstring PercentDecodeUtf8(const wchar_t* src) {
	std::wstring out;
	if (src == nullptr) {
		return out;
	}

	std::string pctBytes;
	for (const wchar_t* p = src; *p != L'\0'; ) {
		if (*p == L'%' && p[1] != L'\0' && p[2] != L'\0') {
			int hi = HexVal(p[1]);
			int lo = HexVal(p[2]);
			if (hi >= 0 && lo >= 0) {
				pctBytes.push_back(static_cast<char>((hi << 4) | lo));
				p += 3;
				continue;
			}
		}
		if (!pctBytes.empty()) {
			AppendEncodedBytes(pctBytes, out);
			pctBytes.clear();
		}
		out.push_back(*p);
		++p;
	}
	if (!pctBytes.empty()) {
		AppendEncodedBytes(pctBytes, out);
	}
	return out;
}

const wchar_t* MatchBrowse(const wchar_t* arg) {
	if (arg == nullptr) {
		return nullptr;
	}
	for (const wchar_t* prefix : kBrowsePrefixes) {
		size_t len = wcslen(prefix);
		if (_wcsnicmp(arg, prefix, len) == 0) {
			return arg + len;
		}
	}
	return nullptr;
}

bool IsStart(const wchar_t* arg) {
	if (arg == nullptr) {
		return false;
	}
	return _wcsicmp(arg, kSchemeStart) == 0 || _wcsicmp(arg, kSchemeStartNoSlash) == 0;
}

void HandleBrowse(const wchar_t* rawPath) {
	std::wstring path = PercentDecodeUtf8(rawPath);
	if (path.empty()) {
		return;
	}

	// Normalize slashes and collapse duplicate backslashes (preserving UNC leading "\\")
	// because ILCreateFromPathW rejects forward slashes and redundant separators.
	if (!PathIsURLW(path.c_str())) {
		std::wstring normalized;
		normalized.reserve(path.size());
		for (size_t i = 0; i < path.size(); ++i) {
			wchar_t ch = (path[i] == L'/') ? L'\\' : path[i];
			if (ch == L'\\' && !normalized.empty() && normalized.back() == L'\\' && normalized.size() > 1) {
				continue;
			}
			normalized.push_back(ch);
		}
		path.swap(normalized);
	}

	if (PathIsDirectoryW(path.c_str())) {
		ShellExecuteW(nullptr, L"open", path.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
		return;
	}

	WinUtil::ComScope com;
	if (!com.Succeeded()) {
		return;
	}
	PIDLIST_ABSOLUTE pidl = ILCreateFromPathW(path.c_str());
	if (pidl != nullptr) {
		SHOpenFolderAndSelectItems(pidl, 0, nullptr, 0);
		ILFree(pidl);
	}
}

bool IsRegistered() {
	std::wstring expected = BuildSchemeCommand();
	if (expected.empty()) {
		return false;
	}

	std::wstring registered = WinUtil::ReadRegString(HKEY_CURRENT_USER, L"Software\\Classes\\aria2\\shell\\open\\command", nullptr);
	if (registered.empty()) {
		registered = WinUtil::ReadRegString(HKEY_CLASSES_ROOT, L"aria2\\shell\\open\\command", nullptr);
	}
	return !registered.empty() && _wcsicmp(registered.c_str(), expected.c_str()) == 0;
}

bool Register() {
	std::wstring command = BuildSchemeCommand();
	if (command.empty()) {
		return false;
	}

	WinUtil::UniqueRegKey hKey;
	LSTATUS status = RegCreateKeyExW(
		HKEY_CLASSES_ROOT, L"aria2", 0, nullptr, REG_OPTION_NON_VOLATILE, KEY_WRITE, nullptr, hKey.Put(), nullptr);
	if (status != ERROR_SUCCESS) {
		status = RegCreateKeyExW(
			HKEY_CURRENT_USER, L"Software\\Classes\\aria2", 0, nullptr, REG_OPTION_NON_VOLATILE, KEY_WRITE, nullptr, hKey.Put(), nullptr);
	}
	if (status != ERROR_SUCCESS) {
		return false;
	}

	if (!WinUtil::WriteRegString(hKey.Get(), nullptr, L"URL:Aria2 Protocol")) {
		return false;
	}
	if (!WinUtil::WriteRegString(hKey.Get(), L"URL Protocol", L"")) {
		return false;
	}

	WinUtil::UniqueRegKey hCmdKey;
	if (RegCreateKeyExW(
		hKey.Get(), L"shell\\open\\command", 0, nullptr, REG_OPTION_NON_VOLATILE, KEY_WRITE, nullptr, hCmdKey.Put(), nullptr) != ERROR_SUCCESS) {
		return false;
	}
	return WinUtil::WriteRegString(hCmdKey.Get(), nullptr, command);
}

bool Unregister() {
	bool deletedHkcu = RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\Classes\\aria2") == ERROR_SUCCESS;
	bool deletedHklm = RegDeleteTreeW(HKEY_LOCAL_MACHINE, L"Software\\Classes\\aria2") == ERROR_SUCCESS;
	if (deletedHkcu || deletedHklm) {
		return true;
	}
	return RegDeleteTreeW(HKEY_CLASSES_ROOT, L"aria2") == ERROR_SUCCESS;
}

} // namespace UrlScheme
