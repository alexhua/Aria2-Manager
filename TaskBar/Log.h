#pragma once

#include <cstdarg>

class Log {
public:
	enum class Level {
		Error = 0,
		Warn = 1,
		Info = 2,
		Debug = 3,
	};

	static void Debug(const wchar_t* format, ...);
	static void Info(const wchar_t* format, ...);
	static void Warn(const wchar_t* format, ...);
	static void Error(const wchar_t* format, ...);
	static void SetLevel(Level level);

private:
	static void Write(Level level, const wchar_t* format, va_list args);

	static Level level_;
};
