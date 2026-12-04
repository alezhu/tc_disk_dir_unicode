// Total Commander WCX entry points.
#include "archive.h"
#include "diskdir_version.h"
#include "path_utils.h"
#include "text_file.h"
#include "unicode.h"
#include "wcx_plugin.h"

#include <algorithm>
#include <climits>
#include <cstdint>
#include <cstring>
#include <cwctype>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

namespace {

constexpr int kMaxArchives = 16;

diskdir::Archive g_archives[kMaxArchives];
std::mutex g_mutex;

tChangeVolProcW g_packerChangeVolW = nullptr;
tChangeVolProc g_packerChangeVolA = nullptr;
tProcessDataProcW g_packerProcessDataW = nullptr;
tProcessDataProc g_packerProcessDataA = nullptr;

diskdir::Archive* FindArchive(HANDLE handle) {
    const auto value = reinterpret_cast<std::intptr_t>(handle);
    if (value < 1 || value > kMaxArchives) {
        return nullptr;
    }
    diskdir::Archive& archive = g_archives[value - 1];
    return archive.IsActive() ? &archive : nullptr;
}

HANDLE HandleForSlot(int slot) {
    return reinterpret_cast<HANDLE>(static_cast<std::intptr_t>(slot + 1));
}

template <std::size_t N>
void CopyWide(wchar_t (&destination)[N], const std::wstring& text) {
    const std::size_t length = (std::min)(text.size(), N - 1);
    if (length > 0) {
        std::memcpy(destination, text.data(), length * sizeof(wchar_t));
    }
    destination[length] = L'\0';
}

template <std::size_t N>
void CopyAnsi(char (&destination)[N], const std::wstring& text) {
    const std::string converted = diskdir::WideToAnsi(text);
    const std::size_t length = (std::min)(converted.size(), N - 1);
    if (length > 0) {
        std::memcpy(destination, converted.data(), length);
    }
    destination[length] = '\0';
}

std::uint32_t SizeLow(std::uint64_t size) {
    return size == UINT64_MAX ? 0xFFFFFFFFu : static_cast<std::uint32_t>(size);
}

std::uint32_t SizeHigh(std::uint64_t size) {
    return size == UINT64_MAX ? 0xFFFFFFFFu : static_cast<std::uint32_t>(size >> 32);
}

void FillHeaderW(const diskdir::EntryInfo& entry, const std::wstring& archive_name,
                 tHeaderDataExW& header) {
    std::memset(&header, 0, sizeof(header));
    CopyWide(header.ArcName, archive_name);
    CopyWide(header.FileName, entry.displayName);
    header.Flags = 0;
    header.PackSize = SizeLow(entry.size);
    header.PackSizeHigh = SizeHigh(entry.size);
    header.UnpSize = SizeLow(entry.size);
    header.UnpSizeHigh = SizeHigh(entry.size);
    header.HostOS = 0;
    header.FileCRC = 0;
    header.FileTime = static_cast<int>(entry.fatTime);
    header.UnpVer = 0;
    header.Method = 0;
    header.FileAttr = entry.isDirectory ? FILE_ATTRIBUTE_DIRECTORY : 0;
}

void FillHeaderExA(const diskdir::EntryInfo& entry, const std::wstring& archive_name,
                   tHeaderDataEx& header) {
    std::memset(&header, 0, sizeof(header));
    CopyAnsi(header.ArcName, archive_name);
    CopyAnsi(header.FileName, entry.displayName);
    header.Flags = 0;
    header.PackSize = SizeLow(entry.size);
    header.PackSizeHigh = SizeHigh(entry.size);
    header.UnpSize = SizeLow(entry.size);
    header.UnpSizeHigh = SizeHigh(entry.size);
    header.HostOS = 0;
    header.FileCRC = 0;
    header.FileTime = static_cast<int>(entry.fatTime);
    header.UnpVer = 0;
    header.Method = 0;
    header.FileAttr = entry.isDirectory ? FILE_ATTRIBUTE_DIRECTORY : 0;
}

void FillHeaderA(const diskdir::EntryInfo& entry, const std::wstring& archive_name,
                 tHeaderData& header) {
    std::memset(&header, 0, sizeof(header));
    CopyAnsi(header.ArcName, archive_name);
    CopyAnsi(header.FileName, entry.displayName);
    header.Flags = 0;
    header.PackSize = static_cast<int>(SizeLow(entry.size));
    header.UnpSize = static_cast<int>(SizeLow(entry.size));
    header.HostOS = 0;
    header.FileCRC = 0;
    header.FileTime = static_cast<int>(entry.fatTime);
    header.UnpVer = 0;
    header.Method = 0;
    header.FileAttr = entry.isDirectory ? FILE_ATTRIBUTE_DIRECTORY : 0;
}

bool StartsWithNoCase(const std::wstring& text, const std::wstring& prefix) {
    if (prefix.size() > text.size()) {
        return false;
    }
    for (std::size_t i = 0; i < prefix.size(); ++i) {
        if (std::towlower(text[i]) != std::towlower(prefix[i])) {
            return false;
        }
    }
    return true;
}

bool PathExists(const std::wstring& path) {
    return GetFileAttributesW(diskdir::ToExtendedPath(path).c_str()) != INVALID_FILE_ATTRIBUTES;
}

std::wstring FormatFatDate(const SYSTEMTIME& time) {
    return std::to_wstring(time.wYear) + L"." + std::to_wstring(time.wMonth) + L"." +
           std::to_wstring(time.wDay);
}

std::wstring FormatFatTime(const SYSTEMTIME& time) {
    // The original DiskDir uses ':' between hours and minutes and '.' between
    // minutes and seconds.  Readers accept both separators.
    return std::to_wstring(time.wHour) + L":" + std::to_wstring(time.wMinute) + L"." +
           std::to_wstring(time.wSecond);
}

int PackArchive(const std::wstring& packed_file, const std::wstring& source_path,
                const wchar_t* add_list,
                const std::function<bool(const std::wstring&, std::uint64_t)>& progress) {
    if (packed_file.empty()) {
        return E_ECREATE;
    }
    if (PathExists(packed_file)) {
        return E_NOT_SUPPORTED;
    }

    std::wstring source_root = diskdir::NormalizeSlashes(source_path);
    if (!source_root.empty()) {
        source_root = diskdir::EnsureTrailingSlash(source_root);
    }

    diskdir::LineWriter writer;
    DWORD create_error = ERROR_SUCCESS;
    if (!writer.Create(packed_file, create_error)) {
        if (create_error == ERROR_FILE_EXISTS || create_error == ERROR_ALREADY_EXISTS) {
            return E_NOT_SUPPORTED;
        }
        return E_ECREATE;
    }

    int result = 0;

    // Optional first line: the directory containing the listed files.  It
    // lets the reader resolve bare file names and keep extraction working.
    if (!source_root.empty()) {
        if (!writer.WriteLine(source_root)) {
            result = E_EWRITE;
        }
    }

    if (result == 0 && add_list != nullptr) {
        // Total Commander emits a directory directly followed by its contents.
        // The reader resolves a bare name (one without a backslash) relative to
        // the last directory line, so a root-level file listed after a
        // directory would end up in the wrong place.  Root-level files are
        // therefore written in a first pass, before any directory line.
        for (int pass = 0; pass < 2 && result == 0; ++pass) {
            const wchar_t* item = add_list;
            while (*item != L'\0') {
                const std::wstring name(item);
                item += name.size() + 1;
                if (name.empty()) {
                    continue;
                }

                const std::wstring full =
                    source_root.empty()
                        ? diskdir::NormalizeSlashes(name)
                        : diskdir::JoinPath(source_root, diskdir::NormalizeSlashes(name));

                WIN32_FILE_ATTRIBUTE_DATA data{};
                if (!GetFileAttributesExW(diskdir::ToExtendedPath(full).c_str(),
                                          GetFileExInfoStandard, &data)) {
                    continue;  // Same as the original plugin: skip inaccessible items.
                }

                const bool is_directory =
                    (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;

                std::wstring relative;
                if (!source_root.empty()) {
                    if (StartsWithNoCase(full, source_root)) {
                        relative = full.substr(source_root.size());
                    } else {
                        // Outside of SrcPath: keep the absolute path so that
                        // extraction still resolves to the real file.
                        relative = full;
                    }
                } else {
                    relative = full;
                }

                const bool root_level_file =
                    !is_directory && relative.find(L'\\') == std::wstring::npos;

                if ((pass == 0) != root_level_file) {
                    continue;
                }

                std::wstring stored;
                if (is_directory) {
                    stored = diskdir::EnsureTrailingSlash(relative);
                } else {
                    // Store the path relative to the source directory.  This is
                    // compatible with the original format (a name containing a
                    // backslash is resolved as-is) and does not depend on
                    // directory entries being present in AddList.
                    stored = relative;
                }

                if (stored.empty()) {
                    continue;
                }

                const std::uint64_t size =
                    is_directory
                        ? 0
                        : (static_cast<std::uint64_t>(data.nFileSizeHigh) << 32) |
                              data.nFileSizeLow;

                SYSTEMTIME local_time{};
                FILETIME local_file_time{};
                if (FileTimeToLocalFileTime(&data.ftLastWriteTime, &local_file_time) &&
                    FileTimeToSystemTime(&local_file_time, &local_time)) {
                    // Valid time; format it below.
                } else {
                    GetLocalTime(&local_time);
                }

                const std::wstring line = stored + L"\t" + std::to_wstring(size) + L"\t" +
                                          FormatFatDate(local_time) + L"\t" +
                                          FormatFatTime(local_time);
                if (!writer.WriteLine(line)) {
                    result = E_EWRITE;
                    break;
                }

                if (progress && !progress(stored, size)) {
                    result = E_EABORTED;
                    break;
                }
            }
        }
    }

    if (!writer.Close() && result == 0) {
        result = E_EWRITE;
    }

    if (result != 0) {
        DeleteFileW(diskdir::ToExtendedPath(packed_file).c_str());
    }
    return result;
}

std::function<bool(const std::wstring&, std::uint64_t)> MakeWideProgress() {
    if (g_packerProcessDataW == nullptr) {
        return {};
    }
    return [](const std::wstring& name, std::uint64_t size) {
        return g_packerProcessDataW(const_cast<wchar_t*>(name.c_str()),
                                    static_cast<int>((std::min)(size, static_cast<std::uint64_t>(
                                                                         INT_MAX)))) != 0;
    };
}

std::function<bool(const std::wstring&, std::uint64_t)> MakeAnsiProgress() {
    if (g_packerProcessDataA == nullptr) {
        return {};
    }
    return [](const std::wstring& name, std::uint64_t size) {
        const std::string ansi = diskdir::WideToAnsi(name);
        return g_packerProcessDataA(const_cast<char*>(ansi.c_str()),
                                    static_cast<int>((std::min)(size, static_cast<std::uint64_t>(
                                                                         INT_MAX)))) != 0;
    };
}

}  // namespace

extern "C" {

// ---------------------------------------------------------------------------
// Opening / closing
// ---------------------------------------------------------------------------

HANDLE __stdcall OpenArchiveW(tOpenArchiveDataW* archive_data) {
    if (archive_data == nullptr || archive_data->ArcName == nullptr) {
        return nullptr;
    }
    std::lock_guard<std::mutex> lock(g_mutex);
    for (int i = 0; i < kMaxArchives; ++i) {
        if (!g_archives[i].IsActive()) {
            std::uint32_t open_result = 0;
            const int result =
                g_archives[i].Open(std::wstring(archive_data->ArcName), archive_data->OpenMode,
                                   open_result);
            if (result != 0) {
                archive_data->OpenResult = static_cast<int>(open_result);
                return nullptr;
            }
            archive_data->OpenResult = 0;
            return HandleForSlot(i);
        }
    }
    archive_data->OpenResult = E_NO_MEMORY;
    return nullptr;
}

HANDLE __stdcall OpenArchive(tOpenArchiveData* archive_data) {
    if (archive_data == nullptr || archive_data->ArcName == nullptr) {
        return nullptr;
    }
    const std::wstring archive_name = diskdir::AnsiToWide(archive_data->ArcName);
    std::lock_guard<std::mutex> lock(g_mutex);
    for (int i = 0; i < kMaxArchives; ++i) {
        if (!g_archives[i].IsActive()) {
            std::uint32_t open_result = 0;
            const int result = g_archives[i].Open(archive_name, archive_data->OpenMode, open_result);
            if (result != 0) {
                archive_data->OpenResult = static_cast<int>(open_result);
                return nullptr;
            }
            archive_data->OpenResult = 0;
            return HandleForSlot(i);
        }
    }
    archive_data->OpenResult = E_NO_MEMORY;
    return nullptr;
}

int __stdcall CloseArchive(HANDLE handle) {
    std::lock_guard<std::mutex> lock(g_mutex);
    diskdir::Archive* archive = FindArchive(handle);
    if (archive != nullptr) {
        archive->Close();
    }
    return 0;
}

// ---------------------------------------------------------------------------
// Header reading
// ---------------------------------------------------------------------------

int __stdcall ReadHeaderExW(HANDLE handle, tHeaderDataExW* header) {
    if (header == nullptr) {
        return E_BAD_DATA;
    }
    std::lock_guard<std::mutex> lock(g_mutex);
    diskdir::Archive* archive = FindArchive(handle);
    if (archive == nullptr) {
        return E_BAD_ARCHIVE;
    }
    diskdir::EntryInfo entry;
    const int result = archive->ReadHeader(entry);
    if (result != 0) {
        return result;
    }
    FillHeaderW(entry, archive->Name(), *header);
    return 0;
}

int __stdcall ReadHeaderEx(HANDLE handle, tHeaderDataEx* header) {
    if (header == nullptr) {
        return E_BAD_DATA;
    }
    std::lock_guard<std::mutex> lock(g_mutex);
    diskdir::Archive* archive = FindArchive(handle);
    if (archive == nullptr) {
        return E_BAD_ARCHIVE;
    }
    diskdir::EntryInfo entry;
    const int result = archive->ReadHeader(entry);
    if (result != 0) {
        return result;
    }
    FillHeaderExA(entry, archive->Name(), *header);
    return 0;
}

int __stdcall ReadHeader(HANDLE handle, tHeaderData* header) {
    if (header == nullptr) {
        return E_BAD_DATA;
    }
    std::lock_guard<std::mutex> lock(g_mutex);
    diskdir::Archive* archive = FindArchive(handle);
    if (archive == nullptr) {
        return E_BAD_ARCHIVE;
    }
    diskdir::EntryInfo entry;
    const int result = archive->ReadHeader(entry);
    if (result != 0) {
        return result;
    }
    FillHeaderA(entry, archive->Name(), *header);
    return 0;
}

// ---------------------------------------------------------------------------
// Extraction
// ---------------------------------------------------------------------------

int __stdcall ProcessFileW(HANDLE handle, int operation,
                                                 WCHAR* dest_path, WCHAR* dest_name) {
    std::lock_guard<std::mutex> lock(g_mutex);
    diskdir::Archive* archive = FindArchive(handle);
    if (archive == nullptr) {
        return E_BAD_ARCHIVE;
    }
    return archive->ProcessFile(operation, dest_path, dest_name);
}

int __stdcall ProcessFile(HANDLE handle, int operation, char* dest_path,
                                                char* dest_name) {
    const std::wstring wide_path = dest_path != nullptr ? diskdir::AnsiToWide(dest_path)
                                                        : std::wstring();
    const std::wstring wide_name = dest_name != nullptr ? diskdir::AnsiToWide(dest_name)
                                                        : std::wstring();
    std::lock_guard<std::mutex> lock(g_mutex);
    diskdir::Archive* archive = FindArchive(handle);
    if (archive == nullptr) {
        return E_BAD_ARCHIVE;
    }
    return archive->ProcessFile(operation, dest_path != nullptr ? wide_path.c_str() : nullptr,
                                dest_name != nullptr ? wide_name.c_str() : nullptr);
}

// ---------------------------------------------------------------------------
// Callbacks
// ---------------------------------------------------------------------------

int __stdcall SetChangeVolProcW(HANDLE handle, tChangeVolProcW proc) {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (handle == reinterpret_cast<HANDLE>(static_cast<std::intptr_t>(-1))) {
        g_packerChangeVolW = proc;
        return 0;
    }
    diskdir::Archive* archive = FindArchive(handle);
    if (archive == nullptr) {
        return 0;
    }
    if (proc == nullptr) {
        archive->SetChangeVolProc(diskdir::ChangeVolCallback());
        return 0;
    }
    archive->SetChangeVolProc([proc](std::wstring& path, int mode) {
        std::wstring buffer = path;
        buffer.resize((std::max)(buffer.size() + 1, static_cast<std::size_t>(MAX_PATH)), L'\0');
        const int result = proc(buffer.data(), mode);
        path.assign(buffer.c_str());
        return result;
    });
    return 0;
}

int __stdcall SetChangeVolProc(HANDLE handle, tChangeVolProc proc) {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (handle == reinterpret_cast<HANDLE>(static_cast<std::intptr_t>(-1))) {
        g_packerChangeVolA = proc;
        return 0;
    }
    diskdir::Archive* archive = FindArchive(handle);
    if (archive == nullptr) {
        return 0;
    }
    if (proc == nullptr) {
        archive->SetChangeVolProc(diskdir::ChangeVolCallback());
        return 0;
    }
    archive->SetChangeVolProc([proc](std::wstring& path, int mode) {
        std::string buffer = diskdir::WideToAnsi(path);
        buffer.resize((std::max)(buffer.size() + 1, static_cast<std::size_t>(MAX_PATH)), '\0');
        const int result = proc(buffer.data(), mode);
        const std::wstring converted = diskdir::AnsiToWide(buffer.c_str());
        if (!converted.empty()) {
            path = converted;
        }
        return result;
    });
    return 0;
}

int __stdcall SetProcessDataProcW(HANDLE handle, tProcessDataProcW proc) {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (handle == reinterpret_cast<HANDLE>(static_cast<std::intptr_t>(-1))) {
        g_packerProcessDataW = proc;
        return 0;
    }
    diskdir::Archive* archive = FindArchive(handle);
    if (archive == nullptr) {
        return 0;
    }
    if (proc == nullptr) {
        archive->SetProcessDataProc(diskdir::ProgressCallback());
        return 0;
    }
    archive->SetProcessDataProc([proc](const std::wstring& name, int size) {
        return proc(const_cast<wchar_t*>(name.c_str()), size) != 0;
    });
    return 0;
}

int __stdcall SetProcessDataProc(HANDLE handle, tProcessDataProc proc) {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (handle == reinterpret_cast<HANDLE>(static_cast<std::intptr_t>(-1))) {
        g_packerProcessDataA = proc;
        return 0;
    }
    diskdir::Archive* archive = FindArchive(handle);
    if (archive == nullptr) {
        return 0;
    }
    if (proc == nullptr) {
        archive->SetProcessDataProc(diskdir::ProgressCallback());
        return 0;
    }
    archive->SetProcessDataProc([proc](const std::wstring& name, int size) {
        const std::string ansi = diskdir::WideToAnsi(name);
        return proc(const_cast<char*>(ansi.c_str()), size) != 0;
    });
    return 0;
}

// ---------------------------------------------------------------------------
// Packing
// ---------------------------------------------------------------------------

int __stdcall PackFilesW(WCHAR* packed_file, WCHAR* /*sub_path*/,
                                               WCHAR* source_path, WCHAR* add_list,
                                               int /*flags*/) {
    if (packed_file == nullptr) {
        return E_ECREATE;
    }
    return PackArchive(packed_file, source_path != nullptr ? source_path : L"", add_list,
                       MakeWideProgress());
}

int __stdcall PackFiles(char* packed_file, char* /*sub_path*/,
                                              char* source_path, char* add_list,
                                              int /*flags*/) {
    if (packed_file == nullptr) {
        return E_ECREATE;
    }
    const std::wstring wide_packed = diskdir::AnsiToWide(packed_file);
    const std::wstring wide_source =
        source_path != nullptr ? diskdir::AnsiToWide(source_path) : std::wstring();

    std::vector<wchar_t> wide_add_list;
    if (add_list != nullptr) {
        // ANSI multi-string -> UTF-16 multi-string.
        const char* item = add_list;
        while (*item != '\0') {
            const std::wstring converted = diskdir::AnsiToWide(item);
            wide_add_list.insert(wide_add_list.end(), converted.begin(), converted.end());
            wide_add_list.push_back(L'\0');
            item += std::strlen(item) + 1;
        }
        wide_add_list.push_back(L'\0');
    }
    return PackArchive(wide_packed, wide_source,
                       wide_add_list.empty() ? nullptr : wide_add_list.data(),
                       MakeAnsiProgress());
}

int __stdcall DeleteFilesW(WCHAR* /*packed_file*/, WCHAR* /*delete_list*/) {
    return E_NOT_SUPPORTED;
}

int __stdcall DeleteFiles(char* /*packed_file*/, char* /*delete_list*/) {
    return E_NOT_SUPPORTED;
}

// ---------------------------------------------------------------------------
// Capabilities and configuration
// ---------------------------------------------------------------------------

int __stdcall GetPackerCaps() {
    return PK_CAPS_NEW | PK_CAPS_MULTIPLE | PK_CAPS_OPTIONS;
}

void __stdcall ConfigurePacker(HWND parent, HINSTANCE /*instance*/) {
    const std::wstring message =
        L"DiskDir Unicode " DISKDIR_VERSION_STRING L"\r\n"
        L"WCX packer plugin for Total Commander\r\n\r\n"
        L"Creates text catalogs of files without storing their contents. "
        L"Extraction copies the files from their original locations.\r\n\r\n"
        L"Based on DiskDir 1.3 by Christian Ghisler.";
    MessageBoxW(parent, message.c_str(), L"About DiskDir Unicode",
                MB_OK | MB_ICONINFORMATION);
}

}  // extern "C"
