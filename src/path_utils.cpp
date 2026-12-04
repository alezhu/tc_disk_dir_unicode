#include "path_utils.h"

#include <algorithm>
#include <cwctype>

namespace diskdir {

namespace {

bool StartsWith(const std::wstring& text, const wchar_t* prefix) {
    const std::size_t length = wcslen(prefix);
    return text.size() >= length && text.compare(0, length, prefix) == 0;
}

bool ContainsDotSegments(const std::wstring& path) {
    std::size_t start = 0;
    while (start <= path.size()) {
        const std::size_t end = path.find(L'\\', start);
        const std::wstring component =
            path.substr(start, end == std::wstring::npos ? std::wstring::npos : end - start);
        if (component == L"." || component == L"..") {
            return true;
        }
        if (end == std::wstring::npos) {
            break;
        }
        start = end + 1;
    }
    return false;
}

std::wstring GetFullPath(const std::wstring& path) {
    const DWORD required = GetFullPathNameW(path.c_str(), 0, nullptr, nullptr);
    if (required == 0) {
        return path;
    }
    std::wstring buffer(static_cast<std::size_t>(required), L'\0');
    const DWORD written = GetFullPathNameW(path.c_str(), required, buffer.data(), nullptr);
    if (written == 0 || written >= required) {
        return path;
    }
    buffer.resize(static_cast<std::size_t>(written));
    return buffer;
}

// Offset right after the root ("\\?\C:\", "\\?\UNC\server\share\").
std::size_t ExtendedRootEnd(const std::wstring& path) {
    if (StartsWith(path, L"\\\\?\\UNC\\")) {
        const std::size_t server = path.find(L'\\', 8);
        if (server == std::wstring::npos) {
            return path.size();
        }
        const std::size_t share = path.find(L'\\', server + 1);
        if (share == std::wstring::npos) {
            return path.size();
        }
        return share + 1;
    }
    if (StartsWith(path, L"\\\\?\\")) {
        const std::size_t root = path.find(L'\\', 4);
        if (root == std::wstring::npos) {
            return path.size();
        }
        return root + 1;
    }
    return 0;
}

bool CreateOneDirectory(const std::wstring& path) {
    if (path.empty()) {
        return true;
    }
    if (CreateDirectoryW(path.c_str(), nullptr)) {
        return true;
    }
    const DWORD error = GetLastError();
    if (error == ERROR_ALREADY_EXISTS) {
        return true;
    }
    const DWORD attributes = GetFileAttributesW(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

}  // namespace

bool IsDirectorySeparator(wchar_t ch) {
    return ch == L'\\' || ch == L'/';
}

std::wstring NormalizeSlashes(std::wstring path) {
    std::replace(path.begin(), path.end(), L'/', L'\\');
    return path;
}

std::wstring EnsureTrailingSlash(std::wstring path) {
    if (!path.empty() && !IsDirectorySeparator(path.back())) {
        path.push_back(L'\\');
    }
    return path;
}

std::wstring JoinPath(const std::wstring& directory, const std::wstring& name) {
    if (IsAbsolutePath(name)) {
        return name;
    }
    if (directory.empty()) {
        return name;
    }
    if (name.empty()) {
        return directory;
    }

    std::wstring result = directory;
    if (!IsDirectorySeparator(result.back())) {
        result.push_back(L'\\');
    }
    std::size_t start = 0;
    while (start < name.size() && IsDirectorySeparator(name[start])) {
        ++start;
    }
    result.append(name, start, std::wstring::npos);
    return result;
}

bool IsAbsolutePath(const std::wstring& path) {
    if (path.size() >= 2 && (path[0] == L'\\' || path[0] == L'/') &&
        (path[1] == L'\\' || path[1] == L'/')) {
        return true;  // UNC path
    }
    return path.size() >= 2 && path[1] == L':' && std::iswalpha(path[0]) != 0;
}

std::wstring DriveRoot(const std::wstring& path) {
    if (path.size() >= 3 && path[1] == L':' && IsDirectorySeparator(path[2])) {
        return path.substr(0, 3);
    }
    if (path.size() >= 2 && IsDirectorySeparator(path[0]) && IsDirectorySeparator(path[1])) {
        // UNC: \\server\share\...
        std::size_t server_end = path.find_first_of(L"\\/", 2);
        if (server_end == std::wstring::npos) {
            return path;
        }
        std::size_t share_end = path.find_first_of(L"\\/", server_end + 1);
        if (share_end == std::wstring::npos) {
            return EnsureTrailingSlash(path);
        }
        return path.substr(0, share_end + 1);
    }
    return std::wstring();
}

std::wstring StripDrivePrefix(const std::wstring& path) {
    if (path.size() >= 2 && path[1] == L':') {
        if (path.size() >= 3 && IsDirectorySeparator(path[2])) {
            return path.substr(3);
        }
        return path.substr(2);
    }
    return path;
}

std::wstring FileNamePart(const std::wstring& path) {
    const std::size_t separator = path.find_last_of(L"\\/");
    if (separator == std::wstring::npos) {
        return path;
    }
    return path.substr(separator + 1);
}

std::wstring DirectoryPart(const std::wstring& path) {
    const std::size_t separator = path.find_last_of(L"\\/");
    if (separator == std::wstring::npos) {
        return std::wstring();
    }
    if (separator == 2 && path.size() > 2 && path[1] == L':') {
        return path.substr(0, 3);
    }
    return path.substr(0, separator);
}

std::wstring ToExtendedPath(const std::wstring& path) {
    std::wstring normalized = NormalizeSlashes(path);
    if (normalized.empty() || StartsWith(normalized, L"\\\\?\\") ||
        StartsWith(normalized, L"\\\\.\\")) {
        return normalized;
    }

    if (!IsAbsolutePath(normalized) || ContainsDotSegments(normalized)) {
        normalized = GetFullPath(normalized);
    }
    if (normalized.size() >= 2 && IsDirectorySeparator(normalized[0]) &&
        IsDirectorySeparator(normalized[1])) {
        return L"\\\\?\\UNC\\" + normalized.substr(2);
    }
    if (normalized.size() >= 2 && normalized[1] == L':') {
        return L"\\\\?\\" + normalized;
    }
    return normalized;
}

HANDLE OpenFileForRead(const std::wstring& path) {
    const std::wstring extended = ToExtendedPath(path);
    return CreateFileW(extended.c_str(), GENERIC_READ,
                       FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                       OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
}

bool CreateDirectories(const std::wstring& directory) {
    if (directory.empty()) {
        return true;
    }

    std::wstring extended = ToExtendedPath(directory);
    while (extended.size() > 4 && IsDirectorySeparator(extended.back())) {
        extended.pop_back();
    }
    if (extended.empty()) {
        return false;
    }
    // A drive root ("\\?\C:") always exists.
    if (extended.size() == 6 && extended.compare(0, 4, L"\\\\?\\") == 0 && extended[5] == L':') {
        return true;
    }

    const std::size_t root = ExtendedRootEnd(extended);
    std::size_t position = root;
    for (;;) {
        const std::size_t separator = extended.find(L'\\', position);
        const std::wstring current =
            separator == std::wstring::npos ? extended : extended.substr(0, separator);
        if (!CreateOneDirectory(current)) {
            return false;
        }
        if (separator == std::wstring::npos) {
            break;
        }
        position = separator + 1;
    }
    return true;
}

std::uint32_t PackFatTime(const SYSTEMTIME& localTime) {
    if (localTime.wYear < 1980 || localTime.wYear > 2107 || localTime.wMonth < 1 ||
        localTime.wMonth > 12 || localTime.wDay < 1 || localTime.wDay > 31 ||
        localTime.wHour > 23 || localTime.wMinute > 59 || localTime.wSecond > 59) {
        return kUnknownFatTime;
    }
    return (static_cast<std::uint32_t>(localTime.wYear - 1980) << 25) |
           (static_cast<std::uint32_t>(localTime.wMonth) << 21) |
           (static_cast<std::uint32_t>(localTime.wDay) << 16) |
           (static_cast<std::uint32_t>(localTime.wHour) << 11) |
           (static_cast<std::uint32_t>(localTime.wMinute) << 5) |
           (static_cast<std::uint32_t>(localTime.wSecond / 2));
}

bool UnpackFatTime(std::uint32_t fatTime, SYSTEMTIME& localTime) {
    if (fatTime == kUnknownFatTime) {
        return false;
    }
    localTime = SYSTEMTIME{};
    localTime.wYear = static_cast<WORD>(((fatTime >> 25) & 0x7F) + 1980);
    localTime.wMonth = static_cast<WORD>((fatTime >> 21) & 0x0F);
    localTime.wDay = static_cast<WORD>((fatTime >> 16) & 0x1F);
    localTime.wHour = static_cast<WORD>((fatTime >> 11) & 0x1F);
    localTime.wMinute = static_cast<WORD>((fatTime >> 5) & 0x3F);
    localTime.wSecond = static_cast<WORD>((fatTime & 0x1F) * 2);
    return localTime.wYear >= 1980 && localTime.wMonth >= 1 && localTime.wMonth <= 12 &&
           localTime.wDay >= 1 && localTime.wDay <= 31 && localTime.wHour <= 23 &&
           localTime.wMinute <= 59 && localTime.wSecond <= 59;
}

std::uint32_t FatTimeFromFileTime(const FILETIME& utcTime) {
    FILETIME local_file_time{};
    if (!FileTimeToLocalFileTime(&utcTime, &local_file_time)) {
        return kUnknownFatTime;
    }
    SYSTEMTIME local_time{};
    if (!FileTimeToSystemTime(&local_file_time, &local_time)) {
        return kUnknownFatTime;
    }
    return PackFatTime(local_time);
}

}  // namespace diskdir
