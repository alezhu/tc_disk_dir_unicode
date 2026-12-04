#include "archive.h"

#include "path_utils.h"
#include "unicode.h"

#include <algorithm>
#include <cwchar>
#include <cwctype>
#include <vector>

namespace diskdir {

namespace {

constexpr std::size_t kCopyChunk = 64 * 1024;
constexpr int kMaxMediaChanges = 100;

std::wstring Trim(const std::wstring& text) {
    std::size_t begin = 0;
    std::size_t end = text.size();
    while (begin < end && std::iswspace(text[begin]) != 0) {
        ++begin;
    }
    while (end > begin && std::iswspace(text[end - 1]) != 0) {
        --end;
    }
    return text.substr(begin, end - begin);
}

void SplitLine(const std::wstring& line, std::wstring fields[4], int& count) {
    count = 0;
    std::size_t start = 0;
    while (count < 4) {
        const std::size_t tab = line.find(L'\t', start);
        fields[count++] = line.substr(start, tab == std::wstring::npos ? std::wstring::npos
                                                                      : tab - start);
        if (tab == std::wstring::npos) {
            break;
        }
        start = tab + 1;
    }
}

bool ParseUnsigned(const std::wstring& text, std::uint64_t& value) {
    const std::wstring trimmed = Trim(text);
    if (trimmed.empty()) {
        return false;
    }
    std::uint64_t result = 0;
    std::size_t index = 0;
    if (trimmed[index] == L'+') {
        ++index;
    }
    if (index == trimmed.size()) {
        return false;
    }
    for (; index < trimmed.size(); ++index) {
        const wchar_t ch = trimmed[index];
        if (ch < L'0' || ch > L'9') {
            return false;
        }
        const std::uint64_t digit = static_cast<std::uint64_t>(ch - L'0');
        if (result > (UINT64_MAX - digit) / 10) {
            return false;
        }
        result = result * 10 + digit;
    }
    value = result;
    return true;
}

std::vector<std::wstring> SplitDateTime(const std::wstring& text) {
    std::vector<std::wstring> parts;
    std::wstring current;
    for (const wchar_t ch : text) {
        if (ch == L'.' || ch == L'-' || ch == L'/' || ch == L':') {
            parts.push_back(current);
            current.clear();
        } else {
            current.push_back(ch);
        }
    }
    parts.push_back(current);
    return parts;
}

bool ParseNumber(const std::wstring& text, int& value) {
    const std::wstring trimmed = Trim(text);
    if (trimmed.empty()) {
        return false;
    }
    int result = 0;
    for (const wchar_t ch : trimmed) {
        if (ch < L'0' || ch > L'9') {
            return false;
        }
        result = result * 10 + static_cast<int>(ch - L'0');
        if (result > 100000) {
            return false;
        }
    }
    value = result;
    return true;
}

// Parses "Y.M.D" / "Y-M-D" / "Y/M/D" and "H:M.S" (the original plugin writes
// a dot between minutes and seconds) or "H:M:S".
std::uint32_t ParseFatTime(const std::wstring& date, const std::wstring& time) {
    if (date.empty()) {
        return kUnknownFatTime;
    }
    const std::vector<std::wstring> date_parts = SplitDateTime(date);
    if (date_parts.size() < 3) {
        return kUnknownFatTime;
    }

    int year = 0;
    int month = 0;
    int day = 0;
    if (!ParseNumber(date_parts[0], year) || !ParseNumber(date_parts[1], month) ||
        !ParseNumber(date_parts[2], day)) {
        return kUnknownFatTime;
    }
    if (year < 1900) {
        year += (year < 80) ? 2000 : 1900;
    }

    int hour = 0;
    int minute = 0;
    int second = 0;
    if (!time.empty()) {
        const std::vector<std::wstring> time_parts = SplitDateTime(time);
        if (time_parts.size() > 0) {
            ParseNumber(time_parts[0], hour);
        }
        if (time_parts.size() > 1) {
            ParseNumber(time_parts[1], minute);
        }
        if (time_parts.size() > 2) {
            ParseNumber(time_parts[2], second);
        }
    }

    SYSTEMTIME local_time{};
    local_time.wYear = static_cast<WORD>(year);
    local_time.wMonth = static_cast<WORD>(month);
    local_time.wDay = static_cast<WORD>(day);
    local_time.wHour = static_cast<WORD>(hour);
    local_time.wMinute = static_cast<WORD>(minute);
    local_time.wSecond = static_cast<WORD>(second);
    return PackFatTime(local_time);
}

std::size_t FindCaseInsensitive(const std::wstring& haystack, const std::wstring& needle) {
    if (needle.empty() || needle.size() > haystack.size()) {
        return std::wstring::npos;
    }
    for (std::size_t i = 0; i + needle.size() <= haystack.size(); ++i) {
        bool equal = true;
        for (std::size_t j = 0; j < needle.size(); ++j) {
            if (std::towlower(haystack[i + j]) != std::towlower(needle[j])) {
                equal = false;
                break;
            }
        }
        if (equal) {
            return i;
        }
    }
    return std::wstring::npos;
}

bool WriteAll(HANDLE file, const char* data, DWORD size) {
    DWORD offset = 0;
    while (offset < size) {
        DWORD written = 0;
        if (!WriteFile(file, data + offset, size - offset, &written, nullptr) || written == 0) {
            return false;
        }
        offset += written;
    }
    return true;
}

}  // namespace

Archive::~Archive() {
    Close();
}

int Archive::Open(const std::wstring& archiveName, int /*openMode*/,
                  std::uint32_t& openResult) {
    Close();
    archiveName_ = archiveName;
    DWORD error = ERROR_SUCCESS;
    if (!reader_.Open(archiveName, error)) {
        openResult = E_EOPEN;
        return E_EOPEN;
    }
    active_ = true;
    firstLine_ = true;
    sourceDir_.clear();
    lastDir_.clear();
    openResult = 0;
    return 0;
}

void Archive::Close() {
    reader_.Close();
    active_ = false;
    firstLine_ = true;
    sourceDir_.clear();
    lastDir_.clear();
    current_ = EntryInfo{};
    currentSource_.clear();
}

int Archive::ReadHeader(EntryInfo& info) {
    if (!active_) {
        return E_BAD_ARCHIVE;
    }

    for (;;) {
        std::wstring line;
        if (!reader_.Next(line)) {
            return reader_.HasError() ? E_EREAD : E_END_ARCHIVE;
        }

        if (firstLine_) {
            if (line.empty()) {
                continue;
            }
            if (line.find(L'\t') == std::wstring::npos) {
                // Optional first line: directory where the listed files live.
                sourceDir_ = EnsureTrailingSlash(NormalizeSlashes(line));
                firstLine_ = false;
                continue;
            }
            firstLine_ = false;
        }

        if (line.empty()) {
            continue;
        }

        std::wstring fields[4];
        int field_count = 0;
        SplitLine(line, fields, field_count);
        if (field_count == 0) {
            continue;
        }

        std::wstring raw_name = NormalizeSlashes(fields[0]);
        if (raw_name.empty()) {
            continue;
        }

        EntryInfo entry;
        entry.isDirectory = IsDirectorySeparator(raw_name.back());

        std::wstring resolved = raw_name;
        if (resolved.find(L'\\') == std::wstring::npos && !lastDir_.empty()) {
            resolved = lastDir_ + resolved;
        }

        const bool absolute = IsAbsolutePath(resolved);
        if (sourceDir_.empty() && absolute) {
            sourceDir_ = DriveRoot(resolved);
        }
        if (!sourceDir_.empty() && !IsDirectorySeparator(sourceDir_.back())) {
            sourceDir_.push_back(L'\\');
        }

        if (entry.isDirectory) {
            lastDir_ = EnsureTrailingSlash(resolved);
            entry.displayName = StripDrivePrefix(resolved);
            if (entry.displayName.empty()) {
                entry.displayName = resolved;
            }
            entry.displayName = EnsureTrailingSlash(entry.displayName);
        } else {
            entry.displayName = StripDrivePrefix(resolved);
            if (entry.displayName.empty()) {
                entry.displayName = resolved;
            }
        }

        if (field_count >= 2) {
            std::uint64_t size = 0;
            if (ParseUnsigned(fields[1], size)) {
                entry.size = size;
            }
        }

        if (field_count >= 3) {
            entry.fatTime = ParseFatTime(fields[2], field_count >= 4 ? fields[3] : std::wstring());
        }

        currentSource_ = absolute ? resolved : JoinPath(sourceDir_, resolved);
        current_ = entry;
        info = entry;
        return 0;
    }
}

int Archive::OpenSource(HANDLE& source) {
    std::wstring candidate = currentSource_;

    for (int attempt = 0; attempt < kMaxMediaChanges; ++attempt) {
        source = OpenFileForRead(candidate);
        if (source != INVALID_HANDLE_VALUE) {
            currentSource_ = candidate;
            return 0;
        }
        if (!changeVol_) {
            return E_EOPEN;
        }

        std::wstring requested = candidate;
        if (changeVol_(requested, PK_VOL_ASK) == 0 || requested.empty()) {
            return E_EOPEN;
        }

        const std::size_t match = FindCaseInsensitive(requested, current_.displayName);
        if (match != std::wstring::npos) {
            sourceDir_ = requested.substr(0, match);
        }
        candidate = requested;
    }
    return E_EOPEN;
}

int Archive::CreateDestination(const std::wstring& target, HANDLE& destination) {
    const std::wstring parent = DirectoryPart(target);
    if (!parent.empty() && !CreateDirectories(parent)) {
        return E_ECREATE;
    }

    const std::wstring extended = ToExtendedPath(target);
    destination = CreateFileW(extended.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    return destination == INVALID_HANDLE_VALUE ? E_ECREATE : 0;
}

void Archive::ApplyFileTime(HANDLE file) const {
    SYSTEMTIME local_time{};
    if (!UnpackFatTime(current_.fatTime, local_time)) {
        return;
    }
    FILETIME local_file_time{};
    FILETIME utc_file_time{};
    if (SystemTimeToFileTime(&local_time, &local_file_time) &&
        LocalFileTimeToFileTime(&local_file_time, &utc_file_time)) {
        SetFileTime(file, nullptr, nullptr, &utc_file_time);
    }
}

int Archive::ProcessFile(int operation, const wchar_t* destPath, const wchar_t* destName) {
    if (!active_) {
        return E_BAD_ARCHIVE;
    }
    if (operation == PK_SKIP) {
        return 0;
    }

    // Build the destination path.  Total Commander passes either a directory +
    // file name, or a complete file name.
    std::wstring target;
    if (destName != nullptr && *destName != L'\0') {
        if (IsAbsolutePath(destName) || destPath == nullptr || *destPath == L'\0') {
            target = destName;
        } else {
            target = JoinPath(destPath, destName);
        }
    } else if (destPath != nullptr && *destPath != L'\0') {
        target = JoinPath(destPath, current_.displayName);
    } else {
        target = current_.displayName;
    }

    if (current_.isDirectory) {
        if (operation == PK_EXTRACT) {
            if (target.empty() || !CreateDirectories(target)) {
                return E_ECREATE;
            }
        }
        return 0;
    }

    if (operation != PK_EXTRACT && operation != PK_TEST) {
        return E_EREAD;
    }

    HANDLE source = INVALID_HANDLE_VALUE;
    int result = OpenSource(source);
    if (result != 0) {
        return result;
    }

    HANDLE destination = INVALID_HANDLE_VALUE;
    if (operation == PK_EXTRACT) {
        result = CreateDestination(target, destination);
        if (result != 0) {
            CloseHandle(source);
            return result;
        }
    }

    const bool show_progress =
        processData_ && current_.size != UINT64_MAX && current_.size > 0;
    std::vector<char> buffer(kCopyChunk);
    bool aborted = false;

    for (;;) {
        DWORD read = 0;
        if (!ReadFile(source, buffer.data(), static_cast<DWORD>(buffer.size()), &read, nullptr)) {
            result = E_EREAD;
            break;
        }
        if (read == 0) {
            break;
        }
        if (destination != INVALID_HANDLE_VALUE &&
            !WriteAll(destination, buffer.data(), read)) {
            result = E_EWRITE;
            break;
        }
        if (show_progress &&
            processData_(const_cast<wchar_t*>(current_.displayName.c_str()),
                         static_cast<int>(read)) == 0) {
            aborted = true;
            break;
        }
    }

    if (result == 0 && destination != INVALID_HANDLE_VALUE) {
        ApplyFileTime(destination);
    }

    CloseHandle(source);
    if (destination != INVALID_HANDLE_VALUE) {
        CloseHandle(destination);
    }

    if (aborted) {
        // Total Commander treats a user abort as success (same as the
        // original DiskDir plugin and UnRAR.DLL).
        return 0;
    }
    return result;
}

}  // namespace diskdir
