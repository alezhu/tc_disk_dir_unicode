// Windows path helpers, including long path (> MAX_PATH) support.
#pragma once

#include "wcx_plugin.h"

#include <cstdint>
#include <string>

namespace diskdir {

constexpr std::uint32_t kUnknownFatTime = 0xFFFFFFFFu;

bool IsDirectorySeparator(wchar_t ch);
std::wstring NormalizeSlashes(std::wstring path);
std::wstring EnsureTrailingSlash(std::wstring path);
std::wstring JoinPath(const std::wstring& directory, const std::wstring& name);

bool IsAbsolutePath(const std::wstring& path);
// "C:\Music\file.txt" -> "C:\"; "\\server\share\x" -> "\\server\share\"
std::wstring DriveRoot(const std::wstring& path);
// "C:\Music\file.txt" -> "Music\file.txt"; UNC paths are returned unchanged.
std::wstring StripDrivePrefix(const std::wstring& path);
std::wstring FileNamePart(const std::wstring& path);
std::wstring DirectoryPart(const std::wstring& path);

// Prefixes an absolute path with \\?\ (or \\?\UNC\ for UNC paths) so that
// Win32 file APIs accept paths longer than MAX_PATH.
std::wstring ToExtendedPath(const std::wstring& path);

HANDLE OpenFileForRead(const std::wstring& path);
bool CreateDirectories(const std::wstring& directory);

// FAT date/time used by the WCX interface (local time).
std::uint32_t PackFatTime(const SYSTEMTIME& localTime);
bool UnpackFatTime(std::uint32_t fatTime, SYSTEMTIME& localTime);
std::uint32_t FatTimeFromFileTime(const FILETIME& utcTime);

}  // namespace diskdir
