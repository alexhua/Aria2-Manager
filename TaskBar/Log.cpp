#include "targetver.h"
#include "Log.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <cstdio>
#include <string>

namespace {

const wchar_t* const kAppName = L"Aria2 Manager";

void WriteConsoleText(HANDLE hOut, const wchar_t* text, size_t len) {
	if (len == 0) {
		return;
	}
	DWORD written = 0;
	WriteConsoleW(hOut, text, static_cast<DWORD>(len), &written, nullptr);
}

} // namespace

#ifdef _DEBUG
Log::Level Log::level_ = Log::Level::Debug;
#else
Log::Level Log::level_ = Log::Level::Info;
#endif

void Log::SetLevel(Level level) {
	level_ = level;
}

void Log::Debug(const wchar_t* format, ...) {
	va_list args;
	va_start(args, format);
	Write(Level::Debug, format, args);
	va_end(args);
}

void Log::Info(const wchar_t* format, ...) {
	va_list args;
	va_start(args, format);
	Write(Level::Info, format, args);
	va_end(args);
}

void Log::Warn(const wchar_t* format, ...) {
	va_list args;
	va_start(args, format);
	Write(Level::Warn, format, args);
	va_end(args);
}

void Log::Error(const wchar_t* format, ...) {
	va_list args;
	va_start(args, format);
	Write(Level::Error, format, args);
	va_end(args);
}

void Log::Write(Level level, const wchar_t* format, va_list args) {
	if (level > level_ || format == nullptr) {
		return;
	}

	HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
	if (hOut == nullptr || hOut == INVALID_HANDLE_VALUE) {
		return;
	}
	CONSOLE_SCREEN_BUFFER_INFO csbi = {};
	if (!GetConsoleScreenBufferInfo(hOut, &csbi)) {
		return;
	}

	va_list argsCopy;
	va_copy(argsCopy, args);
	int needed = _vscwprintf(format, argsCopy);
	va_end(argsCopy);
	if (needed < 0) {
		return;
	}

	std::wstring message(static_cast<size_t>(needed) + 1, L'\0');
	int written = vswprintf_s(&message[0], message.size(), format, args);
	if (written < 0) {
		return;
	}
	message.resize(static_cast<size_t>(written));

	const wchar_t* tag = L"[INFO]";
	WORD color = FOREGROUND_GREEN | FOREGROUND_INTENSITY;
	switch (level) {
	case Level::Error:
		tag = L"[ERROR]";
		color = FOREGROUND_RED | FOREGROUND_INTENSITY;
		break;
	case Level::Warn:
		tag = L"[WARN]";
		color = FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_INTENSITY;
		break;
	case Level::Info:
		tag = L"[INFO]";
		color = FOREGROUND_GREEN | FOREGROUND_INTENSITY;
		break;
	case Level::Debug:
		tag = L"[DEBUG]";
		color = FOREGROUND_BLUE | FOREGROUND_GREEN | FOREGROUND_INTENSITY;
		break;
	}

	const WORD bgMask = csbi.wAttributes & (BACKGROUND_BLUE | BACKGROUND_GREEN | BACKGROUND_RED | BACKGROUND_INTENSITY);
	const std::wstring prefix = std::wstring(L"\n") + kAppName + L" ";

	WriteConsoleText(hOut, prefix.c_str(), prefix.size());
	SetConsoleTextAttribute(hOut, static_cast<WORD>(bgMask | color));
	WriteConsoleText(hOut, tag, wcslen(tag));
	SetConsoleTextAttribute(hOut, csbi.wAttributes);
	WriteConsoleText(hOut, L" ", 1);
	WriteConsoleText(hOut, message.c_str(), message.size());
	WriteConsoleText(hOut, L"\n", 1);
}
