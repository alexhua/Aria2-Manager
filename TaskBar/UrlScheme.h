#pragma once

#include <string>

namespace UrlScheme {

// Win7-compatible UTF-8 percent-decoder (URL_UNESCAPE_AS_UTF8 requires Win8+).
std::wstring PercentDecodeUtf8(const wchar_t* src);

// Return pointer to raw path payload if `arg` matches a supported aria2://browse prefix, or nullptr.
const wchar_t* MatchBrowse(const wchar_t* arg);

// Return true if `arg` matches aria2://start/ or aria2://start (case-insensitive).
bool IsStart(const wchar_t* arg);

// Decode path and open folder or highlight file in Windows Explorer.
void HandleBrowse(const wchar_t* rawPath);

bool IsRegistered();
bool Register();
bool Unregister();

} // namespace UrlScheme
