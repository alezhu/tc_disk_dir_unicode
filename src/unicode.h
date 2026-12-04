// Conversion helpers between UTF-16 (std::wstring), UTF-8 and the ANSI code page.
#pragma once

#include <cstddef>
#include <string>

namespace diskdir {

std::wstring AnsiToWide(const char* data, std::size_t size);
std::wstring AnsiToWide(const std::string& text);

std::string WideToAnsi(const wchar_t* data, std::size_t size);
std::string WideToAnsi(const std::wstring& text);

// Strict conversion; returns false when the input is not valid UTF-8.
bool TryUtf8ToWide(const char* data, std::size_t size, std::wstring& out);

// Converts UTF-8; on invalid input falls back to the ANSI code page unless
// 'strict' is set.
std::wstring Utf8ToWide(const char* data, std::size_t size, bool strict = false,
                        bool* converted = nullptr);

std::string WideToUtf8(const wchar_t* data, std::size_t size);
std::string WideToUtf8(const std::wstring& text);

// Scans a byte range for valid UTF-8.  With 'allowTruncatedTail' an incomplete
// sequence at the end of the buffer is accepted (useful for samples).
bool IsValidUtf8(const char* data, std::size_t size, bool allowTruncatedTail);

// Converts raw UTF-16 code units (as stored in a file) into a wide string.
std::wstring Utf16BytesToWide(const char* data, std::size_t size, bool bigEndian);

}  // namespace diskdir
